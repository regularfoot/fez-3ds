// LiquidHost uses a full-width body, a darker submerged overlay and two
// foam colours. The same vertical level is used in each orthographic eye.
struct WaterColors { unsigned body, deep, below, crest; };
static constexpr WaterColors liquids[]={
    {0,0,0,0},
    {0xfe753d,0xa24c28,0xfe9f5b,0xffcdaf},
    {0x001aae,0x150054,0x3751e6,0xffffff},
    {0x0000d1,0x000096,0x0000ff,0x0000ff},
    {0x397f52,0x314620,0x40c4ae,0x40c4ae},
    {0xab01c2,0x67094c,0xdf34f7,0xfefefe},
    {0x8bff2f,0x86a700,0xafda00,0xcff9b8}
};

// The two eyes see the same surface. Keep the two rows of geometry
// alive until FrameBegin has retired both eyes. Float positions preserve
// the exact immediate-mode path even at non-integral zoom and in turns.
struct Waves {
    static constexpr int Columns=64;
    struct Point { float x,y,z,w; int16_t u,v; uint32_t color; };
    static_assert(sizeof(Point)==24);
    Point* data=nullptr;
    C3D_AttrInfo attributes{};
    C3D_BufInfo buffers{};
    void init() {
        data=static_cast<Point*>(linearAlloc(sizeof(Point)*12*Columns));
        if (!data) return;
        AttrInfo_Init(&attributes);
        AttrInfo_AddLoader(&attributes,0,GPU_FLOAT,4);
        AttrInfo_AddLoader(&attributes,1,GPU_SHORT,2);
        AttrInfo_AddLoader(&attributes,2,GPU_UNSIGNED_BYTE,4);
        BufInfo_Init(&buffers);
        if (BufInfo_Add(&buffers,data,sizeof(Point),3,0x210)<0) close();
    }
    void close() {
        if (data) linearFree(data);
        data=nullptr;
    }
    void prepare(const View& v,float origin,float height,int left,int right,
                 float stripe,bool toxic,float clock,float spacing) {
        const int row=(right-left)*6;
        int n=0;
        for (int i=left;i<right;++i) {
            float wobble=toxic ? 0 : .0625f*sinf(clock*2+i*1.76f);
            float y=height+v.snap(wobble);
            float x0=v.snap(i*spacing-origin),x1=v.snap((i+1)*spacing-origin);
            for (int layer=0;layer<2;++layer) {
                float h=stripe;
                auto p=v.point((x0+x1)*.5f,y+(layer ? h : -h)*.5f,0);
                int dst=layer*row+n;
                forRect(v,p,x1-x0,h,[&](Vec3 q) {
                    data[dst++]={q.x*64,q.y*64,q.z*64,64,0,0,0xffffffff};
                });
            }
            n+=6;
        }
        GSPGPU_FlushDataCache(data,sizeof(Point)*row*2);
    }
} waves;

