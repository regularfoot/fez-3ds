// Every destination has its own moving diorama. Use the actual mask on
// the outer face of the gate, including both visible faces during a turn.
struct GateRenderer {
    GateAtlas bank{};
    C3D_Tex texture{};
    bool start() {
        if (!C3D_TexInit(&texture,512,512,GPU_RGBA8)) return false;
        auto* file=fopen(FEZ_DATA_DIRECTORY "/portals.bin","rb");
        bool ok=bank.read(file,texture.data);
        if (file) fclose(file);
        if (!ok) return false;
        C3D_TexSetFilter(&texture,GPU_NEAREST,GPU_NEAREST);
        C3D_TexSetWrap(&texture,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        C3D_TexFlush(&texture);
        return true;
    }
    const View* view=nullptr;
    unsigned face=0;
    Vec3 center{};
    float aperture=0,half=0;
    bool stencil=false;
    Vec3 local(float x,float y,float depth) const {
        auto p=Room::unproject(face,x,y,depth);
        return {p.x+center.x,p.y+center.y,p.z+center.z};
    }
    void mask(bool clear) const {
        constexpr unsigned tag=8;
        solid(0);
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITEMASK(0));
        C3D_StencilTest(true,GPU_ALWAYS,clear ? 0 : tag,tag,tag);
        C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (unsigned i=0;i<4;++i)
            vertex(local(i&1 ? 1.9375f : -1.9375f,i&2 ? -1.9375f : 1.9375f,1.5625f));
        C3D_ImmDrawEnd();
        C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
        C3D_StencilTest(!clear,GPU_EQUAL,tag,tag,0);
    }
    // Project the stencil bounds onto the layer. Tiling is done in
    // texel coordinates to avoid the PICA repeating adjacent atlas tiles.
    void plane(unsigned image,float w,float h,float x,float y,float z,float opacity=1,
               u32 tint=0xffffff,float repeat=1,float du=0,float dv=0,int wall=0) const {
        const auto& layer=bank.layers[image];
        auto a=local(x,y,z);
        unsigned dir=(face+wall+4)&3;
        Vec3 right=Room::unproject(dir,1,0,0);
        float dot=right.x*view->nz-right.z*view->nx;
        if (dot<.0001f) return;
        float px=aperture-view->right(a);
        float edge=stencil ? half+.17f : half;
        float x0=fmaxf(-w*.5f,(px-edge)/dot);
        float x1=fminf(w*.5f,(px+edge)/dot);
        float hh=stencil ? 2 : 1.9375f;
        float top=fminf(h*.5f,hh-y),bottom=fmaxf(-h*.5f,-hh-y);
        if (x1<=x0 || top<=bottom) return;
        float u0=layer.w*(repeat*.5f+fmodf(du,1.f));
        float v0=layer.h*(repeat*.5f+fmodf(dv,1.f));
        float sx=layer.w*repeat/w,sy=layer.h*repeat/h;
        bool drawing=false;
        bank.draw(image,u0+x0*sx,v0-top*sy,u0+x1*sx,v0-bottom*sy,
                  repeat!=1 || du!=0 || dv!=0,[&](float l,float t,float r,float b,float u,float v) {
            if (!drawing) {
                texturedOpacity(opacity,tint); // Zero alpha fails before any colour write.
                C3D_ImmDrawBegin(GPU_TRIANGLES);
                drawing=true;
            }
            for (auto k:quad) {
                float s=k&1 ? r : l,q=k&2 ? b : t;
                float dx=(s-u0)/sx;
                Vec3 p{a.x+right.x*dx,a.y+(v0-q)/sy,a.z+right.z*dx};
                vertex(p,(u+s-l)/512,(v+q-t)/512);
            }
        },true);
        if (drawing) C3D_ImmDrawEnd();
    }
    static u32 blend(float a,float b,float c,float x,float y,float z,float t) {
        auto channel=[&](float u,float v) { return unsigned(255*(u+(v-u)*t)+.5f); };
        return channel(a,x)|(channel(b,y)<<8)|(channel(c,z)<<16);
    }
    void draw(const View& v,const Game& g) {
        view=&v;
        center=g.room().gatePanel();
        if (fabsf(v.right(center))>v.halfWidth+3 || fabsf(center.y-v.center.y)>v.halfHeight+3) return;
        const auto& warp=g.warp;
        stencil=stencilAvailable();
        UnlitPass pass;
        C3D_TexBind(0,&texture);
        for (face=0;face<4;++face) {
            unsigned dest=g.warpDestination(face);
            if (dest==LocationCount) continue;
            const auto normal=Room::unproject(face,0,0,1);
            float facing=v.nx*normal.x+v.nz*normal.z;
            if (facing<.0001f) continue;
            aperture=v.right(local(0,0,1.5625f));
            half=1.9375f*facing;
            if (stencil) mask(false);
            C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
            float x=(v.right(center)-v.right(warp.focus))/-2.5f;
            float y=(warp.focus.y-center.y)/2.5f;
            float dx=-v.right(center),dy=v.center.y-center.y;
            float along=(v.nz-v.nx)*dx;
            float time=warp.panelTime[face];
            auto drift=[&](float speed,float d=0) { return fmodf(time*speed+d,16.f)-8.f; };
            auto box=[&](unsigned image,float size,float height,float repeat) {
                for (int i=-1;i<=1;++i) {
                    float u=image==SewerBricks ? along/8 : 0;
                    float t=image==SewerBricks ? dy/8 : 0;
                    plane(image,size,height,-i*size*.5f,0,i ? 0 : -size*.5f,
                          1,0xffffff,repeat,u,t,i);
                }
            };
            if (dest==IndustrialHub) {
                box(IndustrySky,10,4,1);
                plane(IndustryB,8,8,x+drift(1),y+2,-8,.5f);
                plane(IndustryF,8,8,x+drift(1,8),y-2,-8,.325f);
            } else if (dest==AreaSewerHub) {
                box(SewerBricks,16,16,4);
                plane(Sewage,128,8,x,y-4,8);
            } else if (dest==AreaGraveyardGate) {
                plane(GraveSky,16,16,0,0,0,1,0xffffff,1,along/16,dy/16);
                for (unsigned i=0;i<3;++i)
                    plane(GraveC+i,32,16,x+drift((1<<i)*.5f),y+2.5f,-8);
                C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
                plane(GraveRain,16,16,0,0,0,1,0xffffff,2,along/32,dy/32-time*5);
                normalBlend();
            } else {
                bool zu=dest==AreaZuCityRuins;
                if (zu) plane(ZuSky,16,32,0,0,0,1,0xffffff,1,-dx/16,dy/32);
                else box(NatureSky,10,4,1);
                const float nature[3]={.7f,.5f,.4f},above[3]={.7f,.6f,.5f};
                for (unsigned i=0;i<3;++i) {
                    u32 color=zu ? blend(35/51.f,1,.97647f,11/85.f,.4f,1,above[i]) :
                                   blend(1,1,1,.1215686f,.96f,1,nature[i]);
                    float opacity=i==2 ? 1 : .3f+.2f*i+(zu ? .1f : 0.f);
                    plane((zu ? AboveC : WaterfrontC)+i,32,32,x+drift(.25f*(1<<i)),
                          y+(zu ? -1.5f : .5f),-8,opacity,color);
                }
            }
            if (stencil) mask(true);
        }
        C3D_TexBind(0,&meshes[g.room().info.atlas==1024].texture(g.room()));
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        textured();
    }
} gateRenderer;
