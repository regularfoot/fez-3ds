// The opposite-size mesh and its texture are idle while looking around
// outdoors. Reuse them for horizontal faces. They are never repurposed
// until FrameBegin has retired both eyes of the preceding frame.
struct HorizontalFaces {
    horizontal::Header header{};
    horizontal::Palette palette{};
    horizontal::LookMesh viewMesh{};
    unsigned merged=0,mergedPeak=0,mergedCalls=0;
    bool useMesh=false,retained=false;
    C3D_Mtx retainedView{};
    float retainedHeight=0;
    unsigned reuses=0;
    horizontal::Data* memory=nullptr;
    unsigned location=LocationCount;
    unsigned frames=0,peak=0,calls=0,clipped=0,loads=0;
    shaderProgram_s shaderProgram{};
    DVLB_s* binary=nullptr;
    int halo=-1,projected=-1,matrix=-1,eye=-1,place=-1,light=-1,dolly=-1;
    bool available=false,shared=false,planned=false;
    bool init() {
        auto bytes=uintptr_t(_binary_horizontal_shbin_end)-uintptr_t(_binary_horizontal_shbin_start);
        binary=DVLB_ParseFile(_binary_horizontal_shbin_start,bytes);
        if (!binary || R_FAILED(shaderProgramInit(&shaderProgram)) ||
            R_FAILED(shaderProgramSetVsh(&shaderProgram,&binary->DVLE[0]))) return false;
        auto get=[&](const char* name){ return shaderInstanceGetUniformLocation(shaderProgram.vertexShader,name); };
        halo=get("haloUV");
        projected=get("projectHalo");
        if (halo<0 || projected<0x68 || projected>=0x78) return false;
        matrix=get("transform");
        eye=get("eye");
        dolly=get("dolly");
        place=get("place");
        light=get("light");
        return dolly>=0x68 && dolly<0x78 && matrix>=0 && eye>=0 && place>=0 && light>=0 && light+int(horizontal::Slots)<=96;
    }
    void close() {
        shaderProgramFree(&shaderProgram);
        DVLB_Free(binary);
        memory=nullptr;
        location=LocationCount;
        available=false;
    }
    bool prepare(const Game& g) {
        auto& world=meshes[1];
        auto& small=meshes[0];
        // Loading an interior can reclaim the small VBO. World changes
        // also reclaim the combined horizontal mesh in the large VBO.
        if (g.location!=location || world.resident!=location ||
            small.resident!=LocationCount || (shared && !g.sight.active)) {
            location=LocationCount;
            available=false;
        }
        if (!g.sight.active || !g.room().outside() || g.room().info.atlas!=1024) {
            if (planned) {
                retained=useMesh=planned=false;
                viewMesh={};
            }
            return true;
        }
        auto fill=[&]() {
            unsigned start=viewMesh.end;
            viewMesh.advance(header,*memory,palette,meshes[0].vertices,world.vertices,3072);
            if (viewMesh.end>start)
                GSPGPU_FlushDataCache(world.vertices+start*4,(viewMesh.end-start)*4*sizeof(Vertex));
        };
        auto plan=[&]() {
            if (!world.field && !g.room().loops() && world.resident==g.location &&
                !bench::reference()) {
                viewMesh.plan(header,*memory,world.vertices,g.room().info.vertices,world.capacity,
                              g.sightPoint().y);
                fill();
            }
        };
        if (location==g.location) {
            if (available && !planned) { plan(); planned=true; }
            else if (available) fill();
            return true;
        }
        viewMesh={};
        retained=false;
        available=false;
        if (!memory) return false;
        FILE* file=sceneReader.open(FEZ_DATA_DIRECTORY "/perspective.bin");
        // Data imported with the v12 converter has no horizontal bundle.
        if (!file) { location=g.location; return true; }
        horizontal::Entry entry{};
        bool ok=horizontal::locate(file,g.location,entry);
        if (ok && entry.offset) {
            small.resident=LocationCount;
            if (shared) for (auto& cache:terrainCache) cache.valid=false;
            auto& texture=small.atlas[0];
            ok=small.capacity>=horizontal::MaxQuads*4 && texture.data &&
                horizontal::read(file,entry,header,*memory,small.vertices,texture.data,g.room().bodyCount) &&
                palette.build(header,*memory);
            if (ok) {
                plan();
                planned=true;
                unsigned n=PageSize/4;
                for (unsigned j=0;j<n;++j) {
                    auto* p=small.quadPage()+6*j;
                    p[0]=p[3]=u16(j*4);
                    p[1]=u16(j*4+1);
                    p[2]=p[4]=u16(j*4+2);
                    p[5]=u16(j*4+3);
                }
                GSPGPU_FlushDataCache(small.vertices,header.quads*4*sizeof(Vertex));
                GSPGPU_FlushDataCache(small.quadPage(),n*6*sizeof(u16));
                C3D_TexFlush(&texture);
                available=true;
                ++loads;
            }
        }
        fclose(file);
        if (ok) location=g.location;
        return ok;
    }

