// The per-eye camera matrices differ, but the random field is advanced
// and built exactly once per frame. The right eye only submits it.
struct QuantumStats {
    unsigned frames=0,peak=0,clipped=0,still=0,reused=0;
} quantumStats;

void drawQuantum(const View& v,const Game& g,Mesh& mesh,unsigned eye) {
    auto& q=*mesh.field;
    if (!eye) {
        auto* dest=mesh.vertices+mesh.fieldStart*PageSize;
        unsigned capacity=mesh.fieldPages*PageSize;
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
            static_assert(sizeof(view.matrix)==sizeof(v.matrix));
            memcpy(view.matrix,&v.matrix,sizeof(v.matrix));
        }
        // All trixel bounds have the same size. Prepare the six extreme
        // corners once, retaining View::visible's plane and rounding order.
        struct Plane { C3D_FVec normal; Vec3 corner; } planes[6];
        if (v.perspective) for (int i=0;i<6;++i) {
            auto n=v.clipPlane(i);
            planes[i]={n,{n.x>0 ? .72f : -.72f,n.y>0 ? .72f : -.72f,n.z>0 ? .72f : -.72f}};
        }
        q.select(view,[&](quantum::Point p) {
            Vec3 pos={(p.x+1)*.5f,(p.y+1)*.5f,(p.z+1)*.5f};
            if (!v.perspective) return fabsf(v.right(pos))<reach;
            for (const auto& plane:planes) {
                const auto& n=plane.normal;
                const auto& c=plane.corner;
                if (n.w+n.x*(pos.x+c.x)+n.y*(pos.y+c.y)+n.z*(pos.z+c.z)<-.01f) return false;
            }
            return true;
        });
        if (!freeze) {
            Vec3 pos=g.player.pos;
            pos.y+=Player::Height*.5f;
            q.update(pos,g.room().side,g.turning());
        }
        if (q.streamValid) {
            ++quantumStats.reused;
        } else {
            q.generated=0;
            q.clipped=false;
            for (unsigned j=0;j<q.visibleCount;++j) {
                unsigned i=q.visibleCells[j];
                const auto& cell=q.cells[i];
                if (cell.model==quantum::Missing) continue;
                unsigned facing=mask;
                if (v.perspective) {
                    auto p=q.cells[cell.drawing].at;
                    float dx=v.center.x-(p.x+1)*.5f, dz=v.center.z-(p.z+1)*.5f;
                    facing=(dz>-.68f ? 1 : 0)|(dx>-.68f ? 2 : 0)|
                           (dz<.68f ? 4 : 0)|(dx<.68f ? 8 : 0);
                }
                q.emit(i,facing,dest,capacity);
            }
            if (q.generated) GSPGPU_FlushDataCache(dest,q.generated*sizeof(Vertex));
            q.streamValid=true;
        }
        ++quantumStats.frames;
        if (q.generated>quantumStats.peak) quantumStats.peak=q.generated;
        if (q.clipped) ++quantumStats.clipped;
        if (freeze) ++quantumStats.still;
    }
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    if (stencilAvailable()) {
        C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
        C3D_StencilTest(true,GPU_ALWAYS,WorldSurface,WorldSurface|NoSilhouette,WorldSurface|NoSilhouette);
    }
    for (unsigned n=0;n<q.generated;n+=PageSize) {
        unsigned count=q.generated-n;
        if (count>PageSize) count=PageSize;
        C3D_SetBufInfo(&mesh.buffers[mesh.fieldStart+n/PageSize]);
        C3D_DrawElements(GPU_TRIANGLES,count/4*6,C3D_UNSIGNED_SHORT,q.indices);
    }
    C3D_SetBufInfo(&mesh.buffers[0]);
}
