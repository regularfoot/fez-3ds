#include "storage.hpp"
#include <3ds.h>
#include <citro3d.h>
#include "render.hpp"
#include "collectible.hpp"
#include "dot.hpp"
#include "starfield.hpp"
#include "panel.hpp"
#include "packed.hpp"
#include "watch.hpp"

namespace fez {
namespace {
struct Mesh {
    Vertex* vertices=nullptr;
    u16* indices=nullptr;
    C3D_BufInfo buffers[PageCount]{};
    C3D_Tex atlas[2]{};
    unsigned resident=LocationCount;
    C3D_Tex& texture(const Room& room) { return atlas[room.info.atlas==1024]; }
    bool reserve(const Game& game,bool outside);
    bool load(const Room& room);
    void release();
};

// Keep the street resident across short trips indoors. There is no linear
// allocation in the frame loop, including when a much larger level is entered.
Mesh meshes[2];

C3D_RenderTarget* screen[2];
// FrameEnd skips the linear-heap flush with GX_CMDLIST_FLUSH. Every
// split must therefore flush its own range, including the first eye.
constexpr u8 CommandFlags=GX_CMDLIST_FLUSH;
constexpr u32 CommandBytes=C3D_DEFAULT_CMDBUF_SIZE*4;
struct CommandStats {
    u32 frames=0,stereo=0,monoFallbacks=0,firstEye=0,total=0;
    u32 flight=0,zoom=0,house=0,village=0;
    u32* phase=nullptr;
} commands;
C3D_Tex speechTex;
C3D_Tex playerTex;
C3D_Tex starsTex,glitchTex;
C3D_Tex menuStars;
C3D_Tex extraSky;
bool menuReady=false;
Bubble bubble;
const Page* cachedPage;
unsigned cachedLetters=0;
Label cachedScroll=Label::None;
Screen cachedScreen=Screen::Play;
unsigned cachedVersion=0;
int creditScroll=-1;
shaderProgram_s program;
DVLB_s* shader;
int matrixLoc, eyeLoc;
// This program is assembled from room.v.pica, then linked into the executable.
extern "C" {
    extern u32 _binary_room_shbin_start[];
    extern u8 _binary_room_shbin_end[];
}

bool fileRead(const char* path, void* dest, size_t count) {
    FILE* f=fopen(path,"rb");
    if (!f) return false;
    bool ok=fread(dest,1,count,f)==count && fgetc(f)==EOF;
    fclose(f);
    return ok;
}

static packed::SceneReader sceneReader;
static FILE* openScene(unsigned location,bool geometry=false) {
    char path[80];
    snprintf(path,sizeof(path),FEZ_DATA_DIRECTORY "/%s.bin",sceneFiles[location]);
    return geometry ? sceneReader.open(path) : fopen(path,"rb");
}

bool Mesh::reserve(const Game& game,bool outside) {
    unsigned v=0,n=0;
    for (const auto& r:game.levels) {
        if (outside!=r.outside()) continue;
        const auto& h=r.info;
        if (h.vertices>v) v=h.vertices;
        if (h.indices+6*h.walls>n) n=h.indices+6*h.walls;
        C3D_Tex& tex=texture(r);
        if (!tex.data) {
            if (!C3D_TexInit(&tex,h.atlas,h.atlas,GPU_RGBA8)) return false;
            C3D_TexSetFilter(&tex,GPU_NEAREST,GPU_NEAREST);
            C3D_TexSetWrap(&tex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        }
    }
    vertices=(Vertex*)linearAlloc(v*sizeof(Vertex));
    indices=(u16*)linearAlloc(n*sizeof(u16));
    if (!vertices || !indices) return false;
    for (unsigned i=0;i*PageSize<v;++i) {
        BufInfo_Init(&buffers[i]);
        if (BufInfo_Add(&buffers[i],vertices+i*PageSize,sizeof(Vertex),3,0x210)<0) return false;
    }
    return true;
}

bool Mesh::load(const Room& room) {
    const auto& h=room.info;
    if (resident==h.location) return true;
    resident=LocationCount;
    FILE* f=openScene(h.location,true);
    if (!f) return false;
    unsigned count=h.indices+6*h.walls;
    bool ok=packed::mesh(f,room,vertices,indices);
    fclose(f);
    if (!ok) return false;
    unsigned batch=0;
    for (unsigned i=0;i<count;++i) {
        if (i<h.indices && i>=room.batches[batch].start+room.batches[batch].count) ++batch;
        unsigned page=i<h.indices ? room.batches[batch].page : 0;
        if (indices[i]>=PageSize || page*PageSize+indices[i]>=h.vertices) return false;
    }
    GSPGPU_FlushDataCache(vertices,h.vertices*sizeof(Vertex));
    GSPGPU_FlushDataCache(indices,count*sizeof(u16));
    char path[80];
    snprintf(path,sizeof(path),FEZ_DATA_DIRECTORY "/%s%satlas.bin",h.location ? sceneFiles[h.location] : "",
             h.location ? "-" : "");
    auto& tex=texture(room);
    f=sceneReader.open(path);
    if (!f) return false;
    ok=packed::read(f,tex.data,tex.size);
    if (ok && (h.flags&32)) {
        ok=extraSky.data && packed::read(f,extraSky.data,extraSky.size);
        if (ok) C3D_TexFlush(&extraSky);
    }
    ok=ok && fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if (!ok) return false;
    C3D_TexFlush(&tex);
    resident=h.location;
    return true;
}

void Mesh::release() {
    for (auto& tex:atlas) if (tex.data) C3D_TexDelete(&tex);
    linearFree(indices);
    linearFree(vertices);
}

struct View {
    Vec3 center;
    float halfWidth,halfHeight,pixels,nx,nz;
    float eye,zero,depthUnit,horizontal,limit;
    unsigned mask;
    C3D_Mtx matrix;
    float right(Vec3 p) const { return (p.x-center.x)*nz-(p.z-center.z)*nx; }
    // Always resolve half-pixel ties in the same direction, including the
    // negative coordinates on the left side of the camera.
    float snap(float a) const { return floorf(a*pixels+.5f)/pixels; }
    Vec3 point(float x,float y,float depth) const {
        return {center.x+x*nz+depth*nx,center.y+y,center.z-x*nx+depth*nz};
    }
    bool visible(const Batch& b) const {
        if (!(b.mask&mask) || b.high.y<center.y-halfHeight || b.low.y>center.y+halfHeight)
            return false;
        Vec3 m=mix(b.low,b.high,.5f);
        float extent=(b.high.x-m.x)*fabsf(nz)+(b.high.z-m.z)*fabsf(nx);
        return fabsf(right(m))<=halfWidth+extent+.5f;
    }
    void apply() const { C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&matrix); }
    void parallax(float amount) const {
        C3D_FVUnifSet(GPU_VERTEX_SHADER,eyeLoc,zero,amount*eye/depthUnit,amount*limit,horizontal);
    }
    void stereo(bool on) const { parallax(on ? 1.f : 0.f); }
    // Place an odd-width sprite by its outside edge on every cardinal view.
    void align(Vec3& pos,float anchor) const {
        float x=right(pos)-anchor, adjust=snap(x)-x;
        pos.x+=nz*adjust;
        pos.z-=nx*adjust;
        pos.y=snap(pos.y);
    }
};

View viewFor(const Game& game, float inspect, float strength) {
    View v{};
    bool outside=game.room().outside();
    v.pixels=game.zoom()*(16.f/3);
    Vec3 g=game.hero(), focus=game.camera;
    float turn=game.angle()+inspect, angle=turn*float(M_PI/2);
    v.nx=sinf(angle);
    v.nz=cosf(angle);
    if (fabsf(v.nx)<.00001f) v.nx=0;
    if (fabsf(v.nz)<.00001f) v.nz=0;
    v.halfWidth=200/v.pixels;
    v.halfHeight=120/v.pixels;
    if (!outside && game.room().pan() && !game.cinematic()) {
        // A two-room panorama is wider than the LCD. At intermediate
        // angles keep the player and one block of headroom inside the view.
        float u=(g.x-focus.x)*v.nz-(g.z-focus.z)*v.nx;
        float edge=v.halfWidth-1;
        float shift=u-fminf(edge,fmaxf(-edge,u));
        focus.x+=v.nz*shift;
        focus.z-=v.nx*shift;
    }
    // Keep the tracking camera continuous throughout Dot's flyby. Snapping
    // the camera but not the mesh adds a whole pixel to slow subpixel pans.
    bool tracking=game.summoned() || (game.location==World && game.tour.visible);
    v.center=tracking ? focus : Vec3{v.snap(focus.x),v.snap(focus.y),v.snap(focus.z)};
    float distance=outside ? 80.f : 20.f;
    C3D_Mtx projection,view;
    Mtx_OrthoTilt(&projection,-v.halfWidth,v.halfWidth,-v.halfHeight,v.halfHeight,
                  .1f,outside ? 165.f : 48.f,false);
    auto c=v.center;
    Mtx_LookAt(&view,FVec3_New(c.x+distance*v.nx,c.y,c.z+distance*v.nz),
               FVec3_New(c.x,c.y,c.z),FVec3_New(0,1,0),false);
    Mtx_Multiply(&v.matrix,&projection,&view);
    if (game.flow.screen==Screen::Zoom) {
        float scale=game.flow.houseScale();
        for (unsigned i=0;i<2;++i) v.matrix.r[i]=FVec4_Scale(v.matrix.r[i],scale);
        strength*=scale;
    }
    // ForcedTreasure is rendered in front of the entire room. Preserve
    // convergence on the real floor while the award moves to that plane.
    Vec3 convergence=game.assembling ? game.player.pos : g;
    v.zero=Mtx_MultiplyFVecH(&v.matrix,FVec3_New(convergence.x,convergence.y,convergence.z)).z;
    v.horizontal=projection.r[1].x/v.pixels;
    v.depthUnit=projection.r[2].z;
    // Two pixels per eye at full travel. Keep the low end responsive but
    // flatten the curve near the stop. Ease off briefly between stable views.
    float swing=sinf(2*angle);
    float amount=strength*(1.25f-.25f*fabsf(strength))*(1-.18f*swing*swing);
    v.eye=amount*(outside ? .23f : .48f);
    v.limit=2.f*fabsf(amount);
    // Each eye can see a sliver of an adjacent wall even with no rotation.
    int cardinal=int(roundf(turn));
    v.mask=fabsf(turn-cardinal)<.00001f ? (1u<<(cardinal&3)) : (16u<<(int(floorf(turn))&3));
    if (strength!=0) {
        float where=turn-atanf(v.eye/v.pixels)*(2.f/float(M_PI));
        v.mask|=16u<<(int(floorf(where))&3);
    }
    return v;
}

// Terrain multiplies the sampled texture by the vertex's light level
// in stage 1. Emissive effects already use that colour in stage 0.
// Applying it twice squares the falloff and nearly erases faint rays.
struct UnlitPass {
    C3D_TexEnv saved;
    UnlitPass() : saved(*C3D_GetTexEnv(1)) { C3D_TexEnvInit(C3D_GetTexEnv(1)); }
    ~UnlitPass() { *C3D_GetTexEnv(1)=saved; }
};

void textured(u32 tint=0xffffffff) {
    auto* env=C3D_GetTexEnv(0);
    C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_CONSTANT);
    C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0);
    C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);
    C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
    C3D_TexEnvColor(env,tint);
    C3D_AlphaTest(true,GPU_GREATER,127);
}