    static bool transform(unsigned tag,const View& v,const Game& g,C3D_Mtx& m) {
        const Room& room=g.room();
        m=v.matrix;
        if (!tag) return true;
        if (tag==horizontal::Scenery) {
            // PICA uses reversed depth. Separate coincident surfaces in
            // clip Z only, leaving UVs, the silhouette and both eyes intact.
            m.r[2].w-=horizontal::SurfaceBias;
            return true;
        }
        if (tag>=Dynamic) {
            auto k=tag-Dynamic;
            const auto& p=g.machines.poses[k];
            const auto& body=room.bodies[k];
            if (p.hidden || (body.actor==LightningPlatform && g.machines.lightning<=0)) return false;
            Vec3 b=body.pivot,d=p.displacement;
            if (body.actor==Bell) b.y+=3.5f;
            Mtx_Translate(&m,b.x+d.x,b.y+d.y,b.z+d.z,true);
            if (p.angle.y && body.actor!=Bolt) Mtx_RotateY(&m,p.angle.y,true);
            if (p.angle.x) Mtx_RotateX(&m,p.angle.x,true);
            if (p.angle.z) Mtx_RotateZ(&m,p.angle.z,true);
            Mtx_Translate(&m,-b.x,-b.y,-b.z,true);
        } else if (tag>=Moving && tag<Moving+8) {
            Mtx_Translate(&m,0,room.offsets[tag-Moving+1],0,true);
        } else if (tag==Windmill) {
            Vec3 p=g.location==Village ? Vec3{16,30.875f,22.8125f} : Vec3{28,32.875f,35.8125f};
            Mtx_Translate(&m,p.x,p.y,p.z,true);
            Mtx_RotateZ(&m,-g.elapsed*float(.08*2*M_PI),true);
            Mtx_Translate(&m,-p.x,-p.y,-p.z,true);
        } else if (tag<=room.info.portals) {
            if (room.doors[tag-1].gate()) {
                Vec3 d=g.gateOffset(tag-1);
                Mtx_Translate(&m,d.x,d.y,d.z,true);
            } else if (g.unlocked(tag-1)) return false;
        }
        return true;
    }

    // Each projection differs from its partner only in the horizontal
    // clip coordinate. Expand that test by the full stereo separation:
    // 1.1 px at infinity and less than 4 px at the near plane.
    void select(const View& v,const Game& g) {
        useMesh=viewMesh.begin(v.eyePosition.y);
        // Keep small sets of moving props in their own spans. A stopped
        // camera can then reuse the exact same static index buffer while
        // doors, platforms and the windmill still update every frame.
        retained=useMesh && viewMesh.moving<=256 && !v.limit;
        if (retained) { retainedView=v.matrix; retainedHeight=v.eyePosition.y; }
        C3D_Mtx m{};
        unsigned active=~0u;
        bool shown=false;
        for (unsigned i=0;i<header.models;++i) {
            auto& model=memory->models[i];
            model.visible=0;
            const auto staticTag=model.staticTag();
            float mid[3],extent[3];
            for (int j=0;j<3;++j) {
                mid[j]=.5f*(model.lo[j]+model.hi[j]);
                extent[j]=.5f*(model.hi[j]-model.lo[j]);
            }
            float ex=0,ey=0,ew=0;
            float level=v.eyePosition.y*64+(model.up ? 1-model.lo[1] : -1-model.hi[1]);
            for (unsigned j=model.first;j<model.first+model.count;++j) {
                const auto& item=memory->placements[j];
                if (retained && useMesh && item.owner) {
                    if (!viewMesh.append(j,item.owner,model.quads,meshes[0].quadPage())) useMesh=false;
                }
                if (item.owner!=active || j==model.first) {
                    if (item.owner!=active) {
                        active=item.owner;
                        shown=transform(active,v,g,m);
                    }
                    auto radius=[&](const C3D_FVec& a){
                        return extent[0]*fabsf(a.x)+extent[1]*fabsf(a.y)+extent[2]*fabsf(a.z);
                    };
                    ex=radius(m.r[0]); ey=radius(m.r[1]); ew=radius(m.r[3]);
                }
                if (!shown || (!active && (model.up ? item.y>level : item.y<level))) continue;
                float x=item.x+mid[0],y=item.y+mid[1],z=item.z+mid[2];
                auto clip=[&](const C3D_FVec& a){ return x*a.x+y*a.y+z*a.z+64*a.w; };
                float w=clip(m.r[3])+ew+1;
                if (w<=0 || fabsf(clip(m.r[0]))>w+ex ||
                    fabsf(clip(m.r[1]))>w*1.05f+ey+1) continue;
                memory->placements[model.first+model.visible++].select(uint16_t(j));
                if (useMesh && !(retained && item.owner) &&
                    !viewMesh.append(j,item.owner ? item.owner : staticTag,model.quads,meshes[0].quadPage())) useMesh=false;
            }
        }
    }

