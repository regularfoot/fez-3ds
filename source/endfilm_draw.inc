// The films borrow the map's linear geometry and the menu's star
// texture. No additional frame-sized allocations while playing.
struct EndProjection {
    using F=Finale;
    FilmMesh film{};
    C3D_Tex noise{},target{},clones{},scanlines{};
    bool tvReady=false;
    C3D_FrameBuf low{};
    unsigned w=0,h=0,peak=0,points=0,overflow=0,frames=0;
    bool held=false;

    bool start() {
        if (!C3D_TexInit(&noise,1024,512,GPU_L8) ||
            !fileRead(FEZ_DATA_DIRECTORY "/noise.bin",noise.data,noise.size)) return false;
        C3D_TexSetFilter(&noise,GPU_NEAREST,GPU_NEAREST);
        C3D_TexSetWrap(&noise,GPU_REPEAT,GPU_REPEAT);
        C3D_TexFlush(&noise);
        // The first step below LCD resolution is 300 by 180.
        // Reuse the menu's RGBA surface. The two eyes are submitted in
        // order with a frame split after resolving the left eye. Limit
        // the clear to 320 rows so even native depth storage is large
        // enough (256*320 < 240*400).
        target=menuStars;
        target.width=256; target.height=512;
        C3D_TexSetFilter(&target,GPU_NEAREST,GPU_NEAREST);
        C3D_TexSetWrap(&target,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        C3D_FrameBufAttrib(&low,256,320,false);
        C3D_FrameBufColor(&low,target.data,GPU_RB_RGBA8);
        C3D_FrameBufDepth(&low,screen[0]->frameBuf.depthBuf,screen[0]->frameBuf.depthFmt);
        scanlines=sceneImage.soft[0];
        C3D_TexSetFilter(&scanlines,GPU_NEAREST,GPU_NEAREST);
        C3D_TexSetWrap(&scanlines,GPU_REPEAT,GPU_REPEAT);
        clones=menuStars;
        C3D_TexSetWrap(&clones,GPU_REPEAT,GPU_REPEAT);
        return true;
    }
    void prepare(const Game& g) {
        const auto& e=g.ending;
        if (e.rebuild() && e.frozen && !held) sceneImage.save(false);
        held=e.rebuild() && e.frozen;
        w=h=0;
        if (e.stage!=F::LastVillage || g.flow.screen!=Screen::Play) {
            tvReady=false;
            return;
        }
        ++frames;
        if (e.film==F::Pixelizer && e.pixelStep>=4) {
            w=e.pixelWidth();
            h=e.pixelHeight();
        }
        auto* dst=static_cast<uint32_t*>(menuStars.data);
        if (e.film==F::Space || e.film==F::Dots) memset(dst,0,menuStars.size);
        film.prepare(e,navResources.lines,NavResources::capacity,dst);
        if (film.noise>0) {
            // At the onset of snow all dots have been rasterized. The
            // mesh arena and the small pause snapshot are free again.
            static_assert(FilmScreen::vertices<=NavResources::capacity);
            if (!tvReady) {
                FilmScreen::wave(static_cast<uint8_t*>(scanlines.data));
                C3D_TexFlush(&scanlines);
            }
            unsigned seed=unsigned(e.time/Tick);
            bool off=e.film==F::SwitchOff;
            FilmScreen::grid(navResources.lines,FilmMesh::unit(seed+421),
                             off ? 1 : .425f*film.noise,off ? e.time : 0);
            navResources.uploadLines(FilmScreen::vertices);
        } else if (film.count) navResources.uploadLines(film.count);
        tvReady=film.noise>0;
        if (film.pixels) C3D_TexFlush(&menuStars);
        if (peak<film.count) peak=film.count;
        if (points<film.pixels) points=film.pixels;
        overflow+=film.dropped;
        if (e.film==F::Splash) titleRenderer.prepare(1+e.time*.75f);
    }
    void begin() {
        if (!w || !h) return;
        C3D_FrameBufClear(&low,C3D_CLEAR_ALL,0x000000ff,0);
        C3D_SetFrameBuf(&low);
        C3D_SetViewport(0,0,h,w);
    }
    void resolve(const View& v,unsigned eye) {
        if (!w || !h) return;
        C3D_FrameSplit(CommandFlags);
        C3D_FrameDrawOn(screen[eye]);
        C3D_SetViewport(0,0,screen[eye]->frameBuf.width,screen[eye]->frameBuf.height);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        v.apply(); v.stereo(false);
        C3D_TexBind(0,&target);
        // Resolve the composited RGB as an opaque picture. The fade
        // controls the scene colour, never the coverage of this quad.
        textured();
        C3D_TexEnvSrc(C3D_GetTexEnv(0),C3D_Alpha,GPU_CONSTANT);
        C3D_AlphaTest(false,GPU_ALWAYS,0);
        normalBlend();
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (unsigned j=0;j<4;++j) {
            float x=j&1 ? 1 : 0,y=j&2 ? 1 : 0;
            // The rotated viewport ends at the edge of the framebuffer
            // (row 320), not the unused end of the texture (row 512).
            vertex(lcd(v,x*400,y*240),(1-y)*h/target.width,
                   (low.height-(1-x)*w)/target.height);
        }
        C3D_ImmDrawEnd();
    }
    void field(const View& v) {
        if (!film.count) return;
        C3D_Mtx m;
        Mtx_OrthoTilt(&m,-200,200,-120,120,.1f,1024,false);
        Mtx_Translate(&m,0,0,-512,true);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&m);
        v.stereo(false);
        C3D_DepthTest(film.opaque,GPU_GEQUAL,film.opaque ? GPU_WRITE_ALL : GPU_WRITE_COLOR);
        C3D_AlphaTest(false,GPU_ALWAYS,0);
        C3D_SetBufInfo(&navResources.mapBuffers);
        if (film.additive) {
            // DotsAplenty darkens the white backdrop once per projected
            // face, then adds the coloured light of those same faces.
            normalBlend();
            solid(0x66000000);
            C3D_DrawArrays(GPU_TRIANGLES,0,film.count);
        }
        auto* env=C3D_GetTexEnv(0);
        C3D_TexEnvSrc(env,C3D_Both,GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
        if (film.additive) C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
        C3D_DrawArrays(GPU_TRIANGLES,0,film.count);
        if (film.additive) normalBlend();
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        v.apply();
    }
    void noiseLayer(const View& v,const F& e,float opacity) {
        if (opacity<=0) return;
        unsigned seed=unsigned(e.time/Tick);
        float u=FilmMesh::unit(seed),t=FilmMesh::unit(seed+421);
        texturedOpacity(opacity);
        C3D_TexBind(0,&noise);
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (unsigned j=0;j<4;++j) {
            float x=j&1 ? 1 : 0,y=j&2 ? 1 : 0;
            vertex(lcd(v,400*x,240*y),u+x*400/1024,t+y*240/512);
        }
        C3D_ImmDrawEnd();
    }
    void television(const View& v,const F& e) {
        // The room shader already generates a second pair of screen
        // coordinates. Use them for the independently scrolling snow.
        bool off=e.film==F::SwitchOff;
        unsigned seed=unsigned(e.time/Tick);
        C3D_Mtx m;
        Mtx_OrthoTilt(&m,-200,200,-120,120,.1f,1024,false);
        Mtx_Translate(&m,0,0,-512,true);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&m);
        v.stereo(false);
        constexpr float u=F::filmWidth*.5f/1024,vScale=F::filmHeight*.5f/512;
        C3D_FVUnifSet(GPU_VERTEX_SHADER,playerLight.uv,u,vScale,
                      u+FilmMesh::unit(seed),vScale+FilmMesh::unit(seed+421));
        C3D_TexBind(0,&scanlines);
        C3D_TexBind(1,&noise);
        C3D_SetBufInfo(&navResources.mapBuffers);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        auto* env=C3D_GetTexEnv(0);
        const auto saved=*env;
        solid(unsigned(FilmMesh::ch(film.noise))<<24);
        C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_TEXTURE1);
        C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);
        C3D_TexEnvScale(env,C3D_RGB,GPU_TEVSCALE_2);
        normalBlend();
        C3D_DrawArrays(GPU_TRIANGLES,0,FilmScreen::vertices);
        *C3D_GetTexEnv(0)=saved;
        playerLight.resetUV();
        v.apply();
        v.stereo(false);
        if (off) fadeQuad(v,0xffffff,1-FilmMesh::sq(1-bounded(e.time*2)));
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&m);
        C3D_SetBufInfo(&navResources.mapBuffers);
        solid(0xffffffff);
        C3D_TexEnvSrc(C3D_GetTexEnv(0),C3D_RGB,GPU_PRIMARY_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ZERO,GPU_SRC_COLOR,GPU_ONE,GPU_ZERO);
        C3D_DrawArrays(GPU_TRIANGLES,0,FilmScreen::vertices);
        normalBlend();
        *C3D_GetTexEnv(0)=saved;
        v.apply();
        if (off) fadeQuad(v,0,e.time-1);
    }
    void drum(const View& v,const Game& g,Mesh& mesh) {
        auto& e=g.ending;
        if (e.stage!=F::LastVillage || (e.film!=F::Solo && e.film!=F::JumpUp)) return;
        UnlitPass pass;
        field(v);
        bool solo=e.film==F::Solo;
        float u=bounded(e.time/(solo ? 15 : 4.5f)*25);
        float a=solo ? 1-powf(1-u,3) : 1-u*u*u;
        if (a>0) {
            auto& r=g.room();
            C3D_TexBind(0,&mesh.texture(r));
            C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
            for (unsigned i=0;i<r.info.sprites;++i) {
                auto& s=r.sprites[i];
                if (s.type!=EffectSprite || s.id!=20) continue;
                float size=(solo ? 14-2*sinf(e.time*5) : 10-2*sinf(e.time*5))*a;
                texturedOpacity(a/3);
                Vec3 p=g.player.pos; p.y+=Player::Height*.5f;
                planeQuad(v,r.info.atlas,r.frame(s.idle,0),p,{v.nz,0,-v.nx},{0,1,0},size,size);
            }
            normalBlend();
        }
        v.stereo(true);
        textured();
    }
    bool standalone(const F& e) const {
        return e.stage==F::LastVillage &&
            ((e.film>=F::GridWait && e.film<F::DrumZoom) || e.film==F::Splash ||
             e.film>=F::Space || (e.film==F::ZoomOut && e.time>=32));
    }
    void draw(const View& v,const Game& g,unsigned eye) {
        UnlitPass pass;
        const auto& e=g.ending;
        v.apply(); v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        if (e.film==F::ZoomOut) {
            fadeQuad(v,FilmMesh::blue,sineEase((e.time-25)/7));
            return;
        }
        if (e.film==F::Splash) {
            titleRenderer.draw(v);
            return;
        }
        if (e.film==F::Pixelizer) {
            // The last white square and the cap belong to the same
            // low-resolution image as the departing player sprite.
            field(v);
            resolve(v,eye);
            return;
        }
        fadeQuad(v,film.clear,1);
        if (film.scatter>0) noiseLayer(v,e,.035f*film.scatter);
        if (film.pixels) {
            C3D_TexBind(0,film.repeated ? &clones : &menuStars);
            texturedOpacity(1);
            if (film.repeated) {
                float u=e.radius/600;
                uiStrip(v,0,0,400,240,(1-u)*256,(1-u)*128,512*u,256*u);
            } else uiStrip(v,0,0,400,240,0,0,400,240);
        }
        field(v);
        if (e.film==F::Dots) fadeQuad(v,FilmMesh::violet,1-sineEase(e.time/2));
        if (film.noise>0) television(v,e);
    }
} endProjection;
