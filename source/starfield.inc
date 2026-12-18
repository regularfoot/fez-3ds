// StarField.AddStars, FakePointSpritesEffect and HorizontalTrailsEffect.
// The ceremony cannot open the map. Share its linear vertex stream, build
// both point sprites and trails once, and let the eye shader add disparity.
struct TempleSky {
    unsigned used=0;
    unsigned frames=0,uploads=0,peak=0,clipped=0;
    StarField::Projection last{};

    static uint8_t channel(float v) { return uint8_t(bounded(v)*255+.5f); }
    void quadAt(const View& v,float left,float right,float y,float half,
                Vec3 color,float low,float high) {
        if (used+4>4*StarField::MaxQuads) { ++clipped; return; }
        for (unsigned k=0;k<4;++k) {
            Vec3 p=v.point((k&1 ? right : left)/v.pixels,(y+(k&2 ? half : -half))/v.pixels,-28);
            float strength=k&1 ? high : low;
            // PICA short4 positions use homogeneous W. The higher fixed
            // point scale keeps one-pixel trails steady at the hat zoom.
            navResources.lines[used++]={int16_t(roundf(p.x*256)),int16_t(roundf(p.y*256)),
                int16_t(roundf(p.z*256)),256,0,0,channel(color.x*strength),
                channel(color.y*strength),channel(color.z*strength),255};
        }
    }

    void prepare(const View& v,const Game& g,float opacity) {
        ++frames;
        StarField::Projection next{v.center,v.nx,v.nz,g.zoom(),opacity,g.ritual.trailTime};
        if (navResources.holdsStars && next==last) return;
        ++uploads;
        last=next;
        used=0;
        StarField::project(next,
            [&](float left,float right,float y,float half,Vec3 color,float low,float high) {
                quadAt(v,left,right,y,half,color,low,high);
            });
        if (used/4>peak) peak=used/4;
        navResources.uploadLines(used,true);
    }

    void draw(const View& v,const Game& g,unsigned eye) {
        float opacity=g.skyFade();
        if (!opacity) return;
        if (!eye) prepare(v,g,opacity);
        v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        solid(0x341624|(unsigned(255*opacity)<<24));
        screenQuad(v);
        v.stereo(true);
        if (!used) return;
        UnlitPass unlit;
        // Projected points use 8 fractional bits instead of the usual 6.
        C3D_Mtx sky=v.matrix;
        for (unsigned i=0;i<4;i++) sky.r[i]=FVec4_Scale(sky.r[i],.25f);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&sky);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
        C3D_TexEnvSrc(C3D_GetTexEnv(0),C3D_Both,GPU_PRIMARY_COLOR);
        C3D_SetBufInfo(&navResources.mapBuffers);
        C3D_DrawElements(GPU_TRIANGLES,(used/4)*6,C3D_UNSIGNED_SHORT,navResources.starIndices);
        v.apply();
        normalBlend();
    }
};
TempleSky templeSky;
