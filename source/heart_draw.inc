// The temple has three separately earned pieces. Each contains the same
// eight triles. Share the collector's subpixel edge stream and reserve the
// rest of the buffer for the lens and other effects drawn in this frame.
struct TempleRenderer : ShardStream {
    static_assert(3*8*36+7*(18+3*12)*6<=NavResources::riftStart);
    static constexpr Vec3 pieces[]={{-.5f,-.5f,0},{.5f,-.5f,0},{.5f,.5f,0}};
    unsigned solidCount=0;
    static Vec3 tilted(Vec3 p,int sign) {
        constexpr float k=.7071067812f;
        return {k*(p.x-sign*p.y),k*(p.y+sign*p.x),p.z};
    }

    // The alpha channel of these eight source tiles is zero emission.
    // The highlight is achromatic. Keep it in vertex alpha for the
    // combiner to add after modulating the texture by the diffuse terms.
    static u32 lighting(Vec3 n,const View& v,const Game& g,const Daylight& d) {
        float key=PropFaces::key(n);
        const auto& info=g.room().info;
        float exposure=1-g.fade;
        auto channel=[&](float fog) {
            float ambient=info.ambient;
            ambient+=(1-ambient)*.5f*d.night;
            if (d.apply) ambient+=(fog-ambient)*(23.f/160);
            float diffuse=info.diffuse+(fog-info.diffuse)*.4f*d.night;
            return u32(255*exposure*diffuse*bounded(ambient+(1-ambient)*key)+.5f);
        };
        float s=v.nx*n.x+.25f*n.y+v.nz*n.z;
        s*=s;
        s*=s;
        return channel(d.fog.x)|(channel(d.fog.y)<<8)|(channel(d.fog.z)<<16)|
               (u32(127.5f*exposure*bounded(s*s)+.5f)<<24);
    }

    void fragments(const View& v,const Game& g,Mesh& mesh,const CubePose& spin,
                   const Batch& b,const Daylight& day) {
        const Vertex* page=mesh.vertices+b.page*PageSize;
        const u16* list=mesh.at(b.start);
        // Compute the pivot from the original vertices, counting a shared
        // corner once per face, independent of the triangulation diagonal.
        u16 base=list[0];
        for (unsigned i=1;i<b.count;++i) if (list[i]<base) base=list[i];
        if (base+24u>PageSize || b.page*PageSize+base+24u>g.room().info.vertices) return;
        Vec3 p[24],normal[24],mean{};
        for (unsigned i=0;i<24;++i) {
            const Vertex& a=page[base+i];
            p[i]=tilted({a.x/64.f,a.y/64.f,a.z/64.f},1);
            normal[i]=tilted({(a.r-128)/127.f,(a.g-128)/127.f,(a.b-128)/127.f},1);
            mean.x+=p[i].x/24; mean.y+=p[i].y/24; mean.z+=p[i].z/24;
        }
        for (unsigned i=0;i<b.count;++i) if (unsigned(list[i]-base)>=24) return;
        for (unsigned part=0;part<3 && part<g.inventory.hearts;++part) {
            Vec3 offset=tilted(pieces[part],-1);
            Vec3 axis={offset.x+mean.x,offset.y+mean.y,mean.z};
            float t=g.heart.scatter(axis);
            float k=sinf(.05f*t)/sqrtf(axis.x*axis.x+axis.y*axis.y+axis.z*axis.z);
            CubePose tumble{axis.x*k,axis.y*k,axis.z*k,cosf(.05f*t)};
            Vec3 move={axis.x*t*.2f,t+axis.y*t*.2f,axis.z*t*.2f};
            Vertex out[24];
            for (unsigned i=0;i<24;++i) {
                Vec3 local={p[i].x+offset.x,p[i].y+offset.y,p[i].z};
                Vec3 pos=spin.rotate(tumble.point(move,local));
                Vec3 n=spin.rotate(tumble.rotate(normal[i]));
                u32 color=lighting(n,v,g,day);
                const auto& a=page[base+i];
                out[i]={int16_t(roundf(pos.x*256)),int16_t(roundf(pos.y*256)),int16_t(roundf(pos.z*256)),
                        256,a.u,a.v,u8(color),u8(color>>8),u8(color>>16),u8(color>>24)};
            }
            for (unsigned i=0;i<b.count;++i) navResources.lines[used++]=out[list[i]-base];
        }
    }

