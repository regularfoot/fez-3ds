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

void drawLiquid(const View& v,const Game& g,bool background) {
    const auto& room=g.room();
    if (!room.info.liquid || g.fade>=1) return;
    auto& p=g.player;
    auto c=liquids[room.info.liquid];
    float clock=fmodf(g.elapsed,float(2*M_PI));
    float pixel=1/v.pixels;
    float height=v.snap(room.info.water-.5f+.125f*sinf(clock*.5f))-v.center.y;
    if (height<-v.halfHeight-1.6f) return;
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    v.stereo(false);
    auto ink=[&](unsigned color,unsigned a) {
        solid(color|(unsigned(a*(1-g.fade))<<24));
    };
    float top=fminf(height,v.halfHeight);
    if (top>-v.halfHeight) {
        ink(background ? c.body : c.deep,background ? 255 : room.toxic() ? 222 : 130);
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        rect(v,v.point(0,(top-v.halfHeight)*.5f,0),2*v.halfWidth+1,top+v.halfHeight);
        C3D_ImmDrawEnd();
    }
    if (!background && fabsf(height)<v.halfHeight+2) {
        float origin=v.center.x*v.nz-v.center.z*v.nx;
        int left=int(floorf(origin-v.halfWidth))-1;
        int right=int(ceilf(origin+v.halfWidth))+1;
        float stripe=fmaxf(pixel,v.snap(.125f));
        for (int layer=0;layer<2;++layer) {
            ink(layer ? c.crest : c.below,layer ? 240 : 214);
            C3D_ImmDrawBegin(GPU_TRIANGLES);
            for (int i=left;i<right;++i) {
                float wobble=room.toxic() ? 0 : .0625f*sinf(clock*2+i*1.76f);
                float y=height+v.snap(wobble);
                float x0=v.snap(i-origin),x1=v.snap(i+1-origin);
                float h=layer ? pixel : stripe;
                rect(v,v.point((x0+x1)*.5f,y+(layer ? h : -h)*.5f,0),x1-x0,h);
            }
            C3D_ImmDrawEnd();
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
    v.stereo(true);
    textured();
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
}
