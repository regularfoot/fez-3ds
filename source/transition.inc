// Screens and the two ends of a faraway flight read the game's own
// completed display transfer after C3D_FRAME_SYNCDRAW. Both LCD views have
// their own texture, so a menu never briefly shows the other eye's image.
struct ScreenCapture {
    C3D_Tex full[2]{},soft[2]{};
    u8* previous[2]{};
    unsigned views=0;
    bool init() {
        for (auto& t:full) {
            if (!C3D_TexInit(&t,512,256,GPU_RGB8)) return false;
            C3D_TexSetFilter(&t,GPU_LINEAR,GPU_LINEAR);
            C3D_TexSetWrap(&t,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        }
        for (auto& t:soft) {
            if (!C3D_TexInit(&t,128,64,GPU_RGB8)) return false;
            C3D_TexSetFilter(&t,GPU_LINEAR,GPU_LINEAR);
            C3D_TexSetWrap(&t,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        }
        return true;
    }
    void release() {
        for (auto& t:full) if (t.data) C3D_TexDelete(&t);
        for (auto& t:soft) if (t.data) C3D_TexDelete(&t);
    }
    void track() {
        previous[0]=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,nullptr,nullptr);
        previous[1]=gfxIs3D() ? gfxGetFramebuffer(GFX_TOP,GFX_RIGHT,nullptr,nullptr) : nullptr;
    }
    void save(bool blur) {
        views=0;
        for (unsigned eye=0;eye<2 && previous[eye];++eye) {
            const u8* image=previous[eye];
            GSPGPU_InvalidateDataCache(image,400*240*3);
            auto* dst=(u8*)full[eye].data;
            auto* reduced=(u8*)soft[eye].data;
            for (unsigned y=0;y<240;y+=4) for (unsigned x=0;x<400;x+=4) {
                unsigned rgb[3]{};
                unsigned base=Canvas::offset(x,y)*3;
                for (unsigned j=0;j<4;++j) for (unsigned i=0;i<4;++i) {
                    const u8* src=image+((x+i)*240+239-y-j)*3;
                    unsigned local=base+3*Canvas::offset(i,j);
                    for (int k=0;k<3;++k) {
                        dst[local+k]=src[k];
                        rgb[k]+=src[k];
                    }
                }
                if (blur) {
                    unsigned at=3*(Canvas::offset(x/4,y/4)-(y/32)*3072);
                    for (int k=0;k<3;++k) reduced[at+k]=u8((rgb[k]+8)/16);
                }
            }
            C3D_TexFlush(&full[eye]);
            if (blur) C3D_TexFlush(&soft[eye]);
            ++views;
        }
    }
    void blend(const View& v,unsigned eye,bool blur,float amount,float magnify=0) {
        if (!views || amount<=0) return;
        eye%=views;
        C3D_TexBind(0,blur ? &soft[eye] : &full[eye]);
        texturedOpacity(amount);
        float margin=blur ? 2 : .5f;
        if (!magnify) {
            uiStrip(v,0,0,400,240,margin,margin,400-2*margin,240-2*margin);
            return;
        }
        // Keep the full-screen corners exact as the world camera moves.
        // Clipping two independently rounded triangles through that camera
        // can lose an AA sample along the shared diagonal on PICA.
        C3D_Mtx screen;
        Mtx_OrthoTilt(&screen,-1,1,-1,1,0,2,false);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&screen);
        float w=(200-margin)/magnify,h=(120-margin)/magnify;
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (unsigned i=0;i<4;++i) {
            float x=i&1 ? 1.f : -1.f,y=i&2 ? -1.f : 1.f;
            vertex({x,y,-1},(200+x*w)/512,(120-y*h)/256);
        }
        C3D_ImmDrawEnd();
        v.apply();
    }
} sceneImage;

// TileTransition uses a single cube, a square frustum and the two screen
// images mapped to perpendicular faces. Hardware perspective interpolation
// keeps the shared edge and the projected text aligned throughout the turn.
void pauseTurn(const View& v,const Flow& f,unsigned eye) {
    C3D_Mtx m;
    Mtx_PerspTilt(&m,float(M_PI/3),1,.1f,100,false);
    Mtx_Translate(&m,0,0,-1.365f,true);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&m);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    v.stereo(false);
    float t=bounded(f.time*1.5f);
    float angle=(1-(1-t)*(1-t))*float(M_PI/2);
    float a=cosf(angle),b=sinf(angle),sign=f.tileAxis<0 ? -1.f : 1.f;
    bool vertical=abs(f.tileAxis)==2;
    for (int face=0;face<2;++face) {
        if ((face?b:a)<.5f/1.365f) continue;
        bool menu=f.paused==bool(face);
        C3D_TexBind(0,menu ? &speechTex : &sceneImage.full[eye%sceneImage.views]);
        unsigned brightness=unsigned(255*(.125f+.875f*(face ? b : 1-b))+.5f);
        textured(0xff000000|brightness*0x10101u);
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (unsigned j=0;j<4;++j) {
            float x=j&1 ? .5f : -.5f,y=j&2 ? -.5f : .5f;
            float q=vertical ? y : x;
            float r=face ? -sign*.5f : q,d=face ? q*sign : .5f;
            float h=a*r+sign*b*d,z=a*d-sign*b*r;
            vertex({vertical ? x : h,vertical ? h : y,z},
                   ((j&1) ? 399.5f : .5f)/512,((j&2) ? 239.5f : .5f)/256);
        }
        C3D_ImmDrawEnd();
    }
}