    void prepare(const View& v,const Game& g,Mesh& mesh,const Daylight& day) {
        used=0;
        const auto& h=g.heart;
        const auto& r=g.room();
        origin=h.center();
        float s=sinf(.25f*h.age),c=cosf(.25f*h.age);
        CubePose spin{0,s,0,c};
        for (unsigned i=0;i<r.info.batches;++i) {
            const Batch& b=r.batches[i];
            if (b.object>=HeartMesh && b.object<HeartMesh+8) fragments(v,g,mesh,spin,b,day);
        }
        solidCount=used;
        if (h.wire>0) {
            // Yaw * Z(-45 degrees) for the lattice. The triles have an
            // additional local quarter turn, applied above before tumbling.
            constexpr float a=.9238795325f,b=.3826834324f;
            CubePose outline{-s*b,s*a,-c*b,c*a};
            float jump=.5f*fabsf(sinf(h.age))/g.zoom();
            const Vec3 delta[]={{0,jump,0},{0,-jump,0},{jump,0,0},{-jump,0,0},{0,0,jump},{0,0,-jump},{}};
            constexpr float xy[][2]={{-1,-1},{-1,0},{0,0},{0,1},{1,1},{1,-1}};
            float echo=.05f+.2f*fabsf(cosf(3*h.age));
            for (unsigned j=0;j<7;++j) {
                float alpha=(1-g.fade)*h.wire*(j<6 ? echo : 1);
                u32 pink=0xcbc0ffu|(u32(255*alpha+.5f)<<24);
                u32 inner=0x9314ffu|(u32(255*alpha*.125f+.5f)<<24);
                Vec3 center={origin.x+delta[j].x,origin.y+delta[j].y,origin.z+delta[j].z};
                Vec3 corner[12];
                for (unsigned i=0;i<12;++i)
                    corner[i]=outline.point(center,{xy[i%6][0],xy[i%6][1],i<6 ? -.5f : .5f});
                for (unsigned i=0;i<6;++i) {
                    unsigned next=(i+1)%6;
                    edge(v,corner[i],corner[next],pink);
                    edge(v,corner[6+i],corner[6+next],pink);
                    edge(v,corner[i],corner[i+6],pink);
                }
                for (Vec3 p:pieces) box(v,outline,outline.point(center,p),.5f,inner);
            }
        }
        navResources.uploadLines(used);
    }

    void draw(const View& v,const Game& g,Mesh& mesh,unsigned eye,const Daylight& day) {
        if (g.heart.phase==Game::Heart::Absent) return;
        if (!eye) prepare(v,g,mesh,day);
        UnlitPass pass;
        auto saved=*C3D_GetTexEnv(0);
        C3D_TexBind(0,&mesh.texture(g.room()));
        C3D_SetBufInfo(&navResources.mapBuffers);
        normalBlend();
        v.stereo(true);
        auto transform=[&](float behind) {
            C3D_Mtx matrix=v.matrix;
            Mtx_Translate(&matrix,origin.x-behind*v.nx,origin.y,origin.z-behind*v.nz,true);
            for (auto& row:matrix.r) row=FVec4_Scale(row,.25f);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&matrix);
        };
        solid(0xffffffff);
        if (solidCount) {
            transform(3);
            C3D_DepthTest(true,GPU_ALWAYS,GPU_WRITE_DEPTH);
            C3D_DrawArrays(GPU_TRIANGLES,0,solidCount);
        }
        transform(0);
        if (solidCount) {
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
            auto* env=C3D_GetTexEnv(0);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_PRIMARY_COLOR,GPU_PRIMARY_COLOR);
            C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_ALPHA);
            C3D_TexEnvFunc(env,C3D_RGB,GPU_MULTIPLY_ADD);
            C3D_DrawArrays(GPU_TRIANGLES,0,solidCount);
        }
        if (used>solidCount) {
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
            auto* env=C3D_GetTexEnv(0);
            C3D_TexEnvSrc(env,C3D_Both,GPU_PRIMARY_COLOR);
            C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
            C3D_DrawArrays(GPU_TRIANGLES,solidCount,used-solidCount);
        }
        C3D_SetBufInfo(&mesh.buffers[0]);
        v.apply();
        *C3D_GetTexEnv(0)=saved;
        if (g.heart.phase==Game::Heart::Shine) {
            const auto& room=g.room();
            for (unsigned i=0;i<room.info.sprites;++i) {
                const auto& s=room.sprites[i];
                if (s.type==EffectSprite && s.id==19) endBurst(v,g,s);
            }
            *C3D_GetTexEnv(0)=saved;
        }
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    }
} loveTemple;

