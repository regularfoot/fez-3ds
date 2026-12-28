// The PC lightmap is pixelated. Sample it in final screen space, once
// per fragment, so a turn never changes its radius or rotates the pattern.
struct PlayerLight {
    C3D_Tex mask{};
    light::Stamp last{0,0,-1};
    int uv=-1,projected=-1;
    float sx=0,sy=0,cx=0,cy=0;
    bool dolly=false;
    void bind(int coord,int flag) const {
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,flag,active && dolly);
        C3D_FVUnifSet(GPU_VERTEX_SHADER,coord,sx,sy,cx,cy);
    }
    bool active=false;
    C3D_TexEnv saved[5];
    bool init() {
        uv=shaderInstanceGetUniformLocation(program.vertexShader,"haloUV");
        projected=shaderInstanceGetUniformLocation(program.vertexShader,"projectHalo");
        if (uv<0 || projected<0x68 || projected>=0x78) return false;
        resetUV();
        if (!storage::bundled()) return true;
        if (!C3D_TexInit(&mask,256,256,GPU_A8)) return false;
        C3D_TexSetFilter(&mask,GPU_NEAREST,GPU_NEAREST);
        C3D_TexSetWrap(&mask,GPU_CLAMP_TO_BORDER,GPU_CLAMP_TO_BORDER);
        mask.border=0;
        return true;
    }
    void resetUV() {
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,projected,false);
        C3D_FVUnifSet(GPU_VERTEX_SHADER,uv,0,0,0,0);
    }
    void close() {
        if (mask.data) C3D_TexDelete(&mask);
    }
    void begin(const View& v,const View& scene,const Game& g,unsigned side) {
        dolly=scene.perspective;
        active=lights.enabled[g.location];
        if (!active) return;
        Vec3 center=light::anchor(g);
        // Keep the full 16-block canvas when Dot shares the texture.
        const bool single=g.room().info.liquid==Sewer && !g.tour.visible && !g.preview.visible()
            && v.pixels>=16 && v.pixels<=32 && v.pixels==roundf(v.pixels);
        const unsigned pitch=single ? unsigned(v.pixels) : 16;
        if (!side) {
            light::Stamp stamp{};
            stamp.pitch=pitch;
            if (g.tour.visible || g.preview.visible()) {
                Vec3 other=light::snap(g.tour.visible ? g.dot() : g.preview.center);
                float scale=g.tour.visible ? g.tour.scale : g.preview.scale;
                stamp.dx=int(roundf(16*(v.right(other)-v.right(center))));
                stamp.dy=int(roundf(16*(center.y-other.y)));
                stamp.size=int(roundf(128*bounded(scale*2)));
            }
            if (!stamp.same(last)) {
                stamp.write(static_cast<u8*>(mask.data),lights);
                C3D_TexFlush(&mask);
                last=stamp;
            }
        }
        C3D_TexBind(1,&mask);
        float dir=v.horizontal<0 ? -1.f : 1.f;
        const float unit=pitch/256.f;
        float x=v.right(center)*unit,y=(center.y-v.center.y)*unit;
        if (single) {
            x=roundf(x*256)/256;
            y=roundf(y*256)/256;
        }
        sx=dir*v.halfWidth*unit; sy=-dir*v.halfHeight*unit;
        cx=.5f-x; cy=.5f-y;
        if (dolly) {
            // The original light is a camera-facing plane one block in
            // front of Gomez. Project its center for this eye, keeping
            // the mask diameter constant in world units during the dolly.
            const float radius=cosf(g.sight.pitch);
            auto a=light::snap({center.x-radius*scene.nx,center.y-sinf(g.sight.pitch),
                                center.z-radius*scene.nz});
            auto p=Mtx_MultiplyFVecH(&scene.matrix,FVec3_New(a.x,a.y,a.z));
            float z=fmaxf(p.w,.25f);
            float h=z*tanf(glasses_view::VerticalFov*.5f*g.sight.blend)*unit;
            sx=dir*h*(400.f/240); sy=-dir*h;
            cx=.5f-sx*p.y/z; cy=.5f-sy*p.x/z;
            // Sky uses the orthographic screen projection.
        }
        C3D_FVUnifSet(GPU_VERTEX_SHADER,uv,sx,sy,cx,cy);
        v.apply();
        v.stereo(true);
        for (int i=0;i<5;++i) saved[i]=*C3D_GetTexEnv(i+1);
    }
    void sky(bool enabled) {
        if (!active) return;
        auto* e=C3D_GetTexEnv(2);
        if (enabled) {
            C3D_TexEnvSrc(e,C3D_Alpha,GPU_PREVIOUS,GPU_TEXTURE1);
            C3D_TexEnvFunc(e,C3D_Alpha,GPU_MODULATE);
        } else *e=saved[1];
    }
    void terrain(const Room& r,u32 fade) {
        if (!active) return;
        auto combine=[](int id,GPU_COMBINEFUNC fn,GPU_TEVSRC a,GPU_TEVSRC b,
                        GPU_TEVSRC c=GPU_PRIMARY_COLOR) {
            auto* e=C3D_GetTexEnv(id);
            C3D_TexEnvInit(e);
            C3D_TexEnvSrc(e,C3D_RGB,a,b,c);
            C3D_TexEnvFunc(e,C3D_RGB,fn);
            return e;
        };
        if (r.cmy()) {
            // The cyan walls vanish outside the lights. The timed magenta
            // crystals and yellow pickups remain self-illuminated.
            auto* e=combine(1,GPU_SUBTRACT,GPU_TEXTURE0,GPU_TEXTURE0);
            C3D_TexEnvOpRgb(e,GPU_TEVOP_RGB_SRC_R,GPU_TEVOP_RGB_SRC_G);
            C3D_TexEnvScale(e,C3D_RGB,GPU_TEVSCALE_2);
            e=combine(2,GPU_ADD,GPU_PREVIOUS,GPU_TEXTURE1);
            C3D_TexEnvOpRgb(e,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_ALPHA);
            combine(3,GPU_MODULATE,GPU_TEXTURE0,GPU_PREVIOUS);
        } else {
            // The unlit ramp maps both darkest greens to #204631 and the
            // platform edge (#aec440) to #527f39. Blend only the lit samples
            // back to the original palette, retaining texture alpha for Z.
            C3D_TexEnvColor(combine(1,GPU_SUBTRACT,GPU_TEXTURE0,GPU_CONSTANT),0xff397f52);
            C3D_TexEnvColor(combine(2,GPU_MODULATE,GPU_PREVIOUS,GPU_CONSTANT),0xffffd38b);
            C3D_TexEnvColor(combine(3,GPU_ADD,GPU_PREVIOUS,GPU_CONSTANT),0xff314620);
            auto* e=combine(4,GPU_INTERPOLATE,GPU_TEXTURE0,GPU_PREVIOUS,GPU_TEXTURE1);
            C3D_TexEnvOpRgb(e,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_ALPHA);
        }
        C3D_TexEnvColor(combine(5,GPU_MODULATE,GPU_PREVIOUS,GPU_CONSTANT),fade);
    }
    void end(const View& v) {
        if (!active) return;
        for (int i=0;i<5;++i) *C3D_GetTexEnv(i+1)=saved[i];
        resetUV();
        v.apply();
        v.stereo(true);
        active=false;
    }
} playerLight;
