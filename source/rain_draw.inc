// The flash has four different brightnesses across the sky. Bits 6
// and 7 hold the last opaque sky group. No geometry has written depth yet.
void lightningSky(const View& v,const Game& g,Mesh& mesh) {
    UnlitPass pass;
    bool tagged=stencilAvailable();
    float flash=g.machines.lightning*(1-g.fade);
    v.stereo(false);
    normalBlend();
    for (unsigned group=0;group<(tagged ? 4u : 1u);++group) {
        if (tagged) C3D_StencilTest(true,GPU_EQUAL,group<<6,192,0);
        unsigned gray=unsigned((1-.1f*group)*255+.5f);
        fadeQuad(v,0x010101u*gray,flash);
    }
    v.stereo(true);
    if (g.rain.bolt>0) {
        if (tagged) C3D_StencilTest(true,GPU_NOTEQUAL,192,192,0);
        const auto& w=g.rain;
        C3D_TexBind(0,&navResources.weather);
        solid(0x9afdffu|(unsigned(w.bolt*(1-g.fade)*255+.5f)<<24));
        auto* env=C3D_GetTexEnv(0);
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0,GPU_CONSTANT);
        C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);
        C3D_AlphaTest(true,GPU_GREATER,0);
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (int k=0;k<4;++k) {
            // The first eight columns of the bolt are transparent. They
            // now store the drop and spray masks and are outside this UV.
            float x=k&1 ? 8 : -7.5f,y=k&2 ? -16 : 16;
            vertex({w.origin.x+w.right.x*x,w.origin.y+y,w.origin.z+w.right.z*x},
                   k&1 ? 1.f : 8.f/256,k&2 ? 1.f : 0.f);
        }
        C3D_ImmDrawEnd();
        C3D_TexBind(0,&mesh.texture(g.room()));
    }
    if (tagged) C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
    textured();
}

struct RainRenderer {
    unsigned quads=0;
    void prepare(const View& v,const Game& g) {
        quads=0;
        auto put=[&](Vec3 p,float height,float alpha,bool splash) {
            if (alpha<.5f || (!v.perspective && (fabsf(v.right(p))>v.halfWidth+.4f ||
                fabsf(p.y-v.center.y)>v.halfHeight+height*.5f))) return;
            auto* dst=navResources.lines+NavResources::rainStart+quads++*4;
            int x=int(roundf(p.x*64)),z=int(roundf(p.z*64)),y=int(roundf(p.y*64));
            int h=int(roundf(height*32)),dx=int(roundf(v.nz*2)),dz=int(roundf(-v.nx*2));
            for (int k=0;k<4;++k) {
                int sign=(k&1) ? 1 : -1;
                dst[k]={int16_t(x+sign*dx),int16_t(y+(k&2 ? -h : h)),int16_t(z+sign*dz),64,
                        int16_t(splash ? 288 : (k&1 ? 128 : 0)),
                        int16_t(splash ? 16 : (k&2 ? 2048 : 0)),
                        145,182,255,uint8_t(alpha+.5f)};
            }
        };
        const auto& w=g.rain;
        for (unsigned i=0;i<w.count;++i) {
            const auto& d=w.drops[i];
            put(d.pos,d.length,d.alpha*bounded((.6f-d.age)/.06f),false);
        }
        for (unsigned i=0;i<w.splashes;++i) {
            const auto& p=w.spray[i];
            put(p.pos,.0625f,p.alpha*bounded((.275f-p.age)/.1375f),true);
        }
        navResources.uploadLines(quads*4,false,NavResources::rainStart);
    }

    void draw(const View& v,const View& ui,const Game& g,Mesh& mesh,unsigned eye) {
        UnlitPass pass;
        normalBlend();
        if (g.machines.lightning>0) {
            // The far plane only darkens pixels occupied by the landscape.
            // Use depth to include characters and props on both depth formats.
            ui.apply();
            ui.stereo(false);
            C3D_DepthTest(true,GPU_LESS,GPU_WRITE_COLOR);
            solid(unsigned(255*g.machines.lightning+.5f)<<24);
            C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
            for (int k=0;k<4;++k)
                vertex(ui.point(k&1 ? ui.halfWidth : -ui.halfWidth,
                                k&2 ? -ui.halfHeight : ui.halfHeight,-84));
            C3D_ImmDrawEnd();
            v.apply();
        }
        v.stereo(true);
        if (!eye) prepare(v,g);
        if (quads) {
            C3D_TexBind(0,&navResources.weather);
            auto* env=C3D_GetTexEnv(0);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_PRIMARY_COLOR,GPU_CONSTANT);
            C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0,GPU_PRIMARY_COLOR);
            C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);
            C3D_TexEnvColor(env,rgb({1-g.fade,1-g.fade,1-g.fade}));
            C3D_AlphaTest(true,GPU_GREATER,0);
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
            C3D_SetBufInfo(&navResources.mapBuffers);
            C3D_DrawElements(GPU_TRIANGLES,quads*6,C3D_UNSIGNED_SHORT,
                             navResources.starIndices+6*(NavResources::rainStart/4));
            C3D_SetBufInfo(&mesh.buffers[0]);
            C3D_TexBind(0,&mesh.texture(g.room()));
        }
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        textured();
    }
} rainfall;