void solid(u32 color) {
    auto* env=C3D_GetTexEnv(0);
    C3D_TexEnvSrc(env,C3D_Both,GPU_CONSTANT);
    C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
    C3D_TexEnvColor(env,color);
    C3D_AlphaTest(false,GPU_ALWAYS,0);
}

void vertex(Vec3 p,float u=0,float v=0) {
    C3D_ImmSendAttrib(p.x*64,p.y*64,p.z*64,64);
    C3D_ImmSendAttrib(u*16384,v*16384,0,1);
    C3D_ImmSendAttrib(255,255,255,255);
}

void billboard(const View& view, unsigned size, const Frame& a, Vec3 base,
               float anchor, bool left=false, float width=0, float height=0) {
    float inverse=1.f/size;
    if (!width) width=a.w/16.f;
    if (!height) height=a.h/16.f;
    C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
    for (unsigned i=0; i<4; ++i) {
        float s=(i&1) ? 1.f : 0.f, t=(i&2) ? 1.f : 0.f;
        float offset=(left ? -1.f : 1.f)*(s*width-anchor);
        vertex({base.x+offset*view.nz,base.y+(1-t)*height,base.z-offset*view.nx},
               (a.x+s*a.w)*inverse,(a.y+t*a.h)*inverse);
    }
    C3D_ImmDrawEnd();
}

void updateGomez(const Game& game) {
    const auto& p=game.player;
    bool bare=game.room().bare(p.clip) && !(game.location==Elders && game.fez);
    const auto& cel=gomez.cel(bare,p.clip,p.frameIndex);
    static const GomezLibrary::Cel* old=nullptr;
    static bool oldBare=false;
    if (&cel==old && bare==oldBare) return;
    old=&cel;
    oldBare=bare;
    auto& a=cel.frame;
    auto* out=(uint32_t*)playerTex.data;
    const auto* src=gomez.pixels.data+cel.offset;
    for (unsigned y=0;y<a.h;++y) for (unsigned x=0;x<a.w;++x) {
        uint32_t color=gomez.palette[*src++];
        if (bare && (color>>24)>((color>>16)&255)+40) color=0;
        unsigned addr=Canvas::offset(x,y)%4096+(y/8)*512;
        out[addr]=color;
    }
    C3D_TexFlush(&playerTex);
}

void texturedOpacity(float amount,u32 rgb);
constexpr int WorldSurface=2, NoSilhouette=4;
bool stencilAvailable() { return screen[0]->frameBuf.depthFmt==GPU_RB_DEPTH24_STENCIL8; }

// Sprites and free-standing pickups can cover both a wall and open sky.
// Mark only the opaque fragments that passed their normal depth test.
// Preserve the independent door and silhouette bits.
void shadowReceiver(bool enabled) {
    if (!stencilAvailable()) return;
    C3D_StencilTest(enabled,GPU_ALWAYS,WorldSurface,WorldSurface,WorldSurface);
    C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,enabled ? GPU_STENCIL_REPLACE : GPU_STENCIL_KEEP);
}

void drawGomez(const View& v, const Game& game,u32 color) {
    const auto& player=game.player;
    const auto& room=game.room();
    const auto& a=room.frame(player.clip,player.frameIndex);
    float center=player.clip==Wakeup ? 6.5f : a.w*.5f;
    Vec3 pos=game.hero();
    v.align(pos,center/16.f);
    // Both eyes see Gomez at exactly the same LCD coordinates.
    v.stereo(false);
    C3D_TexBind(0,&playerTex);
    bool normal=game.act==Act::Free && game.phase==Playing && !game.enteringTunnel && !game.warp.travelling &&
                !game.presenting() && game.effect!=Reward::Chest && player.clip!=EnterDoor &&
                player.clip!=ExitDoor && player.clip!=Victory;
    if (normal) {
        // The source face sits on the front of a unit box. The centre
        // of a doorway is up to 7/16 of a block behind its painted door.
        // Move only in depth, including on intermediate camera angles.
        pos.x+=v.nx*.5f;
        pos.z+=v.nz*.5f;
        // PICA depth is reversed. Only draw the hidden texels through a
        // nearer surface. A leaf or a single edge can cut through a frame,
        // and each eye has a different occlusion mask.
        if (stencilAvailable()) C3D_StencilTest(true,GPU_EQUAL,0,NoSilhouette,0);
        C3D_DepthTest(true,GPU_LESS,GPU_WRITE_COLOR);
        texturedOpacity(.5f*(1-game.fade),0);
        billboard(v,64,a,pos,center/16.f,player.left);
        if (stencilAvailable()) C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
        C3D_DepthTest(true,GPU_GEQUAL,room.lesserGate() ? GPU_WRITE_ALL : GPU_WRITE_COLOR);
    } else if (game.presenting() || game.warp.travelling) C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    else if (game.effect==Reward::Chest) C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    else C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    textured(color);
    if (room.outside()) shadowReceiver(true);
    billboard(v,64,a,pos,center/16.f,player.left);
    if (room.outside()) shadowReceiver(false);
    C3D_TexBind(0,&meshes[room.outside()].texture(room));
    v.stereo(true);
}

struct Daylight {
    float dawn=0,dusk=0,night=0;
    Vec3 fog{};
    bool apply=false;
};

static u32 rgb(Vec3 c) {
    auto channel=[](float x){ return unsigned(bounded(x)*255+.5f); };
    return channel(c.x) | (channel(c.y)<<8) | (channel(c.z)<<16) | 0xff000000u;
}

void normalBlend() {
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ONE,GPU_ZERO);
}

void screenQuad(const View& v) {
    C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
    for (unsigned i=0;i<4;++i)
        vertex(v.point((i&1 ? 1 : -1)*v.halfWidth,(i&2 ? -1 : 1)*v.halfHeight,0));
    C3D_ImmDrawEnd();
}

#include "horizon.inc"

