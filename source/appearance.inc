// All fragment colours for a particular tick must match between the eyes.
// Colour changes last one to five frames, with three times as many singles as
// pairs and a separate phase for every object.
u32 glitchColour(unsigned seed,float age) {
    constexpr u32 colours[]={0xff0000ff,0xff00ff00,0xffff0000,0xff00ffff,0xffff00ff,0xffffff00};
    unsigned frame=unsigned(age/Tick+.5f);
    unsigned change=0;
    do {
        seed=1664525u*seed+1013904223u;
        change+=1+((seed>>9)%5);
    } while (change<=frame);
    unsigned primary=seed>>30;
    return colours[primary==3 ? 3+(seed>>16)%3 : primary];
}

// The projected texture uses the final, stereo-adjusted vertex. Sampling
// through the mesh directly also covers the 16-bit depth-buffer fallback.
template<class Draw>
void drawAppearance(const View& v,float age,bool vanishing,unsigned seed,
                    C3D_Tex& atlas,Draw draw) {
    UnlitPass pass;
    auto* env=C3D_GetTexEnv(0);
    auto previous=*env;
    auto whiteMix=[&](float f) {
        textured(0xffffffu|(unsigned(255*bounded(f))<<24));
        C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_CONSTANT,GPU_CONSTANT);
        C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_COLOR,
                        GPU_TEVOP_RGB_SRC_ALPHA);
        C3D_TexEnvFunc(env,C3D_RGB,GPU_INTERPOLATE);
    };
    if (age<1) {
        float alpha=1-powf(1-bounded(age),5);
        if (vanishing) whiteMix(alpha);
        else texturedOpacity(alpha,0xffffff);
        float direction=v.horizontal<0 ? -1.f : 1.f;
        C3D_FVUnifSet(GPU_VERTEX_SHADER,starScaleLoc,
                      direction*v.halfWidth/4,-direction*v.halfHeight/4,0,0);
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,vertexEffectLoc,true);
        C3D_TexBind(0,&holeStars);
        draw();
        C3D_TexBind(0,&atlas);
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,vertexEffectLoc,false);
    } else {
        if (age<=2) solid(glitchColour(seed,age));
        else if (vanishing) {
            float opacity=1-bounded((age-2)*2);
            solid(0xffffffu|(unsigned(255*opacity)<<24));
        } else {
            float f=bounded((age-2)*4);
            whiteMix(f*f);
        }
        draw();
    }
    *C3D_GetTexEnv(0)=previous;
    C3D_AlphaTest(true,GPU_GREATER,127);
}
