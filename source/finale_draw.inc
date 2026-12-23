// Final levels use the same local art, sprite atlas and item models as
// the interactive world. All animation and random samples come from Game.
void finalPortal(const View& v,const Game& g,const Frame& f) {
    const auto& e=g.ending;
    const auto& p=e.origin;
    const float inv=1.f/g.room().info.atlas;
    // Intersect the ray through the eight-trile mask with the enclosing
    // sixteen-trile cube. At a corner the face changes partway across
    // the opening. Split the strip there so the UVs do not wrap.
    if (fabsf(v.nz)<.00001f) return;
    float x0=8*v.nx/fabsf(v.nz);
    float bounds[]={-4,fmaxf(-4,fminf(4,-8-x0)),fmaxf(-4,fminf(4,8-x0)),4};
    float du=v.right(p)/48, dv=.1f-(p.y-v.center.y)/48;
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    textured();
    for (unsigned j=0;j<3;++j) {
        if (bounds[j+1]-bounds[j]<.0001f) continue;
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (unsigned k=0;k<4;++k) {
            float x=bounds[j+(k&1)],y=k&2 ? -4 : 4;
            float sx=j==1 ? copysignf(1,v.nz)*(x+x0) : (j ? -1 : 1)*v.nz*((j ? 8 : -8)-x)/v.nx;
            float s=bounded(.5f+sx/16+du),t=bounded(.5f-y/16+dv);
            vertex({p.x+x,p.y+y,p.z},(f.x+.5f+s*(f.w-1))*inv,(f.y+.5f+t*(f.h-1))*inv);
        }
        C3D_ImmDrawEnd();
    }
}

void endBurst(const View& v,const Game& g,const Sprite& s) {
    auto& e=g.ending;
    if (e.glow<=0) return;
    const auto& r=g.room();
    bool last=e.stage==Finale::Shine || g.location==AreaTempleOfLove;
    float inv=1.f/r.info.atlas;
    const auto& ray=r.frame(s.walk,0);
    C3D_DepthTest(last,GPU_GEQUAL,GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
    if (!last) textured();
    for (unsigned i=0;i<e.rays;++i) {
        const auto& b=e.beam[i];
        if (b.light<=0) continue;
        float a=b.angle,c=cosf(a),t=sinf(a),yaw=cosf(b.yaw),z=-sinf(b.yaw);
        float len=b.length*e.scale*(last ? 1 : .25f+.75f*b.light);
        float h=.5f*b.width*e.scale*(last ? 1 : .5f+.5f*b.light);
        if (last) solid(0xffffffu|(unsigned(255*b.light)<<24));
        else texturedOpacity(.15f*b.light);
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (unsigned k=0;k<6;++k) {
            // The broad end has two interior vertices to retain the
            // narrow, bright centre of the original smooth-ray texture.
            constexpr unsigned order[]={1,0,2,5,3,4};
            constexpr float edge[]={-.1f,-1,-.1f,.1f,1,.1f};
            unsigned j=order[k];
            bool outside=j!=0 && j!=5;
            float x=outside ? len : 0;
            float y=h*edge[j]*(last && j!=1 && j!=4 ? 5 : 1);
            float dx=x*c-y*t,across=dx*yaw,d=dx*z;
            float uv=j==0 ? 0 : j==5 ? 1 : .5f+.5f*edge[j];
            vertex({e.origin.x+v.nz*across+v.nx*d,e.origin.y+x*t+y*c,
                    e.origin.z-v.nx*across+v.nz*d},(ray.x+outside*ray.w)*inv,(ray.y+uv*ray.h)*inv);
        }
        C3D_ImmDrawEnd();
    }
    const auto& flare=r.frame(s.idle,0);
    if (g.location==AreaTempleOfLove) normalBlend();
    texturedOpacity(e.glow);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    float size=fminf(e.glare,2048);
    planeQuad(v,r.info.atlas,flare,e.origin,{v.nz,0,-v.nx},{0,1,0},size,size);
    normalBlend();
}

void endBox() {
    // All six faces, depth writes off. The individual cubes have their
    // own depth so a filled cell only covers the corresponding surface.
    constexpr unsigned corners[]={0,1,2,3,4,6,5,7,0,4,1,5,2,3,6,7,0,2,4,6,1,5,3,7};
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    for (unsigned j=0;j<24;j+=4) for (unsigned i:quad) {
        unsigned v=corners[j+i];
        vertex({v&1 ? 2.f : -2.f,v&2 ? 2.f : -2.f,v&4 ? 2.f : -2.f});
    }
    C3D_ImmDrawEnd();
}
void finalModel(const View& v,const Game& g,Mesh& mesh) {
    const auto& e=g.ending;
    if (e.stage==Finale::Zoom) return;
    const auto& r=g.room();
    C3D_Mtx spin=v.matrix;
    Mtx_Translate(&spin,0,6,0,true);
    Mtx_RotateY(&spin,e.angle+float(M_PI/2),true);
    Mtx_RotateX(&spin,.61547970867f,true);
    Mtx_RotateY(&spin,-.7853981634f,true);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&spin);
    if (e.hex) {
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        C3D_TexBind(0,&mesh.texture(r));
        textured();
        for (unsigned i=0;i<r.info.batches;++i) {
            auto& b=r.batches[i];
            if (b.object!=Hexahedron) continue;
            C3D_SetBufInfo(&mesh.buffers[b.page]);
            C3D_DrawElements(GPU_TRIANGLES,b.count,C3D_UNSIGNED_SHORT,mesh.at(b.start));
        }
    } else {
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
        solid(e.light);
        endBox();
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        C3D_SetBufInfo(&navResources.buffers);
        C3D_TexBind(0,&navResources.atlas);
        for (unsigned i=0;i<e.count;++i) {
            if (!e.colors[i]) continue;
            C3D_Mtx model=spin;
            Mtx_Translate(&model,float((i>>2)&3)-1.5f,float(i>>4)-1.5f,float(i&3)-1.5f,true);
            textured(e.colors[i]);
            navResources.model(model,i<g.awardedGold() ? 1 : 2);
        }
    }
    v.apply();
}

void drawFinale(const View& v,const Game& g,Mesh& mesh) {
    const auto& e=g.ending;
    if (e.stage==Finale::Off || e.stage==Finale::Exhibit || e.stage==Finale::LastVillage) return;
    UnlitPass pass;
    v.apply();
    v.stereo(true);
    const auto& r=g.room();
    if (e.rebuild()) {
        finalModel(v,g,mesh);
        if (!e.hex) {
            v.stereo(false);
            C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
            if (e.stage==Finale::Zoom) {
                float u=1-bounded(e.time/10);
                fadeQuad(v,0,u*u);
            }
            // Invert the framebuffer with the blend unit. This avoids
            // a 2x supersampled render target copy for each eye.
            C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE_MINUS_DST_COLOR,GPU_ZERO,GPU_ONE,GPU_ZERO);
            solid(0xffffffff);
            screenQuad(v);
            normalBlend();
            v.stereo(true);
        }
    }
    C3D_TexBind(0,&mesh.texture(r));
    for (unsigned i=0;i<r.info.sprites;++i) {
        const auto& sprite=r.sprites[i];
        if (sprite.type!=EffectSprite || sprite.id!=19) continue;
        if (e.stage==Finale::Portal) finalPortal(v,g,r.frame(sprite.talk,0));
        if (e.white>0) {
            v.stereo(false);
            C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
            fadeQuad(v,0xffffff,e.white);
            v.stereo(true);
        }
        endBurst(v,g,sprite);
        break;
    }
    if (e.noise) faults(v,g);
    textured();
}