// SkyHost samples the horizontal axis with the fraction of a day. The
// middle row is also the fog colour used by the lighting post process.
Daylight drawSky(const View& v,const Game& game,u32 fade) {
    const auto& r=game.room();
    const auto size=r.info.atlas;
    auto& atlas=meshes[1].texture(r);
    const auto* pixels=static_cast<const uint32_t*>(atlas.data);
    Daylight day;
    Vec3 clouds{1,1,1};
    const auto& sun=game.sun;
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    C3D_AlphaTest(true,GPU_GREATER,0);
    for (unsigned i=0;i<r.info.sprites;++i) {
        const auto& s=r.sprites[i];
        if (s.type!=Cloud && s.type!=Sky && s.type!=Stars && s.type!=SkyLayer) continue;
        const auto& frame=r.frame(s.idle,0);
        if (s.type==Sky) {
            day.apply=s.id!=0;
            if (day.apply) {
                day.dawn=sun.dawn();
                day.dusk=sun.dusk();
                day.night=sun.night();
            }
            float phase=float(sun.hour/24*frame.w);
            unsigned hour=unsigned(phase);
            auto color=[&](const Frame& a,unsigned x,unsigned y) {
                x=a.x+(x<a.w ? x : a.w-1);
                y+=a.y;
                unsigned i=(y/8*size/8+x/8)*64 + Canvas::offset(x&7,y&7);
                uint32_t c=pixels[i];
                return Vec3{float(c>>24)/255.f,float((c>>16)&255)/255.f,float((c>>8)&255)/255.f};
            };
            if (s.walk!=s.idle) {
                const auto& tint=r.frame(s.walk,0);
                float step=float(sun.hour/24*tint.w);
                unsigned x=unsigned(step);
                clouds=mix(color(tint,x,0),color(tint,x+1,0),step-x);
            }
            // Draw the eight bands in a single strip, interpolating both
            // vertical and time samples. No texture upload per frame.
            solid(fade);
            auto saved=*C3D_GetTexEnv(1);
            auto* lighting=C3D_GetTexEnv(1);
            C3D_TexEnvSrc(lighting,C3D_RGB,GPU_PREVIOUS,GPU_PRIMARY_COLOR);
            C3D_TexEnvFunc(lighting,C3D_RGB,GPU_MODULATE);
            C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
            for (int j=-1;j<=int(frame.h);++j) {
                int row=j<0 ? 0 : j>=frame.h ? frame.h-1 : j;
                Vec3 ln=mix(color(frame,hour,row),color(frame,hour+1,row),phase-hour);
                if (row==frame.h/2) day.fog=ln;
                float y=v.halfHeight*(1-2*bounded((j+.5f)/frame.h));
                for (int side=-1;side<=1;side+=2) {
                    Vec3 p=v.point(side*(v.halfWidth+1),y,-42);
                    C3D_ImmSendAttrib(p.x*64,p.y*64,p.z*64,64);
                    C3D_ImmSendAttrib(0,0,0,1);
                    C3D_ImmSendAttrib(255*ln.x,255*ln.y,255*ln.z,255);
                }
            }
            C3D_ImmDrawEnd();
            *C3D_GetTexEnv(1)=saved;
            textured(fade);
        } else if (s.type==Stars) {
            float strength=day.night*(1-game.fade);
            if (strength<.002f) continue;
            C3D_TexBind(0,&starsTex);
            textured(rgb({strength,strength,strength}));
            C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE_MINUS_DST_COLOR,GPU_ONE,GPU_ONE,GPU_ZERO);
            float dx=roundf(game.angle()*128+v.center.x*2.f),dy=roundf(v.center.y*2.f);
            C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
            for (unsigned j=0;j<4;++j) {
                float x=(j&1) ? 203 : -203,y=(j&2) ? 120 : -120;
                vertex(v.point(x/v.pixels,-y/v.pixels,-36),(x+256+dx)/512,(y+128-dy)/256);
            }
            C3D_ImmDrawEnd();
            normalBlend();
            C3D_TexBind(0,&atlas);
            textured(fade);
        } else if (s.type==SkyLayer) {
            bool separate=r.info.flags&32;
            if (separate) C3D_TexBind(0,&extraSky);
            skyLayer(game,v,s,frame,separate ? 512 : size,day.fog,clouds);
            if (separate) C3D_TexBind(0,&atlas);
        } else {
            float dx=fmodf(s.pos.x+72+game.elapsed*s.speed-v.center.x*.32f,48.f)-24;
            float dy=fmodf(i*5.25f+48-v.center.y*.2f,16.f)-8.f;
            float half=frame.w/32.f;
            if (fabsf(dx)>v.halfWidth+half+1) continue;
            Vec3 white{1-game.fade,1-game.fade,1-game.fade};
            textured(rgb(mix(white,day.fog,day.night*(1-game.fade))));
            C3D_AlphaTest(true,GPU_GREATER,0);
            billboard(v,size,frame,v.point(v.snap(dx),v.snap(dy),-22),half);
        }
    }
    textured(fade);
    return day;
}

// Scalar equivalents of LightingPostEffect's screen and multiply passes.
// Apply only to the 3D scene, before the speech / interface texture.
void colorGrade(const View& v,const Daylight& d,float brightness) {
    if (!d.apply || (!d.night && !d.dusk && !d.dawn)) return;
    Vec3 f=d.fog;
    float peak=fmaxf(.001f,fmaxf(f.x,fmaxf(f.y,f.z)));
    auto multiply=[&](float x) {
        return (1+.125f*d.night*(x/peak-1))*bounded(1+.2f*d.dusk*(2*x-1));
    };
    auto screen=[&](float x) {
        return .2f*brightness*(d.dawn*x+d.dusk*bounded(2*x-1));
    };
    v.stereo(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    if (d.dusk || d.night) {
        solid(rgb({multiply(f.x),multiply(f.y),multiply(f.z)}));
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_DST_COLOR,GPU_ZERO,GPU_ONE,GPU_ZERO);
        screenQuad(v);
    }
    if (d.dusk || d.dawn) {
        solid(rgb({screen(f.x),screen(f.y),screen(f.z)}));
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE_MINUS_DST_COLOR,GPU_ONE,GPU_ONE,GPU_ZERO);
        screenQuad(v);
    }
    normalBlend();
    v.stereo(true);
}

void drawResidents(const View& v, const Game& game) {
    const auto& room=game.room();
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    for (unsigned i=0; i<room.info.sprites; ++i) {
        const auto& sprite=room.sprites[i];
        if (sprite.type!=Decoration && sprite.type!=Npc) continue;
        auto pose=game.pose(i);
        Vec3 p=pose.pos;
        float time=(int(i)==game.speaker || game.act==Act::Delivery ? game.clock : game.elapsed)+.31f*i;
        if (sprite.type==Npc && sprite.id==game.story.elder && game.mailAge>=0 &&
            game.mailAge<game.insertAt+14.5f)
            time=game.mailAge-(game.mailAge>=game.insertAt ? game.insertAt : game.mailAge>=3 ? 3 : 0);
        const auto& a=room.frame(pose.clip,room.atTime(pose.clip,time));
        float w=a.w/16.f,h=a.h/16.f;
        if (sprite.type==Decoration) {
            w*=fabsf(sprite.dx);
            h*=fabsf(sprite.dz);
            p.y+=room.offsets[sprite.id>>16]-h*.5f;
        }
        if (p.y>v.center.y+v.halfHeight || p.y+h<v.center.y-v.halfHeight ||
            fabsf(v.right(p))>v.halfWidth+w*.5f+.5f) continue;
        v.align(p,w*.5f);
        billboard(v,room.info.atlas,a,p,w*.5f,pose.left,w,h);
    }
    if (game.location==Village && !game.mailRead) {
        Vec3 p=game.capsule();
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
        auto& f=room.frame(LetterTube,0);
        v.align(p,f.w/32.f);
        p.y-=f.h/32.f;
        billboard(v,room.info.atlas,f,p,f.w/32.f);
    }
}

void orient(C3D_Mtx& matrix,CubePose q) {
    C3D_Mtx rotation,base=matrix;
    Mtx_FromQuat(&rotation,Quat_New(q.x,q.y,q.z,q.w));
    Mtx_Multiply(&matrix,&base,&rotation);
}

