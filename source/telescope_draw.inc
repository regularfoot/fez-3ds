// The stencil of the original field is a square with a one-texel rim.
// On the rotated 3DS framebuffer a centred scissor gives the same mask
// and keeps early rejection enabled for the full-screen sky gradient.
void drawTelescope(const View& v,const Game& g,unsigned side) {
    auto& t=g.scope;
    auto& r=g.room();
    float opacity=sinf(bounded(t.fade/.75f)*float(M_PI/2));
    if (opacity<=0) return;
    v.apply();
    v.stereo(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    fadeQuad(v,0,opacity);
    float extent=256.f*fminf(v.halfWidth/640.f,v.halfHeight/360.f);
    unsigned w=screen[side]->frameBuf.width/2,h=screen[side]->frameBuf.height/2;
    unsigned half=unsigned(roundf(extent*254/256*w/v.halfHeight));
    auto aperture=[&]() { C3D_SetScissor(GPU_SCISSOR_NORMAL,w-half,h-half,w+half,h+half); };
    auto reset=[]() { C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0); };
    aperture();
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
    drawSky(v,g,0xffffffu|(unsigned(opacity*255)<<24),true);
    normalBlend();
    reset();
    C3D_TexBind(0,&meshes[1].texture(r));
    auto image=[&](unsigned clip,float amount) {
        if (amount<1.f/255) return;
        auto& f=r.frame(clip,0);
        texturedOpacity(amount);
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (int i=0;i<4;++i) {
            float x=i&1 ? 1 : 0,y=i&2 ? 1 : 0;
            vertex(v.point((2*x-1)*extent,(1-2*y)*extent,0),
                   (f.x+x*f.w)/r.info.atlas,(f.y+y*f.h)/r.info.atlas);
        }
        C3D_ImmDrawEnd();
    };
    float night=g.sun.night();
    image(r.sprites[r.eyepiece+2].idle,opacity*(1-night));
    aperture();
    bool blinking=t.direction==3;
    auto& stars=r.sprites[r.eyepiece+unsigned(blinking)];
    unsigned field=blinking ? unsigned(t.field()) : t.direction;
    image(field==0 ? stars.idle : field==1 ? stars.walk : stars.talk,opacity*night);
    reset();
}
