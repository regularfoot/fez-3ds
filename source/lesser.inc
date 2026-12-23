// LesserWarp.Draw uses a stationary star field seen through the moving
// opening. Keep this mask separate from the receiver and silhouette bits.
void drawGateFx(const View& v,const Game& g) {
    using W=LesserWarp;
    const auto& w=g.warp;
    const auto& r=g.room();
    Vec3 a=r.gatePanel();
    if (r.hubGate() && !w.count && !w.intensity) return;
    if (fabsf(v.right(a))>v.halfWidth+4 || a.y>v.center.y+v.halfHeight+4 ||
        a.y<v.center.y-v.halfHeight-6) return;
    const Frame *stars=nullptr,*gradient=nullptr,*dust=nullptr;
    for (unsigned i=0;i<r.info.sprites;++i) {
        const auto& s=r.sprites[i];
        if (s.type!=EffectSprite) continue;
        if (s.id==12) stars=&r.frame(s.idle,0);
        if (s.id==13) gradient=&r.frame(s.idle,0);
        if (s.id==14) dust=&r.frame(s.idle,0);
    }
    if (!stars || !gradient || !dust) return;
    C3D_TexBind(0,&meshes[r.info.atlas==1024].texture(r));
    if (r.lesserGate()) {
        float t=w.rise()*float(M_PI/2);
        Vec3 c=w.origin(a,true);
        float phi=w.side*float(M_PI/2)+w.angle, co=cosf(phi),si=sinf(phi);
        const bool stencil=stencilAvailable();
        constexpr u8 aperture=8;
        if (stencil) {
            solid(0);
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITEMASK(0));
            C3D_StencilTest(true,GPU_ALWAYS,aperture,aperture,aperture);
            C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
        } else {
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
            textured();
        }
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (int i=0;i<4;++i) {
            float x=(i&1) ? 1.f : -1.f,y=(i&2) ? -1.f : 1.f;
            float z=-y*cosf(t);
            vertex({c.x+x*co+z*si,c.y+y*sinf(t),c.z+z*co-x*si},
                   (stars->x+32+x*16)/r.info.atlas,(stars->y+32-y*16)/r.info.atlas);
        }
        C3D_ImmDrawEnd();
        if (stencil) {
            C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
            C3D_StencilTest(true,GPU_EQUAL,aperture,aperture,0);
            C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
            v.stereo(false);
            textured();
            float left=4*floorf((v.right(c)-1.6f)/4);
            float bottom=4*floorf((c.y-v.center.y-1.6f)/4);
            for (int j=0;j<2;++j) for (int i=0;i<2;++i)
                billboard(v,r.info.atlas,*stars,v.point(left+4*i,bottom+4*j,0),0);
            v.stereo(true);
            C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
        }
    }
    if (!w.count && w.phase==W::Down) return;
    if (w.count) {
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
        C3D_AlphaTest(false,GPU_ALWAYS,0);
        auto* env=C3D_GetTexEnv(0);
        C3D_TexEnvSrc(env,C3D_Both,GPU_TEXTURE0,GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env,C3D_Both,GPU_MODULATE);
        UnlitPass unlit;
        const float uv=16384.f/r.info.atlas;
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (unsigned i=0;i<w.count;++i) {
            const auto& particle=w.particles[i];
            Vec3 p=particle.pos;
            if (fabsf(p.y-v.center.y)>v.halfHeight+.125f) continue;
            float brightness=w.fade*particle.brightness(),gain=255*brightness;
            float alpha=255*(1+(particle.alpha-1)*brightness);
            for (unsigned k:quad) {
                float x=(k&1 ? .125f : -.125f),y=(k&2 ? -.125f : .125f);
                C3D_ImmSendAttrib((p.x+x*v.nz)*64,(p.y+y)*64,(p.z-x*v.nx)*64,64);
                C3D_ImmSendAttrib(uv*(dust->x+(k&1 ? dust->w : 0)),
                                  uv*(dust->y+(k&2 ? dust->h : 0)),0,1);
                C3D_ImmSendAttrib(particle.color.x*gain,particle.color.y*gain,particle.color.z*gain,alpha);
            }
        }
        C3D_ImmDrawEnd();
        normalBlend();
        textured();
    }
    if (w.hidden() || !w.intensity) return;
    // The three independently oscillating groups share the original
    // gradient. During activation they converge into a tall white beam.
    float seconds=w.travelling ? w.time : 0;
    float power=powf(bounded((seconds-1)*.5f),3);
    float length=(.9f*powf(bounded((seconds-3)/1.25f),10)+.1f*power)*v.halfWidth;
    float collapse=.6f*powf(bounded((seconds-3)/1.375f),10)+.4f*power;
    float width=1-.9375f*collapse;
    float height=length+((w.phase==W::Rising || w.phase==W::Lowering) ? .25f+.75f*w.rise() : 1);
    float spread=1-powf(bounded((seconds-2)*.5f),7);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    for (int i=0;i<3;++i) {
        float offset=i*float(M_PI/2);
        float x=cosf(w.clock*.5f+offset+seconds*seconds)*(.75f+.1f*length)*spread;
        float y=.375f*sinf(w.clock*1.5f+offset)-1.125f*length+(i-1)*.3f;
        Vec3 foot{a.x+x*v.nz,a.y-2+y+.75f*height,a.z-x*v.nx};
        texturedOpacity(w.intensity,unsigned(255*w.intensity)<<(i*8));
        billboard(v,r.info.atlas,*gradient,foot,width*.5f,false,width,4.5f*height);
    }
    normalBlend();
}
