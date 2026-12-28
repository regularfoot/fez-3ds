// Build the four-sided volumes beyond the shard stream,
// once per frame, and project the same
// vertices for both eyes. Each colour has its own displaced outline.
struct RiftRenderer {
    struct Pass { unsigned start,edge,end; } pass[3]{};
    unsigned quads=0,frames=0,peak=0,clipped=0;
#ifdef FEZ_PHYSICS_TEST
    unsigned volumes=0;
#endif
    RiftBounds stars;
    // stepHoles freezes the glitch offsets during a turn. Within a
    // quadrant the same faces are lit, even as the star bounds move.
    unsigned lastRoom=LocationCount;
    unsigned lastMask=0,lastSides=0,lastCrop=0;
    decltype(Game::BlackHoles::image) lastImage{};
    // Measure the shared transparent border of the four 32x32 rip tiles
    // once. Retain one clear texel for nearest-sampling and raster ties.
    unsigned inset=0;
    void measure(const u32* pixels) {
        unsigned border=16;
        for (unsigned y=0;y<64;++y) for (unsigned x=0;x<64;++x) {
            unsigned index=Canvas::offset(x,y)%4096+(y/8)*512;
            if (!(pixels[index]&255)) continue;
            unsigned u=x%32,v=y%32;
            if (u<border) border=u;
            if (31-u<border) border=31-u;
            if (v<border) border=v;
            if (31-v<border) border=31-v;
        }
        inset=border ? border-1 : 0;
    }
    void put(Vec3 center,unsigned face,float w,float h,unsigned tile,unsigned mirror,unsigned crop=0) {
        if (NavResources::riftStart+4*quads>=NavResources::rainStart) { ++clipped; return; }
        auto* dst=navResources.lines+NavResources::riftStart+quads*4;
        auto d=Room::unproject(face,.5f*w,0,0);
        auto fixed=[](float x){ return int16_t(roundf(x*64)); };
        int16_t xs[]={fixed(center.x-d.x),fixed(center.x+d.x)};
        int16_t ys[]={fixed(center.y+.5f*h),fixed(center.y-.5f*h)};
        int16_t zs[]={fixed(center.z-d.z),fixed(center.z+d.z)};
        for (unsigned k=0;k<4;++k) {
            unsigned uv=k^mirror;
            dst[k]={xs[k&1],ys[k>>1],zs[k&1],64,
                    int16_t((tile&1)*8192+((uv&1) ? 32-crop : crop)*256),
                    int16_t((tile>>1)*8192+((uv&2) ? 32-crop : crop)*256),255,255,255,255};
        }
        ++quads;
    }
    void prepare(const View& v,const Game& g) {
        const unsigned n=g.story.holeCount(g.location);
        const auto* list=g.story.holes+g.story.firstHole[g.location];
        unsigned visible=0;
        stars.reset();
        for (unsigned j=0;j<n;++j) {
            if (!g.holes.image[j].visible) continue;
            const auto& box=list[j];
            Batch bounds{};
            bounds.mask=~0u;
            bounds.low={box.low.x-2,box.low.y-2,box.low.z-2};
            bounds.high={box.high.x+2,box.high.y+2,box.high.z+2};
            if (v.visible(bounds)) visible|=1u<<j;
        }
#ifdef FEZ_PHYSICS_TEST
        volumes=__builtin_popcount(visible);
#endif
        if (!visible) { quads=0; return; }
        // Keep the full-size reference path for matched hardware trials.
        const unsigned crop=bench::fullRiftPass() ? 0 : inset;
        const float span=(32-2*crop)/16.f;
        const bool cache=!v.perspective && g.turning();
        const unsigned sides=(v.nz>0) | ((v.nx>0)<<1) | ((v.nz<0)<<2) | ((v.nx<0)<<3);
        const bool reuse=cache && quads && navResources.holdsRifts && g.location==lastRoom &&
                         lastMask==visible && lastSides==sides && lastCrop==crop &&
                         !memcmp(lastImage,g.holes.image,n*sizeof(*lastImage));
        if (!reuse) {
            quads=0;
            lastRoom=cache ? g.location : LocationCount;
            if (cache) {
                lastMask=visible;
                lastSides=sides;
                lastCrop=crop;
                memcpy(lastImage,g.holes.image,n*sizeof(*lastImage));
            }
        }
        for (unsigned c=0;c<3;++c) {
            if (!reuse) pass[c].start=quads;
            for (int outline=0;outline<(reuse ? 1 : 2);++outline) {
                if (outline) pass[c].edge=quads;
                for (unsigned j=0;j<n;++j) {
                    if (!(visible&(1u<<j))) continue;
                    const auto& box=list[j];
                    const auto& state=g.holes.image[j];
                    if (!(state.visible&(1u<<c))) continue;
                    Vec3 offset=state.offset[c],mid=box.center();
                    float dx=box.high.x-box.low.x,dz=box.high.z-box.low.z;
                    float h=box.high.y-box.low.y;
                    for (unsigned side=0;side<4;++side) {
                        if (!v.perspective && !(sides&(1u<<side))) continue;
                        auto normal=Room::unproject(side,0,0,1);
                        float width=(side&1) ? dz : dx;
                        Vec3 center{mid.x+.5f*normal.x*dx+offset.x,
                                    mid.y+offset.y,mid.z+.5f*normal.z*dz+offset.z};
                        // Through the glasses the eye dollies toward the focus point.
                        // A face between them still faces the camera.
                        if (v.perspective && normal.x*(v.eyePosition.x-center.x)+
                                             normal.z*(v.eyePosition.z-center.z)<=0) continue;
                        if (!outline) {
                            if (!reuse) put(center,side,width,h,0,0);
                            // Only the bodies write the stencil. Include the
                            // displaced silhouettes of all three channels.
                            float x=v.right(center),y=center.y-v.center.y;
                            float radius=.5f*width*fabsf(side&1 ? v.nx : v.nz);
                            stars.box[j].include({x-radius,y-.5f*h,x+radius,y+.5f*h});
                            continue;
                        }
                        // A two-trile rip per perimeter cell. Corners are
                        // shared and use one of the source atlas quadrants.
                        uint32_t seed=0x9e3779b9u*(1+j*4+side)+unsigned(g.location);
                        auto edge=[&](float x,float y) {
                            auto d=Room::unproject(side,x,y,0);
                            seed=seed*1664525u+1013904223u;
                            put({center.x+d.x,center.y+d.y,center.z+d.z},
                                side,span,span,seed>>30,state.mirror,crop);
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
            if (!reuse) pass[c].end=quads;
        }
        if (quads) {
            if (!v.perspective && !bench::fullRiftPass())
                stars.pack(v.halfWidth,v.halfHeight,.03f+3/v.pixels);
            ++frames;
            if (peak<quads) peak=quads;
            if (!reuse) {
                navResources.uploadLines(quads*4,false,NavResources::riftStart);
                navResources.holdsRifts=cache;
            }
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
            if (p.start==p.end) continue;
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
            // Screen-derived UVs stay fixed when the quad shrinks. Allow
            // for fixed-point rounding and the two-pixel stereo shift.
            if (v.perspective || bench::fullRiftPass()) screenQuad(ui);
            else if (stars.count) {
                C3D_ImmDrawBegin(GPU_TRIANGLES);
                constexpr unsigned corners[]={0,1,2,2,1,3};
                for (unsigned k=0;k<stars.count;++k) {
                    const auto& a=stars.box[k];
                    for (auto i:corners)
                        vertex(ui.point(i&1 ? a.r : a.l,i&2 ? a.b : a.t,0));
                }
                C3D_ImmDrawEnd();
            }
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

