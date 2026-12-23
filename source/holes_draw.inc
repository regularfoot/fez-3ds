// Build the four-sided volumes beyond the shard stream,
// once per frame, and project the same
// vertices for both eyes. Each colour has its own displaced outline.
struct RiftRenderer {
    struct Pass { unsigned start,edge,end; } pass[3]{};
    unsigned quads=0,frames=0,peak=0,clipped=0;
    void put(Vec3 center,unsigned face,float w,float h,unsigned tile,unsigned mirror) {
        if (NavResources::riftStart+4*quads>=NavResources::rainStart) { ++clipped; return; }
        auto* dst=navResources.lines+NavResources::riftStart+quads*4;
        for (unsigned k=0;k<4;++k) {
            Vec3 delta=Room::unproject(face,(k&1 ? .5f : -.5f)*w,(k&2 ? -.5f : .5f)*h,0);
            unsigned uv=k^mirror;
            dst[k]={int16_t(roundf((center.x+delta.x)*64)),
                    int16_t(roundf((center.y+delta.y)*64)),
                    int16_t(roundf((center.z+delta.z)*64)),64,
                    int16_t(((tile&1)+(uv&1))*8192),
                    int16_t(((tile>>1)+(uv>>1))*8192),255,255,255,255};
        }
        ++quads;
    }
    void prepare(const View& v,const Game& g) {
        quads=0;
        const unsigned n=g.story.holeCount(g.location);
        const auto* list=g.story.holes+g.story.firstHole[g.location];
        for (unsigned c=0;c<3;++c) {
            pass[c].start=quads;
            for (int outline=0;outline<2;++outline) {
                if (outline) pass[c].edge=quads;
                for (unsigned j=0;j<n;++j) {
                    const auto& box=list[j];
                    Batch bounds{};
                    bounds.mask=~0u;
                    bounds.low={box.low.x-2,box.low.y-2,box.low.z-2};
                    bounds.high={box.high.x+2,box.high.y+2,box.high.z+2};
                    if (!v.visible(bounds)) continue;
                    const auto& state=g.holes.image[j];
                    if (!(state.visible&(1u<<c))) continue;
                    Vec3 offset=state.offset[c],mid=box.center();
                    float dx=box.high.x-box.low.x,dz=box.high.z-box.low.z;
                    float h=box.high.y-box.low.y;
                    for (unsigned side=0;side<4;++side) {
                        auto normal=Room::unproject(side,0,0,1);
                        if (!v.perspective && normal.x*v.nx+normal.z*v.nz<=0) continue;
                        float width=(side&1) ? dz : dx;
                        Vec3 center{mid.x+.5f*normal.x*dx+offset.x,
                                    mid.y+offset.y,mid.z+.5f*normal.z*dz+offset.z};
                        if (v.perspective && normal.x*(v.center.x-center.x)+
                                             normal.z*(v.center.z-center.z)<=0) continue;
                        if (!outline) { put(center,side,width,h,0,0); continue; }
                        // A two-trile rip per perimeter cell. Corners are
                        // shared and use one of the source atlas quadrants.
                        uint32_t seed=0x9e3779b9u*(1+j*4+side)+unsigned(g.location);
                        auto edge=[&](float x,float y) {
                            auto d=Room::unproject(side,x,y,0);
                            seed=seed*1664525u+1013904223u;
                            put({center.x+d.x,center.y+d.y,center.z+d.z},
                                side,2,2,seed>>30,state.mirror);
                        };
                        float rx=(width-1)*.5f,ry=(h-1)*.5f;
                        for (int k=0;k<width;++k) {
                            edge(k-rx,-ry);
                            if (ry) edge(k-rx,ry);
                        }
                        for (int k=1;k<h;++k) {
                            if (k==h-1) continue;
                            edge(-rx,k-ry);
                            if (rx) edge(rx,k-ry);
                        }
                    }
                }
            }
            pass[c].end=quads;
        }
        if (quads) {
            ++frames;
            if (peak<quads) peak=quads;
            navResources.uploadLines(quads*4,false,NavResources::riftStart);
        }
    }

    void draw(const View& v,const View& ui,const Game& g,Mesh& mesh,Vec3 fog,unsigned eye) {
        if (!eye) prepare(v,g);
        if (!quads) return;
        UnlitPass unlit;
        const auto old=*C3D_GetTexEnv(0);
        auto draw=[](unsigned first,unsigned end) {
            if (end>first) C3D_DrawElements(GPU_TRIANGLES,6*(end-first),C3D_UNSIGNED_SHORT,
                                            navResources.starIndices+6*(NavResources::riftStart/4+first));
        };
        bool stencil=stencilAvailable();
        constexpr u8 bit=32;
        float gray=(fog.x+fog.y+fog.z)/3;
        fog=mix({gray,gray,gray},fog,.5f);
        u32 border=rgb({.75f-fog.x,.75f-fog.y,.75f-fog.z});
        // Project the star texture once in LCD space, after stereo displacement.
        float sign=ui.horizontal<0 ? -1.f : 1.f;
        C3D_FVUnifSet(GPU_VERTEX_SHADER,starScaleLoc,sign*ui.halfWidth/4,-sign*ui.halfHeight/4,0,0);
        C3D_SetBufInfo(&navResources.mapBuffers);
        for (unsigned c=0;c<3;++c) {
            auto& p=pass[c];
            normalBlend();
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITEMASK(1u<<c));
            if (stencil) {
                C3D_StencilTest(true,GPU_ALWAYS,bit,bit,bit);
                C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
                solid(0xff000000);
            } else {
                C3D_TexBind(0,&holeStars);
                textured();
                C3D_BoolUnifSet(GPU_VERTEX_SHADER,vertexEffectLoc,true);
            }
            draw(p.start,p.edge);
            if (!stencil) C3D_BoolUnifSet(GPU_VERTEX_SHADER,vertexEffectLoc,false);
            if (stencil) {
                C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
                C3D_StencilTest(true,GPU_NOTEQUAL,bit,bit,0);
            }
            C3D_TexBind(0,&holeRips);
            if (g.sun.night()>0) {
                C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
                textured(border);
            } else textured(0xff000000);
            draw(p.edge,p.end);
        }
        if (stencil) {
            C3D_StencilTest(true,GPU_EQUAL,bit,bit,0);
            C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
            C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
            ui.apply();
            ui.stereo(false);
            C3D_TexBind(0,&holeStars);
            textured();
            C3D_BoolUnifSet(GPU_VERTEX_SHADER,vertexEffectLoc,true);
            screenQuad(ui);
            C3D_BoolUnifSet(GPU_VERTEX_SHADER,vertexEffectLoc,false);
            C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
            v.apply();
            v.stereo(true);
        }
        normalBlend();
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        C3D_TexBind(0,&mesh.texture(g.room()));
        C3D_SetBufInfo(&mesh.buffers[0]);
        *C3D_GetTexEnv(0)=old;
    }
} rifts;