void drawBatches(const View& v, const Game& game, Mesh& mesh,bool ritual=false) {
    const auto& room=game.room();
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    int page=-1;
    int stencil=-1;
    if (stencilAvailable()) C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
    for (unsigned i=0; i<room.info.batches; ++i) {
        const auto& b=room.batches[i];
        if (ritual!=(b.object==HatMesh || b.object==Hexahedron)) continue;
        bool door=b.object>0 && b.object<=room.info.portals;
        bool gate=door && room.doors[b.object-1].gate();
        if (door && !gate && game.unlocked(b.object-1)) continue;
        bool swinging=door && b.object==game.portal+1 && game.effect==Reward::OpeningDoor;
        if (swinging && game.effectTime>=2.25f) continue;
        if (b.object==Hexahedron) {
            if (game.hexOpacity()<=0) continue;
        } else if (b.object==HatMesh) {
            if (game.act!=Act::HatFall) continue;
        } else if (b.object==LesserGate) {
            const auto& p=room.gateOrigin;
            if (fabsf(v.right(p))>v.halfWidth+4 || fabsf(p.y-v.center.y)>v.halfHeight+4) continue;
        } else if (b.object==Windmill) {
            // The rotating blades leave the axis-aligned bounds of the
            // initial pose. Draw their full six-sided mesh at every angle.
        } else if (swinging) {
            // All faces of the hinged panel can become visible as it opens.
        } else if (gate || (b.object>=Moving && b.object<GoldMesh)) {
            if (!(b.mask&v.mask)) continue;
        } else if (!v.visible(b)) continue;
        int flags=WorldSurface|((b.mask&0x200) ? NoSilhouette : 0);
        if (flags!=stencil && stencilAvailable()) {
            stencil=flags;
            C3D_StencilTest(true,GPU_ALWAYS,flags,WorldSurface|NoSilhouette,WorldSurface|NoSilhouette);
        }
        if (page!=int(b.page)) {
            page=int(b.page);
            C3D_SetBufInfo(&mesh.buffers[page]);
        }
        // Bias in clip Z only. The shadows stay registered with the wall
        // even at grazing angles. Less than a trixel, including on D16.
        bool decal=(b.mask&0x100)!=0;
        bool statue=decal && game.location==Elders && game.skyFade()>0;
        if (decal) {
            if (statue) {
                float fade=1-game.skyFade();
                if (!fade) continue;
                texturedOpacity(fade*fade*fade,0xffffff);
            }
            C3D_Mtx paint=v.matrix;
            if (b.object>=Moving && b.object<GoldMesh)
                Mtx_Translate(&paint,0,v.snap(room.offsets[b.object-Moving+1]),0,true);
            paint.r[2].w+=1.f/8192;
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&paint);
        } else if (swinging) {
            C3D_Mtx hinge=v.matrix;
            const auto& d=room.doors[game.portal];
            Vec3 axis=Room::unproject(d.side,d.center(),0,d.depth+.5f);
            float t=game.doorSwing(), angle=t*float(M_PI/2);
            Vec3 shift=room.point(.20710678f*sinf(2*angle)-.1875f*t,0,-1.125f*t);
            Mtx_Translate(&hinge,axis.x+shift.x,0,axis.z+shift.z,true);
            Mtx_RotateY(&hinge,angle,true);
            Mtx_Translate(&hinge,-axis.x,0,-axis.z,true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&hinge);
        } else if (gate) {
            C3D_Mtx stone=v.matrix;
            Vec3 offset=game.gateOffset(b.object-1);
            Mtx_Translate(&stone,offset.x,offset.y,offset.z,true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&stone);
        } else if (b.object>=Recess) {
            if (game.effect==Reward::OpeningDoor && game.portal==b.object-Recess) {
                Vec3 shift=room.point(0,0,-1.125f*game.doorSwing());
                C3D_Mtx behind=v.matrix;
                Mtx_Translate(&behind,shift.x,0,shift.z,true);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&behind);
            }
        } else if (b.object>=Lid) {
            unsigned j=b.object-Lid;
            float t=game.taken(j) ? 1 :
                    (game.effect==Reward::Chest && game.acquired==j) ? game.lidStep() : 0;
            if (t>0) {
                const auto& item=room.items[j];
                C3D_Mtx lid=v.matrix;
                float side=item.side*float(M_PI/2);
                Mtx_Translate(&lid,item.pos.x,item.pos.y,item.pos.z,true);
                Mtx_RotateY(&lid,side,true);
                // OpenTreasure moves the centre of the art object along
                // the view axis while rotating about the local X axis.
                Mtx_Translate(&lid,0,.25f*sinf(t*float(1.5*M_PI)),-1.375f*t,true);
                Mtx_RotateX(&lid,-t*float(.75*M_PI),true);
                Mtx_RotateY(&lid,-side,true);
                Mtx_Translate(&lid,-item.pos.x,-item.pos.y,-item.pos.z,true);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&lid);
            }

        } else if (b.object==LesserGate) {
            const auto& w=game.warp;
            Vec3 p=room.gateOrigin, hinge=w.origin(p,false);
            C3D_Mtx spin=v.matrix;
            float phi=w.side*float(M_PI/2);
            Mtx_Translate(&spin,hinge.x,hinge.y,hinge.z,true);
            Mtx_RotateY(&spin,w.angle+phi,true);
            Mtx_RotateX(&spin,w.rise()*float(M_PI/2),true);
            Mtx_RotateY(&spin,-phi,true);
            Mtx_Translate(&spin,-p.x,-p.y,-p.z,true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&spin);
        } else if (b.object==Windmill) {
            C3D_Mtx spin=v.matrix;
            Vec3 p=game.location==Village ? Vec3{16,30.875f,22.8125f} : Vec3{28,32.875f,35.8125f};
            Mtx_Translate(&spin,p.x,p.y,p.z,true);
            Mtx_RotateZ(&spin,-game.elapsed*float(.08*2*M_PI),true);
            Mtx_Translate(&spin,-p.x,-p.y,-p.z,true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&spin);
        } else if (b.object>=Moving && b.object<GoldMesh) {
            C3D_Mtx lift=v.matrix;
            Mtx_Translate(&lift,0,v.snap(room.offsets[b.object-Moving+1]),0,true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&lift);
        } else if (b.object==Hexahedron) {
            C3D_Mtx spin=v.matrix;
            Vec3 gem=game.gem();
            Mtx_Translate(&spin,gem.x,gem.y,gem.z,true);
            CubePose pose=CubePose::receiver(game.ritual.rotation);
            if (game.act==Act::Beam) {
                float t=bounded((game.actTime-1)/3.5f);
                pose=pose.towards(CubePose::aligned(),sineEase(t));
            } else if (game.act>Act::Beam && game.act<=Act::Disappear) {
                if (game.act==Act::Matrix) Mtx_RotateY(&spin,game.ritual.orbit*float(2*M_PI),true);
                pose=CubePose::aligned();
            }
            orient(spin,pose);
            if (game.hexOpacity()<1) {
                auto* env=C3D_GetTexEnv(0);
                C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT);
                C3D_TexEnvColor(env,0xffffff|(unsigned(255*game.hexOpacity())<<24));
                C3D_AlphaTest(false,GPU_ALWAYS,0);
            }
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&spin);
        } else if (b.object==HatMesh) {
            C3D_Mtx spin=v.matrix;
            Vec3 p=game.hat();
            // The prop is drawn in front of the actor for depth testing.
            // Bring it onto his stereo plane before the LookUp cel takes over.
            v.parallax(smooth((p.y-game.player.pos.y-17.5f/16)/1.5f));
            Mtx_Translate(&spin,p.x,p.y,p.z,true);
            Mtx_RotateY(&spin,20*(1-game.hatStep()),true);
            // TINY_CHAPEAUAO occupies a corner of its unit art-object box.
            // Rotate the rendered portion about the centre of its bounds.
            Mtx_Translate(&spin,-.125f,.40625f,-.125f,true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&spin);
        }
        C3D_DrawElements(GPU_TRIANGLES,b.count,C3D_UNSIGNED_SHORT,mesh.indices+b.start);
        if (b.object==Hexahedron || statue) textured();
        if (b.object==HatMesh) v.stereo(true);
        if (b.object || decal) v.apply();
    }
    if (stencil>=0) {
        C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
        C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
    }
}

// Flat effects use world-space quads and the same depth mapping as the mesh.
constexpr unsigned quad[]={0,1,2,2,1,3};
void rect(const View& v, Vec3 p, float w, float h) {
    for (unsigned i: quad) {
        float s=(i&1 ? .5f : -.5f)*w;
        vertex({p.x+s*v.nz,p.y+(i&2 ? .5f : -.5f)*h,p.z-s*v.nx});
    }
}

void contactShadow(const View& v,const Game& game) {
    const auto& p=game.player;
    if (game.summoned() || game.presenting() || game.turning() || game.fade>=1 ||
        p.climbing>=0 || p.swimming() || p.sinking) return;
    const auto& r=game.room();
    auto plane=r.collision(p.background);
    float sign=p.background ? -1.f : 1.f;
    float along=sign*r.across(p.pos),depth=sign*r.depth(p.pos),y=p.pos.y-4;
    for (const auto& ledge:plane.contacts(along-.06f,along+.06f)) {
        if (ledge.y>p.pos.y+.01f || ledge.y<y || along<ledge.lo-.06f || along>ledge.hi+.06f) continue;
        if (!ledge.solid() || !plane.supportsFeet(ledge,along,depth)) continue;
        y=ledge.y;
    }
    float height=p.pos.y-y;
    if (height>=4) return;
    float opacity=bounded(1-height*.25f)*(1-game.fade);
    Vec3 pos=game.hero();
    v.align(pos,0);
    pos.y=v.snap(y)-.03125f;
    v.stereo(false);
    if (game.effect==Reward::Chest || p.background) C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    else C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    for (unsigned i=0;i<2;++i) {
        solid((unsigned(opacity*(i ? 84 : 46))<<24)|0x2d0d24u);
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        rect(v,pos,v.snap((i ? .52f : .91f)*(.66f+.34f*opacity)),i ? .0625f : .125f);
        C3D_ImmDrawEnd();
    }
    v.stereo(true);
}

