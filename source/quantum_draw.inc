// The per-eye camera matrices differ, but the random field is advanced
// and built exactly once per frame. The right eye only submits it.
struct QuantumStats {
    unsigned frames=0,peak=0,clipped=0,still=0,reused=0;
} quantumStats;

void drawQuantum(const View& v,const Game& g,Mesh& mesh,unsigned eye) {
    using quantum::StreamVertex;
    auto& q=*mesh.field;
    auto* dest=reinterpret_cast<StreamVertex*>(mesh.vertices+mesh.fieldStart*PageSize);
    // Every QUANTUM vertex used to carry the same opaque white tint.
    auto* a=C3D_GetAttrInfo();
    auto prior=*a;
    AttrInfo_Init(a);
    AttrInfo_AddLoader(a,0,GPU_SHORT,4);
    AttrInfo_AddLoader(a,1,GPU_SHORT,2);
    AttrInfo_AddFixed(a,2);
    C3D_FixedAttribSet(2,255,255,255,255);
    auto bind=[&](unsigned page) {
        C3D_BufInfo buffers;
        BufInfo_Init(&buffers);
        BufInfo_Add(&buffers,dest+page*PageSize,sizeof(StreamVertex),2,0x10);
        C3D_SetBufInfo(&buffers);
    };
    unsigned capacity=mesh.fieldPages*PageSize*sizeof(Vertex)/sizeof(StreamVertex);
    unsigned pages=q.pageCount(capacity);
    auto* index=reinterpret_cast<uint16_t*>(dest+pages*PageSize);
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    if (stencilAvailable()) {
        C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
        C3D_StencilTest(true,GPU_ALWAYS,WorldSurface,WorldSurface|NoSilhouette,WorldSurface|NoSilhouette);
    }
    // The left queue has 16 entries including clears, sky, later terrain
    // and handoff. Bound QUANTUM to six additional command lists.
    constexpr unsigned maxSplits=6;
    unsigned sent=0;
    bool refresh=false;
    auto submit=[&](unsigned count) {
        bind(sent/PageSize);
        C3D_DrawElements(GPU_TRIANGLES,count/4*6,C3D_UNSIGNED_SHORT,q.indices+sent%PageSize/4*6);
        sent+=count;
    };
    if (!eye) {
        float reach=v.halfWidth+1.6f;
        auto row=[](float y) { return unsigned(fminf(quantum::Height,fmaxf(0,y))); };
        unsigned begin=v.perspective ? 0 : q.row[row(v.center.y-v.halfHeight-2)];
        unsigned end=v.perspective ? q.count : q.row[row(v.center.y+v.halfHeight+2)];
        bool freeze=g.flow.screen!=Screen::Play || g.overlay!=Overlay::None || g.sight.active;
        // Include both neighbouring sides at the stereo extrema.
        unsigned mask=0;
        float margin=v.eye ? fabsf(v.eye/v.pixels)+.0001f : -.000001f;
        if (v.nz>-margin) mask|=1;
        if (v.nx>-margin) mask|=2;
        if (v.nz<margin) mask|=4;
        if (v.nx<margin) mask|=8;
        quantum::ViewKey view{begin,end,mask,v.center.x,v.center.y,v.center.z,v.nx,v.nz,reach,{}};
        if (v.perspective) {
            // The orthographic reach is unused here. Include the stereo
            // selection width in the frozen field's visibility key.
            view.reach=v.sharedWidth;
            static_assert(sizeof(view.matrix)==sizeof(v.matrix));
            memcpy(view.matrix,&v.matrix,sizeof(v.matrix));
        }
        auto& clip=q.surfaces.clip;
        if (v.perspective && !q.sameView(view,true)) {
            for (int i=0;i<6;++i) {
                auto n=v.clipPlane(i);
                clip.plane(i,n.x,n.y,n.z,n.w);
            }
            clip.prepare();
        }
        q.select(view,[&](quantum::Point p) {
            if (v.perspective) return clip.visible(p);
            Vec3 pos={(p.x+1)*.5f,(p.y+1)*.5f,(p.z+1)*.5f};
            return fabsf(v.right(pos))<reach;
        },v.perspective);
        if (!freeze) {
            Vec3 pos=g.player.pos;
            pos.y+=Player::Height*.5f;
            q.update(pos,g.room().side,g.turning());
        }
        // In a cardinal view the side faces have zero projected width
        // once both ends hit the same parallax clamp, for both eyes.
        // Keep the full donor set for RNG and test the *drawn* position.
        bool alongX=v.nz==0;
        int slice=quantum::Field::AllDepths;
        if (!g.sight.active && !v.perspective && (v.nz==0 || v.nx==0) &&
            v.eye!=0 && v.limit<=9.f*fabsf(v.eye) &&
            g.flow.screen==Screen::Play && q.radius16<=16) {
            Vec3 focus=g.assembling ? g.player.pos : g.hero();
            slice=int(floorf(2*(alongX ? focus.x : focus.z)));
        }
        if (slice!=q.depthSlice) {
            q.streamValid=false;
            q.depthSlice=slice;
        }
        if (q.streamValid) {
            ++quantumStats.reused;
        } else if (v.perspective && freeze && q.cacheView(dest,capacity,v.eyePosition)) {
            refresh=true;
        } else {
            q.surfaces.draws=0;
            q.generated=0;
            q.clipped=false;
            for (unsigned j=0;j<q.visibleCount;++j) {
                unsigned i=q.surfaces.visible[j];
                const auto& cell=q.cells[i];
                if (cell.model==quantum::Missing) continue;
                unsigned facing=mask;
                if (v.perspective) facing=q.facing(q.cells[cell.drawing].at,v.eyePosition);
                if (slice!=quantum::Field::AllDepths) {
                    const auto p=q.cells[cell.drawing].at;
                    // Half-unit centres. Beyond 10 units even a one-unit
                    // radius clears the 2 / 0.23 clamp with room to spare.
                    int delta=(alongX ? p.x : p.z)+1-slice;
                    if (delta>20 || delta < -20) facing&=alongX ? 10u : 5u;
                }
                q.emit(i,facing,dest,capacity);
                if (v.perspective) q.emitHorizontal(i,v.eyePosition.y,dest,capacity);
                if (q.clipped) break;
                if (stereoQueue.bound && sent<maxSplits/2*PageSize) {
                    // Send completed half-pages while the CPU continues.
                    constexpr unsigned half=32768;
                    unsigned chunk=sent%PageSize ? PageSize-half : half;
                    if (q.generated>=sent+chunk) {
                        GSPGPU_FlushDataCache(dest+sent,chunk*sizeof(StreamVertex));
                        submit(chunk);
                        stereoQueue.submitPrefix(CommandFlags);
                    }
                }
            }
            if (q.generated>sent) GSPGPU_FlushDataCache(dest+sent,(q.generated-sent)*sizeof(StreamVertex));
        }
        q.streamValid=true;
        ++quantumStats.frames;
        if (q.generated>quantumStats.peak) quantumStats.peak=q.generated;
        if (q.clipped) ++quantumStats.clipped;
        if (freeze) ++quantumStats.still;
    }
    if (q.surfaces.draws) {
        unsigned cursor=0;
        for (unsigned k=0;k<q.surfaces.draws;++k) {
            const auto& page=q.surfaces.pages[k];
            auto* indices=index+k*packed::IndexPage;
            if (refresh) {
                q.writePage(k,indices,cursor);
                if (page.used>page.first)
                    GSPGPU_FlushDataCache(dest+k*PageSize+page.first,(page.used-page.first)*sizeof(StreamVertex));
                if (page.drawn)
                    GSPGPU_FlushDataCache(indices,page.drawn/4*6*sizeof(uint16_t));
            }
            if (!page.drawn) continue;
            bind(k);
            C3D_DrawElements(GPU_TRIANGLES,page.drawn/4*6,C3D_UNSIGNED_SHORT,indices);
            if (refresh && stereoQueue.bound && k<maxSplits && k+1<q.surfaces.draws)
                stereoQueue.submitPrefix(CommandFlags);
        }
    } else while (sent<q.generated) {
        unsigned count=q.generated-sent;
        unsigned limit=PageSize-sent%PageSize;
        submit(count<limit ? count : limit);
    }
    C3D_SetAttrInfo(&prior);
    C3D_SetBufInfo(&mesh.buffers[0]);
}