void drawLiquid(const View& v,const Game& g,const Daylight& day,unsigned side) {
    const auto& room=g.room();
    if (!room.info.liquid || g.fade>=1) return;
    auto& p=g.player;
    auto c=liquids[room.info.liquid];
    const auto& water=g.air.water;
    float clock=water.clock;
    float pixel=1/v.pixels;
    float height=v.snap(room.water-.5f+water.delta)-v.center.y;
    float base=room.info.liquid==Sewer ? 1.f : room.info.diffuse;
    Vec3 d=mix({base,base,base},day.fog,.4f*day.night);
    auto lit=[&](unsigned color) {
        return rgb({(color&255)*d.x/255,((color>>8)&255)*d.y/255,((color>>16)&255)*d.z/255})&0xffffff;
    };
    c={lit(c.body),lit(c.deep),lit(c.below),lit(c.crest)};
    if (v.perspective) {
        // With a free pitch a screen-space band would follow the eye.
        // Place the surface at the tidal height and depth-test the water.
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
        solid(c.body|((room.toxic() ? 222u : 180u)<<24));
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (int i=0;i<4;++i)
            vertex({v.center.x+((i&1) ? 256 : -256),height+v.center.y,
                    v.center.z+((i&2) ? 256 : -256)});
        C3D_ImmDrawEnd();
        return;
    }
    if (height<-v.halfHeight-1.6f) return;
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    v.stereo(false);
    auto ink=[&](unsigned color,unsigned a) {
        solid(color|(unsigned(a*(1-g.fade))<<24));
    };
    float top=fminf(height,v.halfHeight);
    if (top>-v.halfHeight) {
        // Solid water covers the background. The original overlays a
        // second opaque colour only where the level wrote its stencil.
        bool stencil=stencilAvailable();
        for (unsigned pass=0;pass<2;++pass) {
            if (pass) {
                if (stencil) C3D_StencilTest(true,GPU_EQUAL,WorldSurface,WorldSurface,0);
                else C3D_DepthTest(true,GPU_LESS,GPU_WRITE_COLOR);
            }
            ink(pass ? c.deep : c.body,255);
            C3D_ImmDrawBegin(GPU_TRIANGLES);
            rect(v,v.point(0,(top-v.halfHeight)*.5f,pass && !stencil ? -82 : 0),
                 2*v.halfWidth+1,top+v.halfHeight);
            C3D_ImmDrawEnd();
        }
        if (stencil) C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
        else C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    }
    if (fabsf(height)<v.halfHeight+2) {
        float origin=v.center.x*v.nz-v.center.z*v.nx;
        float spacing=room.toxic() ? 1 : water.spacing;
        int left=int(floorf((origin-v.halfWidth)/spacing))-1;
        int right=int(ceilf((origin+v.halfWidth)/spacing))+1;
        float stripe=fmaxf(pixel,v.snap(room.toxic() ? .0625f : .125f));
        const int count=right-left;
        bool batch=waves.data && count>0 && count<=Waves::Columns && !bench::reference();
        C3D_AttrInfo oldAttributes;
        C3D_BufInfo oldBuffers;
        if (batch) {
            if (!side) waves.prepare(v,origin,height,left,right,stripe,room.toxic(),clock,spacing);
            oldAttributes=*C3D_GetAttrInfo();
            oldBuffers=*C3D_GetBufInfo();
            C3D_SetAttrInfo(&waves.attributes);
            C3D_SetBufInfo(&waves.buffers);
        }
        for (int layer=0;layer<(room.toxic() ? 1 : 2);++layer) {
            ink(layer ? c.crest : c.below,255);
            if (batch) {
                C3D_DrawArrays(GPU_TRIANGLES,layer*count*6,count*6);
                continue;
            }
            C3D_ImmDrawBegin(GPU_TRIANGLES);
            for (int i=left;i<right;++i) {
                float wobble=room.toxic() ? 0 : .0625f*sinf(clock*2+i*1.76f);
                float y=height+v.snap(wobble);
                float x0=v.snap(i*spacing-origin),x1=v.snap((i+1)*spacing-origin);
                float h=stripe;
                rect(v,v.point((x0+x1)*.5f,y+(layer ? h : -h)*.5f,0),x1-x0,h);
            }
            C3D_ImmDrawEnd();
        }
        if (batch) {
            C3D_SetAttrInfo(&oldAttributes);
            C3D_SetBufInfo(&oldBuffers);
        }
        // Keep the splash at the point of entry as the swimmer moves away.
        float u=p.splashAge;
        if (u<.52f && !room.toxic()) {
            v.stereo(true);
            ink(c.crest,255);
            C3D_ImmDrawBegin(GPU_TRIANGLES);
            float strength=bounded(p.splashSpeed*.125f);
            for (int i=0;i<12;++i) {
                float a=noise01(i+19);
                float h=u*((a*.7f+.3f)*(2+3.4f*strength)-10*u);
                if (h<=0) continue;
                float dx=(i&1 ? -1 : 1)*(.12f+u*(1+noise01(i+3)*2));
                Vec3 pos=p.splashPos;
                pos.x+=dx*v.nz;
                pos.z-=dx*v.nx;
                pos.y=v.center.y+height+h;
                rect(v,pos,pixel,pixel*(i%3==0 ? 2 : 1));
            }
            C3D_ImmDrawEnd();
        }
    }
    if (g.air.water.count && !room.toxic() && height>-v.halfHeight &&
        height<v.halfHeight+4) {
        solid(0xffffffff);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (unsigned i=0;i<g.air.water.count;++i) {
            const auto& s=g.air.water.shafts[i];
            float u=v.right({s.x,0,s.z});
            float a=sinf(s.age*float(M_PI/5));
            float light=51*(1-g.fade)*a*(2-a);
            for (unsigned k:quad) {
                float y=(k&2) ? s.length : 0;
                float brightness=(k&2) ? 0 : light;
                Vec3 pos=v.point(u-y-((k&1) ? s.width : 0),height-y,0);
                C3D_ImmSendAttrib(pos.x*64,pos.y*64,pos.z*64,64);
                C3D_ImmSendAttrib(0,0,0,1);
                C3D_ImmSendAttrib(brightness,brightness,brightness,255);
            }
        }
        C3D_ImmDrawEnd();
        normalBlend();
    }
    v.stereo(true);
    textured();
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
}