void drawFinds(const View& v,const Game& game,Mesh& mesh,u32 color) {
    const auto& room=game.room();
    if (game.fade>=1) return;
    const Batch* models[CubeMesh-GoldMesh+1]{};
    for (unsigned i=room.info.batches;i>0;--i) {
        const auto& b=room.batches[i-1];
        if (b.mask || b.object<GoldMesh) break;
        if (b.object>CubeMesh) continue;
        models[b.object-GoldMesh]=&b;
    }
    auto model=[&](unsigned tag,Vec3 p,float angle,float roll=0) {
        const auto* part=models[tag-GoldMesh];
        if (!part) return;
        C3D_Mtx spin=v.matrix;
        Mtx_Translate(&spin,p.x,p.y,p.z,true);
        Mtx_RotateY(&spin,angle,true);
        if (roll) Mtx_RotateZ(&spin,roll,true);
        if (tag==AntiMesh || tag==CubeMesh) {
            Mtx_RotateX(&spin,-.9553166181f,true);
            Mtx_RotateY(&spin,-.7853981634f,true);
        }
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&spin);
        C3D_SetBufInfo(&mesh.buffers[part->page]);
        C3D_DrawElements(GPU_TRIANGLES,part->count,C3D_UNSIGNED_SHORT,mesh.indices+part->start);
        v.apply();
    };
    float time=game.clock;
    if (room.outside()) shadowReceiver(true);
    for (unsigned i=0;i<room.info.items;++i) {
        const auto& item=room.items[i];
        if (!game.available(i) || (!item.looseGold() && item.kind!=AntiCube)) continue;
        if (!game.turning() && item.looseGold() && !(item.side&(1u<<room.side))) continue;
        Vec3 p=game.floatingItem(i);
        if (fabsf(v.right(p))>v.halfWidth+1 || fabsf(p.y-v.center.y)>v.halfHeight+1) continue;
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        textured(color);
        if (item.kind==AntiCube || item.kind==WholeCube) {
            model(item.kind==WholeCube ? CubeMesh : AntiMesh,p,2*game.collector.time);
        } else {
            auto pose=GoldPose::at(time,item.variant);
            auto* env=C3D_GetTexEnv(1);
            auto sceneLight=*env;
            C3D_TexEnvSrc(env,C3D_RGB,GPU_PRIMARY_COLOR,GPU_CONSTANT,GPU_PREVIOUS);
            C3D_TexEnvFunc(env,C3D_RGB,GPU_MULTIPLY_ADD);
            C3D_TexEnvColor(env,0xff000000|0x10101u*unsigned(255*pose.light*(1-game.fade)));
            model(GoldMesh,p,pose.yaw,pose.roll);
            *C3D_GetTexEnv(1)=sceneLight;
        }
    }
    if (room.outside()) shadowReceiver(false);
    auto reward=game.effect;
    float t=game.effectTime;
    if (reward==Reward::Chest) {
        float s=game.lidStep();
        if (!s || room.info.sprites<2) return;
        const auto& item=room.items[game.acquired];
        const auto& gradient=room.frame(room.sprites[room.info.sprites-2].idle,0);
        const auto& flare=room.frame(room.sprites[room.info.sprites-1].idle,0);
        float intensity=bounded(s*1.5f);
        Vec3 c=game.effectPos;
        float width=item.side&1 ? .6f : .8f;
        float depth=item.side&1 ? .8f : .6f;
        float texel=1.f/room.info.atlas;
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
        auto power=unsigned(191*intensity);
        textured(0xff000000|((power/2)<<16)|(power*257));
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (int face=0;face<4;++face) for (unsigned k:quad) {
            int corner=(face+int(k&1))&3;
            vertex({c.x+(corner==1 || corner==2 ? width : -width),
                    c.y-.5f+(k&2 ? 1.5f*intensity : 0),c.z+(corner<2 ? depth : -depth)},
                   (gradient.x+.5f+(k&1)*(gradient.w-1))*texel,
                   (gradient.y+.5f+(k&2 ? gradient.h-1 : 0))*texel);
        }
        C3D_ImmDrawEnd();
        float shine=bounded((s-.95f)*20);
        c.y+=4*(s-.5f)-.125f;
        if (shine>0) {
            float radius=v.halfWidth*(.55f-.05f*sinf((t-1)*5))*shine;
            Vec3 base=c;
            base.y-=radius;
            textured(0xff000000|unsigned(85*shine)*0x10101u);
            billboard(v,room.info.atlas,flare,base,radius,false,2*radius,2*radius);
        }
        normalBlend();
        textured();
        if (s>.5f) {
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
            unsigned tag=item.actor()==SmallKey ? KeyMesh : item.actor()==WholeCube ? CubeMesh : AntiMesh;
            model(tag,c,-2*(t-1));
        }
        return;
    }
    if (reward==Reward::None || game.presenting() || reward==Reward::OpeningDoor ||
        reward==Reward::Bit || t>=1.42f) return;
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    Vec3 c=game.effectPos;
    if (t<.63f && reward!=Reward::Denied && reward!=Reward::Chest) {
        solid((unsigned((1-t/.63f)*255)<<24)|(reward==Reward::Anti ? 0xff81e8 : 0x7fefff));
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (int i=0;i<12;++i) {
            float a=i*2.4f+time*.5f;
            float radius=.36f+(1+i%4)*t;
            float w=i&1 ? .125f : .0625f;
            rect(v,{c.x+cosf(a)*radius*v.nz,c.y+sinf(a)*radius,c.z-cosf(a)*radius*v.nx},w,w);
        }
        C3D_ImmDrawEnd();
    }
}

#include "ceremony.inc"

void uiStrip(const View& v,float x,float y,float w,float h,float u,float t,float tw,float th);