    void draw(const View& v,const Game& game,Mesh& world,bool update) {
        if (!available || !v.perspective || location!=game.location) return;
        auto& small=meshes[0];
        if (update && useMesh && retained && !v.limit && v.eyePosition.y==retainedHeight &&
            !memcmp(&retainedView,&v.matrix,sizeof(C3D_Mtx))) {
            update=false;
            ++reuses;
        }
        if (update) select(v,game);
        if (useMesh) {
            if (update && viewMesh.used)
                GSPGPU_FlushDataCache(viewMesh.indices,viewMesh.used*6*sizeof(u16));
            C3D_TexBind(0,&small.atlas[0]);
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
            shadowReceiver(true);
            unsigned last=~0u,page=~0u;
            bool visible=true;
            for (unsigned j=0;j<viewMesh.groups;++j) {
                const auto& span=viewMesh.spans[j];
                if (span.page!=page) C3D_SetBufInfo(&world.buffers[page=span.page]);
                if (last!=span.owner) {
                    C3D_Mtx m;
                    visible=transform(last=span.owner,v,game,m);
                    if (visible) C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&m);
                }
                if (!visible) continue;
                C3D_DrawElements(GPU_TRIANGLES,span.count*6,C3D_UNSIGNED_SHORT,
                                 viewMesh.indices+span.first*6);
            }
            shadowReceiver(false);
            v.apply();
            C3D_TexBind(0,&world.texture(game.room()));
            C3D_SetBufInfo(&world.buffers[0]);
            ++frames;
            ++merged;
            if (viewMesh.used>mergedPeak) mergedPeak=viewMesh.used;
            if (viewMesh.groups>mergedCalls) mergedCalls=viewMesh.groups;
            if (viewMesh.used>peak) peak=viewMesh.used;
            if (viewMesh.groups>calls) calls=viewMesh.groups;
            return;
        }
        C3D_BindProgram(&shaderProgram);
        playerLight.bind(halo,projected);
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,dolly,v.limit!=0);
        C3D_FVUnifSet(GPU_VERTEX_SHADER,eye,v.zero,v.eye,v.limit,v.horizontal);
        auto* tints=C3D_FVUnifWritePtr(GPU_VERTEX_SHADER,light,palette.size);
        for (unsigned i=0;i<palette.size;++i) {
            unsigned rgb=palette.colors[i];
            tints[i]=FVec4_New((rgb&255)/255.f,((rgb>>8)&255)/255.f,(rgb>>16)/255.f,1);
        }
        C3D_TexBind(0,&small.atlas[0]);
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        shadowReceiver(true);
        unsigned submitted=0,batches=0;
        int page=-1;
        unsigned active=~0u;
        ++frames;
        for (unsigned i=0;i<header.models;++i) {
            const auto& model=memory->models[i];
            if (!model.visible) continue;
            unsigned p=model.start/(PageSize/4);
            if (int(p)!=page) {
                C3D_SetBufInfo(&small.buffers[p]);
                page=int(p);
            }
            auto at=[&](unsigned k)->const horizontal::Placement& {
                return memory->placements[memory->placements[model.first+k].selected()];
            };
            const auto staticTag=model.staticTag();
            for (unsigned j=0;j<model.visible;) {
                u32 size,offset;
                GPUCMD_GetBuffer(nullptr,&size,&offset);
                if (offset+4096>=size) { ++clipped;break; }
                unsigned owner=at(j).owner;
                unsigned tag=owner ? owner : staticTag;
                if (tag!=active) {
                    active=tag;
                    C3D_Mtx m;
                    transform(tag,v,game,m);
                    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrix,&m);
                }
                unsigned end=j+1;
                while (end<model.visible && end-j<model.copies && at(end).owner==owner) ++end;
                unsigned count=(end-j)*model.quads;
                auto* position=C3D_FVUnifWritePtr(GPU_VERTEX_SHADER,place,end-j);
                for (;j<end;++j) {
                    const auto& q=at(j);
                    *position++=FVec4_New(q.x/64.f,q.y/64.f,q.z/64.f,q.color[0]);
                }
                C3D_DrawElements(GPU_TRIANGLES,count*6,C3D_UNSIGNED_SHORT,
                                 small.quadPage()+6*(model.start%(PageSize/4)));
                submitted+=count;
                ++batches;
            }
        }
        if (submitted>peak) peak=submitted;
        if (batches>calls) calls=batches;
        shadowReceiver(false);
        C3D_BindProgram(&program);
        if (playerLight.active) playerLight.bind(playerLight.uv,playerLight.projected);
        // PICA boolean uniforms belong to the shader stage, not the
        // program. The instancing program's b0 drives the dolly. The
        // world program uses the same slot for the projected star field.
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,vertexEffectLoc,false);
        v.apply(); v.stereo(true);
        C3D_TexBind(0,&world.texture(game.room()));
        C3D_SetBufInfo(&world.buffers[0]);
    }
} horizontalFaces;