void drawScroll(const View& v,const Tutorial& tip,const Bubble& bubble,C3D_Tex& texture) {
    float step=tip.unroll();
    if (step<=0) return;
    v.stereo(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    C3D_TexBind(0,&texture);
    texturedOpacity(step/.4f);
    // Clip-space anchor (0.01, 0.6125), like the on-top scrolls in the
    // level scripts. Curls move apart without travelling down the screen.
    int half=int(roundf(step*(bubble.w-36)/2));
    int body=bubble.h-8, y=47-body/2;
    uiStrip(v,202-half-20,y-4,20,body+4,0,0,20,body+4);
    if (half) uiStrip(v,202-half,y,2*half,body,20,4,2*half,body);
    uiStrip(v,202+half,y,16,body+4,bubble.w-16,4,16,body+4);
    if (tip.ink()>0) {
        texturedOpacity(tip.ink());
        // The text stays at its final scale. Reveal only the ink between
        // the curls while the parchment is still moving.
        int width=2*half+28;
        uiStrip(v,200-width/2,y,width,body,(bubble.w-width)/2,128,width,body);
    }
}

void fadeQuad(const View& v,unsigned col,float amount);

void dialogue(const View& v, const Game& game) {
    const auto* line=game.speech();
    if (!line) {
        if (cachedScroll!=Label::None) drawScroll(v,game.tutorial,bubble,speechTex);
        return;
    }
    v.stereo(false);
    C3D_TexBind(0,&speechTex);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    if (line->group==Letter) {
        float amount=game.letter.opacity();
        fadeQuad(v,0,.4f*amount);
        texturedOpacity(amount);
        // Full-size ink on the upper LCD. Linear sampling on the 2x
        // render target softens contours before the display transfer.
        uiStrip(v,60,28,172,204,0,0,172,204);
        if (game.letter.age>2) {
            texturedOpacity(amount*bounded(game.letter.age-2));
            uiStrip(v,60,3,300,22,192,0,300,22);
        }
        return;
    }
    Vec3 anchor=game.hero();
    if (game.speaker>=0) anchor=game.pose(game.speaker).pos;
    else if (line && dotSpeech(line->group)) anchor=game.dot();
    int x=int(roundf(v.right(anchor)*v.pixels));
    int limit=194-bubble.w/2;
    x=x<-limit ? -limit : x>limit ? limit : x;
    int y=int(roundf((anchor.y-v.center.y)*v.pixels))+25;
    if (line->group==MapHelp) { x=0; y=112-bubble.h; }
    else if (line->below()) { if (line->zu()) x=0; y=-108; }
    else if (y+bubble.h>114) y=114-bubble.h;
    else if (y<0) y=0;
    int left=200+x-bubble.w/2, bottom=120-y;
    texturedOpacity(game.pageTime*5);
    uiStrip(v,left,bottom-bubble.h,bubble.w,bubble.h,0,0,bubble.w,bubble.h);
    if (game.pageTime>game.promptAt) {
        texturedOpacity(5*(game.pageTime-game.promptAt));
        uiStrip(v,left+bubble.w-12,bottom-(line->below() ? 8 : 16),16,16,448,0,16,16);
    }
}

static Vec3 lcd(const View& v,float x,float y) {
    return v.point((x-200)/v.pixels,(120-y)/v.pixels,0);
}

void uiStrip(const View& v,float x,float y,float w,float h,float u,float t,float tw,float th) {
    C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
    for (unsigned i=0;i<4;++i) {
        float a=(i&1)?1:0,b=(i&2)?1:0;
        vertex(lcd(v,x+w*a,y+h*b),(u+tw*a)/512.f,(t+th*b)/256.f);
    }
    C3D_ImmDrawEnd();
}

void backdrop(const View& v,float seconds,float speed) {
    C3D_TexBind(0,&menuStars);
    textured();
    float t=.05f+.05f*sinf(seconds*speed*.32f);
    uiStrip(v,0,0,400,240,13+200*t,120*t,400*(1-t),240*(1-t));
}

void fadeQuad(const View& v,unsigned col,float amount) {
    if (amount<=0) return;
    solid((col&0xffffff)|(unsigned(255*bounded(amount))<<24));
    screenQuad(v);
}



// StarField's 49 cubed lattice is mostly outside the 75 degree frustum.
// Rasterize just the visible rows at native resolution. Reuse the UI texture
// so the two eyes see the very same colors, with no second geometry pass.
void starFlight(Canvas c,float travel,float initial=1) {
    constexpr unsigned palette[]={
        0x14011c,0x6c1b2c,0xe17d35,0xf6e76c,0x9be2b1,0x43f6ff,
        0x649ae0,0xd685b4,0xbd3f75,0x621558,0xffffff
    };
    c.clear();
    float zoom=initial+travel/3,scale=1+travel/6;
    float focal=120.f/tanf(37.5f*float(M_PI)/180);
    for (unsigned plane=0;plane<49;++plane) {
        float z=2400-125*zoom+(plane-24.5f)*100;
        if (z<=.1f || z>=1000) continue;
        float stride=100*scale*focal/z;
        float fog=.00175f*z;
        float light=expf(-fog*fog*fog);
        for (int j=0;j<49;++j) {
            float y=120+stride*(j-24.5f);
            if (y<0 || y>=240) continue;
            for (int i=0;i<49;++i) {
                float x=200+stride*(i-24.5f);
                if (x<0 || x>=400) continue;
                unsigned seed=(i*49+j)*49+plane;
                unsigned color=palette[unsigned(noise01(seed)*10.999f)];
                unsigned rgb=0;
                for (unsigned shift=0;shift<24;shift+=8)
                    rgb|=unsigned(((color>>shift)&255)*light+.5f)<<shift;
                // The point shader offsets the corners by two source pixels.
                // Preserve sub-pixel coverage when downsampling 720p to 240p.
                constexpr float radius=2.f/3;
                for (int py=int(y)-1;py<=int(y)+1;++py) {
                    if (unsigned(py)>=240) continue;
                    float h=bounded(fminf(y+radius,py+1)-fmaxf(y-radius,py));
                    if (!h) continue;
                    for (int px=int(x)-1;px<=int(x)+1;++px) {
                        if (unsigned(px)>=400) continue;
                        float weight=h*bounded(fminf(x+radius,px+1)-fmaxf(x-radius,px));
                        if (!weight) continue;
                        auto& dot=c.tile[Canvas::offset(px,py)];
                        unsigned sum=255;
                        for (unsigned k=8;k<32;k+=8) {
                            unsigned total=((dot>>k)&255)+unsigned(((rgb>>(k-8))&255)*weight+.5f);
                            sum|=(total>255 ? 255 : total)<<k;
                        }
                        dot=sum;
                    }
                }
            }
        }
    }
}

// Intro and SaveIndicator use the same red unit face in a 14-unit high
// orthographic projection. Draw it at screen depth, after the world in
// both eyes. LCD Y runs downward, reversing the sign of the Z rotation.
void saveIndicator(const View& v,float x,float y,float angle,float opacity) {
    constexpr float scale=240.f/14;
    float c=cosf(angle)*scale*.5f,s=sinf(angle)*scale*.5f;
    v.apply();
    v.stereo(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    normalBlend();
    solid(0xffu|(unsigned(opacity*255+.5f)<<24));
    C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
    for (unsigned i=0;i<4;++i) {
        float u=i&1 ? 1.f : -1.f,w=i&2 ? 1.f : -1.f;
        vertex(lcd(v,200+x*scale+c*u-s*w,120-y*scale+s*u+c*w));
    }
    C3D_ImmDrawEnd();
}

void frontEnd(const View& v,const Flow& f) {
    using S=Screen;
    auto s=f.screen;
    float t=f.time;
    v.stereo(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    if (s==S::Flight) {
        C3D_TexBind(0,&speechTex);
        textured();
        uiStrip(v,0,0,400,240,0,0,400,240);
        return;
    }
    if (f.paused) fadeQuad(v,0,.78f);
    else if (s<=S::SaveNotice) fadeQuad(v,0xffffff,1);
    else if (s!=S::Fez && s!=S::Stars) backdrop(v,f.elapsed,2);
    if (s==S::Polytron || s==S::Trixel || s==S::Fez || s==S::Stars) {
        C3D_TexBind(0,&menuStars);
        textured();
        uiStrip(v,0,0,400,240,0,0,400,240);
    }
    C3D_TexBind(0,&speechTex);
    textured();
    C3D_AlphaTest(true,GPU_GREATER,0);
    if (s==S::Fez && f.fake && fmodf(t,1.43f)<.115f) {
        unsigned n=unsigned(t*60);
        for (unsigned y=0;y<240;y+=8) {
            unsigned hash=(n*15731+y*47)%31;
            int dx=hash<6 ? int(hash*4)-11 : 0;
            uiStrip(v,0,y,400,8,float(dx),y,400,8);
        }
    } else if (s!=S::White && s!=S::Exit) {
        if (s==S::Polytron) {
            auto* env=C3D_GetTexEnv(0);
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0,GPU_CONSTANT);
            C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);
            C3D_TexEnvColor(env,0xffffff|(unsigned(255*smooth((t-1.5f)*4))<<24));
            C3D_AlphaTest(true,GPU_GREATER,0);
        }
        uiStrip(v,0,0,400,240,0,0,400,240);
    }
    if (s==S::Polytron) fadeQuad(v,0xffffff,(t-3)*4);
    if (s==S::Trapdoor) fadeQuad(v,0xffffff,fmaxf(1-8*t,(t-1.625f)*4));
    if (s==S::Trixel) fadeQuad(v,0xffffff,fmaxf(1-2*t,(t-2)*2));
    if (s==S::SaveNotice) {
        saveIndicator(v,0,2.5f,t*3,1);
        fadeQuad(v,0xffffff,fmaxf(1-8*t,(t-3)*4));
    }
    if (s==S::Fez) fadeQuad(v,0xffffff,1-t/.75f);
}

void reboot(const View& v, const Game& game) {
    if (game.actTime<=3) return;
    // The original boot screen is a 512x360 bitmap. Reflow its title and
    // footer at word boundaries to keep the tiny type at native resolution.
    struct Strip { unsigned x, y, w, h, left, top; };
    static constexpr Strip lines[]={
        {8,7,32,32,8,6}, {47,7,249,17,47,5}, {296,7,182,17,44,19},
        {47,24,189,16,47,33}, {236,24,263,16,44,47},
        {8,58,337,11,8,65}, {8,91,306,31,8,79},
        {8,141,391,82,5,112},
        {8,321,207,13,8,196}, {222,321,261,13,8,210}, {8,339,194,12,8,225}
    };
    const auto& room=game.room();
    const auto& source=room.frame(Boot,0);
    v.stereo(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    for (auto line: lines) {
        if ((game.actTime-3)*260<line.top) continue;
        Frame strip{u16(source.x+line.x),u16(source.y+line.y),u16(line.w),u16(line.h),0};
        billboard(v,room.info.atlas,strip,
                  lcd(v,line.left,line.top+line.h),0,false,strip.w/v.pixels,strip.h/v.pixels);
    }
    if (game.actTime>4) {
        C3D_TexBind(0,&speechTex);
        textured();
        uiStrip(v,310,49,78,78,0,0,128,128);
    }
}

#include "transition.inc"
#include "navigation.inc"
#include "dot.inc"
#include "treasure.inc"
#include "liquid.inc"
#include "clouds.inc"
#include "lesser.inc"
#include "starfield.inc"

void drawLayers(const Game& game,const View& v,float inspect,unsigned side,float depth) {
    const Room& room=game.room();
    Mesh& mesh=meshes[room.outside()];
    C3D_RenderTargetClear(screen[side],C3D_CLEAR_ALL,0x000000FF,0);
    C3D_FrameDrawOn(screen[side]);
    C3D_SetBufInfo(&mesh.buffers[0]);
    C3D_TexBind(0,&mesh.texture(room));
    u32 intensity=unsigned((1.f-game.fade)*255.f+.5f);
    u32 color=0xff000000u|intensity*0x010101u;
    textured(color);
    if (game.flow.screen==Screen::Zoom) {
        unsigned w=screen[side]->frameBuf.width/2,h=screen[side]->frameBuf.height/2;
        unsigned u=unsigned(ceilf(w*game.flow.houseScale())),t=unsigned(ceilf(h*game.flow.houseScale()));
        C3D_SetScissor(GPU_SCISSOR_NORMAL,w-u,h-t,w+u,h+t);
    }
    v.apply();
    v.stereo(true);
    if (game.flow.tileTurning() && sceneImage.views) {
        pauseTurn(v,game.flow,side);
        return;
    }
    if (game.flow.title() || (game.flow.menu() && !game.flow.paused) || game.flow.screen==Screen::Exit) {
        frontEnd(v,game.flow);
        return;
    }
    if (game.act==Act::Restart) {
        reboot(v,game);
        return;
    }
    if (game.overlay!=Overlay::None) {
        navigation(v,game,depth,side);
        return;
    }
    Daylight day;
    if (room.outside()) {
        day=drawSky(v,game,color);
        if (game.location==Elders) templeSky.draw(v,game,side);
        if (game.act==Act::Warp && game.actTime>12) {
            v.stereo(false);
            fadeQuad(v,0,(game.actTime-12)/2.75f);
            v.stereo(true);
        }
        if (day.night>0) {
            Vec3 light=mix({1,1,1},day.fog,.4f*day.night);
            color=rgb(mix({0,0,0},light,1-game.fade));
        }
        drawLiquid(v,game,true);
        textured(color);
        drawBatches(v,game,mesh);
        shadowReceiver(true);
        drawResidents(v,game);
        shadowReceiver(false);
        if (game.summoned() && game.location==Elders) {
            radiance(v,game);
            drawBatches(v,game,mesh,true);
            spinRays(v,game);
            fragments(v,game,mesh);
        }
    } else {
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        drawBatches(v,game,mesh);
        C3D_SetBufInfo(&mesh.buffers[0]);
        for (unsigned i=0; i<room.info.walls; ++i) {
            Wall w=room.walls[i];
            if (w.nx*v.nx+w.nz*v.nz>0)
                C3D_DrawElements(GPU_TRIANGLES,6,C3D_UNSIGNED_SHORT,mesh.indices+room.info.indices+6*i);
        }
    }
    if (!room.outside()) drawResidents(v,game);
    drawGateLights(v,game,mesh);
    if (room.info.items || game.effect!=Reward::None) drawFinds(v,game,mesh,color);
    if (game.act!=Act::Delivery && !game.warp.hidden()) {
        contactShadow(v,game);
        drawGomez(v,game,color);
    }
    skyShadows.draw(v,game,day);
    drawLiquid(v,game,false);
    colorGrade(v,day,1-game.fade);
    if (room.lesserGate()) drawLesserWarp(v,game);
    drawPrizes(v,game,side);
    if (game.act==Act::Warp) {
        float t=game.actTime, expansion=bounded((t-12)/2.75f);
        v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        fadeQuad(v,0,.375f*powf(bounded(t/12),4)*(1-expansion));
        if (expansion>0) {
            drawDot(v,game,game.dot(),game.ritual.dotAngle,37.5f*expansion*(2-expansion),nullptr,
                    nullptr,.5f+.25f*expansion);
        }
        C3D_TexBind(0,&mesh.texture(room));
        v.stereo(true);
        warp(v,game);
    } else if (game.tour.visible) {
        const auto& d=game.tour;
        drawDot(v,game,game.dot(),d.spin,d.scale,nullptr,nullptr,1,(d.yaw-game.angle())*float(M_PI/2));
    }
    else if (game.preview.visible() && inspect==0) {
        const auto& d=game.preview;
        drawDot(v,game,d.center,d.time,d.scale,d.node<0 ? nullptr : &game.story.nodes[d.node],
                d.node==-2 ? &room : nullptr);
    }
    if (game.flash()>0) {
        v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        if (game.act==Act::Matrix) {
            C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
            fadeQuad(v,0xffffffu,.6f*game.flash());
            normalBlend();
        } else fadeQuad(v,0xffffffu,game.flash());
    }
    if (game.warp.white>0 || game.warp.black>0) {
        v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        fadeQuad(v,0xffffffu,game.warp.white);
        fadeQuad(v,0,game.warp.black);
    }
    if (game.summoned()) faults(v,game);
    if (game.flow.paused) frontEnd(v,game.flow);
    else if (game.flow.screen==Screen::Zoom) {
        v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        fadeQuad(v,0,1-game.flow.time/3);
        C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
    } else dialogue(v,game);
    if (game.nav.closing>0 && !game.flow.paused) {
        float t=game.nav.closing;
        float alpha=game.nav.wasMap ? (t>.5f ? .5f+.5f*cosf((1-t)*float(M_PI)) : 2*t*t) : t*t*t;
        v.apply();
        v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        sceneImage.blend(v,side,false,alpha);
    }
}

void drawEye(const Game& game,float inspect,unsigned side,float depth) {
    View v=viewFor(game,inspect,depth);
    drawLayers(game,v,inspect,side,depth);
    float opacity=game.flow.indicatorOpacity();
    if (opacity>0) {
        constexpr float aspect=400.f/240;
        saveIndicator(v,5.5f*aspect,-7+1.4f*aspect,game.flow.saveAngle,opacity);
    }
}

} // namespace

const uint16_t* mapPixels() { return static_cast<const uint16_t*>(navResources.atlas.data); }

const char* startRenderer(Game& game) {
    if (!C3D_Init(CommandBytes)) return "Citro3D";
    constexpr u32 transfer=GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0)
        | GX_TRANSFER_RAW_COPY(0) | GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8)
        | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8);
    // Sample a 2x2 grid per LCD pixel. The 3DS display transfer averages
    // the four samples after depth testing. Pixel-aligned UI texels cover
    // all four samples identically, preserving the original font edges.
    for (int attempt=0;attempt<3;++attempt) {
        int scale=attempt==2 ? 1 : 2;
        // The left and right eye draws are sequential. Only their colors
        // have to survive to the final display transfers. A shared depth
        // buffer saves 1,536,000 bytes of the 3DS's two VRAM banks.
        auto fmt=attempt==1 ? GPU_RB_DEPTH16 : GPU_RB_DEPTH24_STENCIL8;
        screen[0]=C3D_RenderTargetCreate(240*scale,400*scale,GPU_RB_RGBA8,fmt);
        screen[1]=C3D_RenderTargetCreate(240*scale,400*scale,GPU_RB_RGBA8,-1);
        if (screen[0] && screen[1]) {
            C3D_FrameBufDepth(&screen[1]->frameBuf,screen[0]->frameBuf.depthBuf,fmt);
            screen[1]->ownsDepth=false;
            u32 flags=transfer|GX_TRANSFER_SCALING(scale==2 ? GX_TRANSFER_SCALE_XY : GX_TRANSFER_SCALE_NO);
            for (unsigned i=0; i<2; ++i)
                C3D_RenderTargetSetOutput(screen[i],GFX_TOP,i ? GFX_RIGHT : GFX_LEFT,flags);
            break;
        }
        for (auto& target:screen) if (target) { C3D_RenderTargetDelete(target); target=nullptr; }
    }
    if (!screen[0]) return "top target";
    FILE* f=fopen(FEZ_DATA_DIRECTORY "/story.bin","rb");
    if (!f) return "story.bin";
    bool ok=game.story.read(f);
    fclose(f);
    if (!ok) return "story data";
    auto bytes=uintptr_t(_binary_room_shbin_end)-uintptr_t(_binary_room_shbin_start);
    shader=DVLB_ParseFile(_binary_room_shbin_start,bytes);
    if (!shader || R_FAILED(shaderProgramInit(&program)) ||
        R_FAILED(shaderProgramSetVsh(&program,&shader->DVLE[0]))) return "shader";
    C3D_BindProgram(&program);
    matrixLoc=shaderInstanceGetUniformLocation(program.vertexShader,"transform");
    eyeLoc=shaderInstanceGetUniformLocation(program.vertexShader,"eye");
    if (matrixLoc<0 || eyeLoc<0) return "projection";
    auto* a=C3D_GetAttrInfo();
    AttrInfo_Init(a);
    AttrInfo_AddLoader(a,0,GPU_SHORT,4);
    AttrInfo_AddLoader(a,1,GPU_SHORT,2);
    AttrInfo_AddLoader(a,2,GPU_UNSIGNED_BYTE,4);
    for (unsigned i=0;i<LocationCount;++i) {
        FILE* file=openScene(i);
        if (!file) return sceneFiles[i];
        bool valid=game.levels[i].read(file);
        fclose(file);
        if (!valid) return sceneFiles[i];
    }
    if (!meshes[0].reserve(game,false) || !meshes[1].reserve(game,true)) return "scene memory";
    for (auto& level:game.levels) if (level.info.flags&32) {
        if (!C3D_TexInit(&extraSky,512,512,GPU_RGBA8)) return "sky layers";
        C3D_TexSetFilter(&extraSky,GPU_NEAREST,GPU_NEAREST);
        C3D_TexSetWrap(&extraSky,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        break;
    }

    if (!game.linked()) return "unlinked door volumes";
    if (!skyShadows.open()) return "shadows.bin";
    if (!navResources.load()) return "navigation.bin";
    if (!C3D_TexInit(&speechTex,512,256,GPU_RGBA8)) return "speech texture";
    if (!C3D_TexInit(&playerTex,64,64,GPU_RGBA8)) return "Gomez";
    C3D_TexSetFilter(&playerTex,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&playerTex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    if (!C3D_TexInit(&starsTex,512,256,GPU_RGBA8) ||
        !fileRead(FEZ_DATA_DIRECTORY "/stars.bin",starsTex.data,starsTex.size)) return "stars texture";
    C3D_TexSetFilter(&starsTex,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&starsTex,GPU_REPEAT,GPU_REPEAT);
    C3D_TexFlush(&starsTex);
    if (!C3D_TexInit(&glitchTex,512,512,GPU_RGBA8) ||
        !fileRead(FEZ_DATA_DIRECTORY "/glitch.bin",glitchTex.data,glitchTex.size)) return "glitch texture";
    C3D_TexSetFilter(&glitchTex,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&glitchTex,GPU_REPEAT,GPU_REPEAT);
    C3D_TexFlush(&glitchTex);
    if (!sceneImage.init()) return "screen capture textures";
    if (!C3D_TexInit(&menuStars,512,256,GPU_RGBA8)) return "menu star field";
    C3D_TexSetFilter(&menuStars,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&menuStars,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    C3D_TexSetFilter(&speechTex,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&speechTex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    C3D_TexEnvInit(C3D_GetTexEnv(0));
    C3D_CullFace(GPU_CULL_NONE);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ONE,GPU_ZERO);
    game.reset();
    return nullptr;
}

void rendererStats(FILE* log) {
    if (!log || !screen[0] || !screen[1]) return;
    auto& fb=screen[0]->frameBuf;
    fprintf(log,"eye=%ux%u depth=%u shared=%d vram=%lu\n",fb.height,fb.width,
            fb.depthFmt==GPU_RB_DEPTH16 ? 16 : 24,fb.depthBuf==screen[1]->frameBuf.depthBuf,
            (unsigned long)vramSpaceFree());
    fprintf(log,"frames=%lu stereo=%lu fallbacks=%lu firstEye=%lu peak=%lu capacity=%lu linear=%lu\n",
            commands.frames,commands.stereo,commands.monoFallbacks,commands.firstEye,
            commands.total,CommandBytes,(unsigned long)linearSpaceFree());
    fprintf(log,"flight=%lu zoom=%lu house=%lu village=%lu\n",
            commands.flight,commands.zoom,commands.house,commands.village);
    fprintf(log,"skyFrames=%u skyUploads=%u skyPeak=%u skyClipped=%u\n",
            templeSky.frames,templeSky.uploads,templeSky.peak,templeSky.clipped);
}

bool render(const Game& game, const Panel& panel, float inspect, float depth, bool fullBright) {
    watch::mark(watch::Geometry,game);
    if (!meshes[game.room().outside()].load(game.room())) return false;
    watch::mark(watch::Lighting,game);
    if (!skyShadows.prepare(game,fullBright)) return false;
    watch::mark(watch::Scene,game);
    updateGomez(game);
    auto* lighting=C3D_GetTexEnv(1);
    C3D_TexEnvInit(lighting);
    if (!fullBright) {
        C3D_TexEnvSrc(lighting,C3D_RGB,GPU_PREVIOUS,GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(lighting,C3D_RGB,GPU_MODULATE);
    }
    Label scroll=(game.cinematic() && game.act!=Act::FirstTurn) || game.phase!=Playing ?
                 Label::None : game.tutorial.shown;
    auto& flow=game.flow;
    bool navigating=game.overlay!=Overlay::None;
    if (game.overlay==Overlay::Map) {
        C3D_TexEnvInit(lighting);
        mapDraw.update(game);
    }
    if (flow.screen==Screen::Polytron || flow.screen==Screen::Trixel) {
        if (cachedScreen!=flow.screen || (flow.screen==Screen::Trixel ?
            (flow.time<1.04f || flow.time>=2) : flow.time<1.8f)) {
            panel.emblem((uint32_t*)menuStars.data,flow);
            C3D_TexFlush(&menuStars);
        }
        menuReady=false;
    } else if (flow.screen==Screen::Fez || flow.screen==Screen::Stars) {
        if (cachedScreen!=flow.screen || flow.screen==Screen::Stars) {
            float t=flow.screen==Screen::Stars ? 1-cosf(bounded(flow.time/5)*float(M_PI/2)) : 0;
            float z=t<.5f ? 2*t*t : 1-2*(1-t)*(1-t);
            starFlight({panel,(uint32_t*)menuStars.data},0,z);
            C3D_TexFlush(&menuStars);
        }
        menuReady=false;
    } else if (game.overlay==Overlay::Inventory || game.overlay==Overlay::Treasure) {
        Label title=game.nav.caption.shown;
        if (menuReady || title!=inventoryTitle) {
            inventoryTitle=title;
            if (title!=Label::None) {
                inventoryScroll=panel.scroll((uint32_t*)menuStars.data,title);
                C3D_TexFlush(&menuStars);
            }
        }
        menuReady=false;
    } else if (!menuReady && (flow.menu() || navigating)) {
        Canvas c{panel,(uint32_t*)menuStars.data};
        c.clear(256);
        c.image(Art::Stars,0,0);
        C3D_TexFlush(&menuStars);
        menuReady=true;
    }
    int credits=flow.screen==Screen::Credits ? int(flow.time*31) : -1;
    bool changed=flow.screen!=cachedScreen || flow.version!=cachedVersion || credits!=creditScroll;
    static Overlay oldOverlay=Overlay::None;
    if (flow.screen==Screen::Pause && cachedScreen==Screen::Play) sceneImage.save(false);
    if (navigating && oldOverlay==Overlay::None) sceneImage.save(true);
    if (!navigating && oldOverlay!=Overlay::None && game.nav.closing>0) sceneImage.save(false);
    static bool wasReturning=false,wasOpening=false;
    bool returning=flow.screen==Screen::Play && flow.tileTurning();
    if (wasOpening || flow.openingPause() || returning!=wasReturning) changed=true;
    wasOpening=flow.openingPause();
    wasReturning=returning;
    bool smoothUI=flow.tileTurning();
    smoothUI|=game.speech() && game.speech()->group==Letter;
    auto filter=smoothUI ? GPU_LINEAR : GPU_NEAREST;
    C3D_TexSetFilter(&speechTex,filter,filter);
    static unsigned oldFace=0,oldCursor=0;
    static bool oldSettled=false;
    bool settled=game.nav.time>=.75f && fabsf(game.nav.angle-game.nav.target)<=.015f;
    if (game.overlay==Overlay::Inventory && oldSettled!=settled) changed=true;
    oldSettled=settled;
    if (game.overlay!=oldOverlay || oldFace!=game.mapSide || oldCursor!=game.cursor) changed=true;
    oldOverlay=game.overlay;
    oldFace=game.mapSide;
    oldCursor=game.cursor;
    static bool boot=false;
    if (boot!=(game.act==Act::Restart)) { boot=!boot; changed=true; }
    cachedVersion=flow.version;
    cachedScreen=flow.screen;
    creditScroll=credits;
    if (returning) {
        // The last pause page is still the outgoing face of the cube.
    } else if (flow.screen==Screen::Flight) {
        starFlight({panel,(uint32_t*)speechTex.data},flow.starTravel());
        C3D_TexFlush(&speechTex);
    } else if (boot || flow.title() || flow.menu()) {
        if (changed || flow.screen==Screen::Stars) {
            auto* data=(uint32_t*)speechTex.data;
            if (flow.title()) panel.splash(data,flow);
            else if (flow.menu()) panel.menu(data,game);
            else {
                Canvas c{panel,data};
                c.clear(128);
                c.image(Art::Laser,0,0);
            }
            C3D_TexFlush(&speechTex);
        }
    } else if (navigating && !game.speech()) {
        if (changed || cachedPage) {
            cachedPage=nullptr;
            cachedScroll=Label::None;
            panel.inventory((uint32_t*)speechTex.data,game);
            C3D_TexFlush(&speechTex);
        }
    } else if (changed || cachedPage!=game.speech() || scroll!=cachedScroll ||
               (cachedPage && cachedPage->group==Letter && cachedLetters!=game.letter.visible())) {
        cachedPage=game.speech();
        cachedScroll=scroll;
        if (cachedPage) {
            cachedLetters=game.letter.visible();
            bubble=panel.bubble((uint32_t*)speechTex.data,*cachedPage,cachedLetters);
            C3D_TexFlush(&speechTex);
        } else if (scroll!=Label::None) {
            bubble=panel.scroll((uint32_t*)speechTex.data,scroll);
            C3D_TexFlush(&speechTex);
        }
    }
    bool stereo=depth>0;
    watch::mark(watch::DrawLeft,game);
    drawEye(game,inspect,0,depth);
    u32 used,capacity;
    GPUCMD_GetBuffer(nullptr,&capacity,&used);
    if (used*4>commands.firstEye) commands.firstEye=used*4;
    // Both eyes draw the same geometry. Reserve extra state and alignment
    // space for the second list instead of ever appending past the end.
    if (stereo && 2*used+1024>capacity) {
        ++commands.monoFallbacks;
        stereo=false;
    }
    if (stereo!=gfxIs3D()) gfxSet3D(stereo);
    if (stereo) {
        watch::mark(watch::DrawRight,game);
        C3D_FrameSplit(CommandFlags);
        drawEye(game,inspect,1,-depth);
        ++commands.stereo;
    }
    commands.phase=flow.screen==Screen::Flight ? &commands.flight :
        flow.screen==Screen::Zoom ? &commands.zoom : flow.screen!=Screen::Play ? nullptr :
        game.location==House ? &commands.house : game.location==Village ? &commands.village : nullptr;
    sceneImage.track();
    return true;
}

void submitFrame() {
    C3D_FrameEnd(CommandFlags);
    ++commands.frames;
    u32 bytes=u32(C3D_GetCmdBufUsage()*CommandBytes);
    if (commands.total<bytes) commands.total=bytes;
    if (commands.phase && *commands.phase<bytes) *commands.phase=bytes;
}

void stopRenderer() {
    C3D_FrameSync();
    if (skyShadows.texture.data) C3D_TexDelete(&skyShadows.texture);
    navResources.release();
    C3D_TexDelete(&speechTex);
    C3D_TexDelete(&playerTex);
    C3D_TexDelete(&starsTex);
    C3D_TexDelete(&glitchTex);
    C3D_TexDelete(&menuStars);
    sceneImage.release();
    if (extraSky.data) C3D_TexDelete(&extraSky);
    for (Mesh& mesh:meshes) mesh.release();
    shaderProgramFree(&program);
    DVLB_Free(shader);
    C3D_Fini();
}

} // namespace fez
