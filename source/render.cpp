#include "storage.hpp"
#include <3ds.h>
#include <citro3d.h>
#include "render.hpp"
#include "collectible.hpp"
#include "prop_faces.hpp"
#include "dot.hpp"
#include "starfield.hpp"
#include "sky_crop.hpp"
#include "title_mesh.hpp"
#include "endfilm.hpp"
#include "panel.hpp"
#include "packed.hpp"
#include "atlas_cache.hpp"
#include "startup.hpp"
#include "light_mask.hpp"
#include "vistas.hpp"
#include "quantum.hpp"
#include "portals.hpp"
#include "watch.hpp"
#include "benchmark.hpp"
#include "visibility.hpp"
#include "frame_budget.hpp"
#include "rift_bounds.hpp"
#include "terrain_filter.hpp"
#include "support_shadow.hpp"
#include "look_mesh.hpp"
#include "stereo_queue.hpp"
#include "anaglyph.hpp"
#include "glasses_view.hpp"

namespace fez {
namespace {
struct Mesh {
    Vertex* vertices=nullptr;
private:
    u16* indices=nullptr;
public:
    // Only the horizontal renderer writes a standalone, repeated page.
    // All logical offsets into a room must pass through at().
    u16* quadPage() { return indices; }
    C3D_BufInfo buffers[PageCount]{};
    C3D_Tex atlas[2]{};
    // Sky layers are numbered contiguously by the room reader.
    unsigned skyEnd[3]{};
    void measureSky(const Room& room,const C3D_Tex& tex) {
        for (auto& end:skyEnd) end=0;
        const auto& h=room.info;
        if (!room.sky.count || room.sky.tiled() || (h.flags&32)) return;
        const auto* pixels=static_cast<const uint32_t*>(tex.data);
        for (unsigned i=0;i<h.sprites;++i) {
            const auto& s=room.sprites[i];
            if (s.type!=SkyLayer || s.id>=3) continue;
            const auto& f=room.frame(s.idle,0);
            unsigned rows=skyRows(pixels,h.atlas,f);
            if (rows+3<f.h) skyEnd[s.id]=rows;
        }
    }
    unsigned resident=LocationCount,quads=0,capacity=0;
    quantum::Field* field=nullptr;
    unsigned fieldStart=0,fieldPages=0;
    PropFaces prop[2]{};
    const u16* at(unsigned index) const { return indices+packed::offset(quads,index); }
    C3D_Tex& texture(const Room& room) { return atlas[room.info.atlas==1024]; }
    bool reserve(const Game& game,bool large);
    bool load(const Room& room,uint32_t replayEpoch);
    // During a flight only the origin atlas is still visible. Its vertex
    // and index storage can already be filled with the receiving room.
    unsigned staged=LocationCount;
    packed::Stream stream{};
    FILE* input=nullptr;
    bool readingAtlas=false;
    void cancel();
    bool prepare(const Room& room,unsigned blocks);
    void release();
};

// Cache by atlas size so large interiors share the exterior pool. No linear
// allocation in the frame loop, including when a much larger level is entered.
Mesh meshes[2];
terrain::Cache terrainCache[2];
terrain::TurnRuns turnRuns;
bool fixedWalls=false;
#ifdef FEZ_DIAGNOSTICS
unsigned terrainBuildMask=0;
#endif

C3D_RenderTarget* screen[2];
unsigned maxSamples=1, activeSamples=1;
ViewBudget sampleBudget;
float previousCPU=0;
constexpr u32 displayTransfer=GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0)
    | GX_TRANSFER_RAW_COPY(0) | GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8)
    | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8);

// Render targets share a depth surface. Change the stride and resolve for
// both eyes only after the previous display transfer has completed.
void selectSamples(unsigned samples) {
    if (!samples || samples>maxSamples) samples=maxSamples;
    if (samples==activeSamples) return;
    const auto scale=samples==4 ? GX_TRANSFER_SCALE_XY : samples==2 ? GX_TRANSFER_SCALE_X : GX_TRANSFER_SCALE_NO;
    for (auto* target:screen) {
        C3D_FrameBufAttrib(&target->frameBuf,samples>1 ? 480 : 240,samples==4 ? 800 : 400,false);
        target->transferFlags=displayTransfer|GX_TRANSFER_SCALING(scale);
    }
    activeSamples=samples;
}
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
C3D_Tex playerTex, dustTex;
C3D_Tex starsTex,glitchTex,holeStars,holeRips;
C3D_Tex menuStars;
C3D_Tex extraSky;
bool menuReady=false;
MenuSelector menuSelector;
Bubble bubble;
const Page* cachedPage;
unsigned cachedLetters=0;
Label cachedScroll=Label::None;
Screen cachedScreen=Screen::Play;
unsigned cachedVersion=0;
int creditScroll=-1;
shaderProgram_s program;
DVLB_s* shader;
int matrixLoc, eyeLoc, eyeScaleLoc, starScaleLoc, vertexEffectLoc, orthoEyeLoc, splitGainLoc, dollyLoc;
int shardModeLoc, faceLightLoc;
// This program is assembled from room.v.pica, then linked into the executable.
extern "C" {
    extern u32 _binary_room_shbin_start[];
    extern u8 _binary_room_shbin_end[];
    extern u32 _binary_horizontal_shbin_start[];
    extern u8 _binary_horizontal_shbin_end[];
}

bool fileRead(const char* path, void* dest, size_t count) {
    FILE* f=fopen(path,"rb");
    if (!f) return false;
    bool ok=fread(dest,1,count,f)==count && fgetc(f)==EOF;
    fclose(f);
    return ok;
}

static packed::SceneReader sceneReader;
static AtlasCache atlasCache;
static startup::Lights lights;
static FILE* openScene(unsigned location,bool geometry=false) {
    char path[80];
    snprintf(path,sizeof(path),FEZ_DATA_DIRECTORY "/%s.bin",sceneFiles[location]);
    return geometry ? sceneReader.open(path) : fopen(path,"rb");
}

bool Mesh::reserve(const Game& game,bool large) {
    unsigned v=0,n=0;
    for (const auto& r:game.levels) {
        if (large!=(r.info.atlas==1024)) continue;
        const auto& h=r.info;
        if (h.vertices>v) v=h.vertices;
        if (packed::indexCount(r)>n) n=packed::indexCount(r);
        C3D_Tex& tex=texture(r);
        if (!tex.data) {
            if (!C3D_TexInit(&tex,h.atlas,h.atlas,GPU_RGBA8)) return false;
            C3D_TexSetFilter(&tex,GPU_NEAREST,GPU_NEAREST);
            C3D_TexSetWrap(&tex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        }
    }
    if (!large) {
        if (n<packed::IndexPage) n=packed::IndexPage;
        if (v<horizontal::MaxQuads*4) v=horizontal::MaxQuads*4;
    }
    capacity=v;
    vertices=(Vertex*)linearAlloc(v*sizeof(Vertex));
    indices=(u16*)linearAlloc(n*sizeof(u16));
    if (!vertices || !indices) return false;
    for (unsigned i=0;i*PageSize<v;++i) {
        BufInfo_Init(&buffers[i]);
        if (BufInfo_Add(&buffers[i],vertices+i*PageSize,sizeof(Vertex),3,0x210)<0) return false;
    }
    return true;
}

static FILE* openAtlas(unsigned level) {
    char path[80];
    snprintf(path,sizeof(path),FEZ_DATA_DIRECTORY "/%s%satlas.bin",level ? sceneFiles[level] : "",
             level ? "-" : "");
    return sceneReader.open(path);
}

static bool cacheableAtlas(const Room& room,const C3D_Tex& tex) {
    // Additional skies and the quantum field must be restored together.
    return tex.size==AtlasCache::Size && !(room.info.flags&32) && room.info.location!=AreaQuantum;
}

void Mesh::cancel() {
    if (staged==LocationCount) return;
    if (input) fclose(input);
    input=nullptr;
    staged=resident=LocationCount;
}

bool Mesh::prepare(const Room& room,unsigned blocks) {
    const auto& h=room.info;
    if (staged!=h.location) {
        cancel();
        staged=h.location;
        field=nullptr;
        readingAtlas=false;
        input=openScene(h.location,true);
        if (!input || fseek(input,room.meshOffset,SEEK_SET) ||
            !stream.begin(input,vertices,h.vertices*sizeof(Vertex))) return false;
    }
    if (!input) return true;
    if (!stream.advance(input,blocks)) return false;
    if (stream.left) return true;
    if (readingAtlas) {
        bool ok=fgetc(input)==EOF && !ferror(input);
        fclose(input);
        input=nullptr;
        if (ok) atlasCache.publish(h.location);
        return ok;
    }
    bool ok=packed::readIndices(input,room,indices,true);
    fclose(input);
    input=nullptr;
    if (!ok) return false;
    unsigned count=packed::indexCount(room);
    quads=room.quadIndices;
    bool directional=false;
    for (unsigned i=0;i<h.sprites;++i)
        if (room.sprites[i].type==Sky && room.sprites[i].id) directional=true;
    light::Basis basis;
    // In caves and other fixed skies the combiner needs no extra stages.
    // The CMY and sewer palettes have their own lighting path.
    if (!directional) basis.constant(h);
    bool lit=directional || (h.diffuse>0 && h.liquid!=Sewer);
    for (unsigned i=0;i<h.batches;++i) {
        const auto& b=room.batches[i];
        if (b.start<quads) {
            if (lit && (b.object<Dynamic || room.bodies[b.object-Dynamic].actor!=LightningPlatform))
                light::orient(vertices+b.start/6*4,b.count/6,basis);
            continue;
        }
        const u16* local=at(b.start);
        for (unsigned j=0;j<b.count;++j)
            if (local[j]>=PageSize || b.page*PageSize+local[j]>=h.vertices) return false;
        if (h.location==Elders && (b.object==GoldMesh || b.object==CubeMesh))
            PropFaces::shardSlots(vertices+b.page*PageSize,local,b.count);
        if (h.location==Elders && (b.object==HatMesh || b.object==Hexahedron))
            prop[b.object==HatMesh].group(vertices+b.page*PageSize,indices+packed::offset(quads,b.start),b.count);
    }
    for (unsigned i=0;i<6*h.walls;++i)
        if (*at(h.indices+i)>=h.vertices) return false;
    if (h.vertices) GSPGPU_FlushDataCache(vertices,h.vertices*sizeof(Vertex));
    if (count) GSPGPU_FlushDataCache(indices,count*sizeof(u16));
    if (blocks!=~0u && cacheableAtlas(room,texture(room))) {
        if (auto* slot=atlasCache.stage(h.location)) {
            readingAtlas=true;
            input=openAtlas(h.location);
            return input && stream.begin(input,slot,AtlasCache::Size);
        }
    }
    return true;
}

bool Mesh::load(const Room& room,uint32_t replayEpoch) {
    const auto& h=room.info;
    if (resident==h.location && staged==LocationCount) return true;
    // A replay can skip frames. Finish any outstanding blocks before the
    // first actual draw, or discard a partial read on an unrelated cut.
    if (!prepare(room,~0u)) return false;
    staged=resident=LocationCount;
    auto& tex=texture(room);
    bool cacheable=cacheableAtlas(room,tex);
    if (cacheable) {
        atlasCache.reserve(envGetHeapSize());
        if (atlasCache.restore(h.location,tex.data)) {
            measureSky(room,tex);
            C3D_TexFlush(&tex);
            resident=h.location;
            return true;
        }
    }
    FILE* f=openAtlas(h.location);
    if (!f) return false;
    bool ok=packed::read(f,tex.data,tex.size);
    if (ok && (h.flags&32)) {
        ok=extraSky.data && packed::read(f,extraSky.data,extraSky.size);
        if (ok) C3D_TexFlush(&extraSky);
    }
    if (ok && h.location==AreaQuantum) {
        // Other exterior maps use a much larger vertex allocation. QUANTUM
        // uses the free tail of that allocation for its per-room material
        // library. The dynamic region starts on the next 16-bit index page.
        unsigned slots=(sizeof(quantum::Field)+sizeof(Vertex)-1)/sizeof(Vertex);
        fieldStart=(h.vertices+PageSize-1)/PageSize;
        if (capacity<=slots || (capacity-slots)/PageSize<=fieldStart) ok=false;
        else {
            fieldPages=(capacity-slots)/PageSize-fieldStart;
            field=reinterpret_cast<quantum::Field*>(vertices+capacity-slots);
            ok=field->read(f);
            if (ok) {
                // Keep trial-to-trial image comparisons reproducible. Live games have no replay epoch.
                field->reset(replayEpoch ? replayEpoch : uint32_t(svcGetSystemTick()));
                GSPGPU_FlushDataCache(field->indices,sizeof(field->indices));
            }
        }
    }
    ok=ok && fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if (!ok) return false;
    if (cacheable) atlasCache.store(h.location,tex.data);
    measureSky(room,tex);
    C3D_TexFlush(&tex);
    resident=h.location;
    return true;
}

void Mesh::release() {
    cancel();
    for (auto& tex:atlas) if (tex.data) C3D_TexDelete(&tex);
    linearFree(indices);
    linearFree(vertices);
}

struct View {
    Vec3 center;
    float halfWidth,halfHeight,pixels,nx,nz;
    float eye,zero,depthUnit,horizontal,limit;
    float frontGain=1,backGain=1;
    unsigned mask;
    bool perspective=false;
    float sharedWidth=1;
    Vec3 eyePosition{};
    C3D_Mtx matrix;
    float right(Vec3 p) const { return (p.x-center.x)*nz-(p.z-center.z)*nx; }
    // Always resolve half-pixel ties in the same direction, including the
    // negative coordinates on the left side of the camera.
    float snap(float a) const { return perspective ? a : floorf(a*pixels+.5f)/pixels; }
    Vec3 point(float x,float y,float depth) const {
        return {center.x+x*nz+depth*nx,center.y+y,center.z-x*nx+depth*nz};
    }
    C3D_FVec clipPlane(int i) const {
        auto p=matrix.r[i>>1];
        if (i%2) p=FVec4_Scale(p,-1);
        if ((i>>1)==1) p=FVec4_Add(p,FVec4_Scale(matrix.r[3],sharedWidth));
        else if (i!=5) p=FVec4_Add(p,matrix.r[3]);
        return p;
    }
    bool visible(const Batch& b) const {
        if (perspective) {
            // Reject only if every corner of the AABB is outside the same
            // frustum plane. Near walls often span both sides of the eye.
            for (int i=0;i<6;++i) {
                auto p=clipPlane(i);
                if (p.w+p.x*(p.x>0 ? b.high.x : b.low.x)+
                        p.y*(p.y>0 ? b.high.y : b.low.y)+
                        p.z*(p.z>0 ? b.high.z : b.low.z)<-.01f) return false;
            }
            return true;
        }
        if (!(b.mask&mask) || b.high.y<center.y-halfHeight || b.low.y>center.y+halfHeight)
            return false;
        Vec3 m=mix(b.low,b.high,.5f);
        float extent=(b.high.x-m.x)*fabsf(nz)+(b.high.z-m.z)*fabsf(nx);
        return fabsf(right(m))<=halfWidth+extent+.5f;
    }
    bool visible(const Batch& b,Vec3 offset) const {
        return perspective || visibility::translated(b,offset,center,nx,nz,halfWidth,halfHeight);
    }
    void apply() const { C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&matrix); }
    void parallax(float amount) const {
        const bool shifted=amount!=0 && limit!=0;
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,orthoEyeLoc,shifted && !perspective);
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,splitGainLoc,frontGain!=backGain);
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,dollyLoc,shifted && perspective);
        C3D_FVUnifSet(GPU_VERTEX_SHADER,eyeLoc,zero,amount*eye/depthUnit,amount*limit,horizontal);
        if (shifted && !perspective)
            C3D_FVUnifSet(GPU_VERTEX_SHADER,eyeScaleLoc,horizontal*(eye>0 ? frontGain : backGain),
                          horizontal*(eye>0 ? backGain : frontGain),0,0);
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

View viewFor(const Game& game, float inspect, float strength,const distant::Face* target) {
    View v{};
    bool outside=game.room().outside();
    v.pixels=game.faraway.active() ? game.faraway.zoom()*(16.f/3) : game.pixelsPerUnit();
    Vec3 g=game.hero(), focus=target ? target->focus(game) : game.camera;
    float turn=game.drawAngle()+inspect, angle=turn*float(M_PI/2);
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
    if (game.machines.shake>0) {
        float t=game.machines.shake;
        unsigned seed=unsigned(t/Tick)*1664525u+1013904223u;
        float delta=game.machines.strength*bounded(t*4);
        float dx=(int(seed&255)-127)*delta/127;
        focus.x+=v.nz*dx;
        focus.z-=v.nx*dx;
        focus.y+=(int((seed>>8)&255)-127)*delta/127;
    }
    if (game.location==AreaSkull) {
        for (unsigned j=0;j<game.room().bodyCount;++j) if (game.room().bodies[j].actor==GiantSkull) {
            unsigned seed=unsigned(game.clock/Tick)*1664525u+1013904223u;
            float amplitude=game.machines.poses[j].amount;
            focus.x+=(int(seed&255)-127)*amplitude/127;
            focus.y+=(int((seed>>8)&255)-127)*amplitude/127;
            focus.z+=(int((seed>>16)&255)-127)*amplitude/127;
        }
    }
    bool tracking=game.faraway.active() || game.ending.controls() || game.summoned() ||
                  (game.location==World && game.tour.visible);
    v.center=tracking ? focus : Vec3{v.snap(focus.x),v.snap(focus.y),v.snap(focus.z)};
    float distance=outside ? 80.f : 20.f;
    C3D_Mtx projection,view;
    Mtx_OrthoTilt(&projection,-v.halfWidth,v.halfWidth,-v.halfHeight,v.halfHeight,
                  .1f,outside ? 165.f : 48.f,false);
    auto c=v.center;
    Mtx_LookAt(&view,FVec3_New(c.x+distance*v.nx,c.y,c.z+distance*v.nz),
               FVec3_New(c.x,c.y,c.z),FVec3_New(0,1,0),false);
    Mtx_Multiply(&v.matrix,&projection,&view);
    // At 1x sampling, 20/24/28 pixels per block put some rows exactly
    // on nearest-texel boundaries. Bias the vertical LCD sample only
    // (tilted projection). Geometry and the sprite still move together.
    if (outside && !tracking && activeSamples==1 &&
        (v.pixels==20 || v.pixels==24 || v.pixels==28))
        v.matrix.r[0].w+=.125f/120;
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
               float anchor, bool left=false, float width=0, float height=0,
               float top=0,float bottom=1) {
    float inverse=1.f/size;
    if (!width) width=a.w/16.f;
    if (!height) height=a.h/16.f;
    C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
    for (unsigned i=0; i<4; ++i) {
        float s=(i&1) ? 1.f : 0.f, t=(i&2) ? bottom : top;
        float offset=(left ? -1.f : 1.f)*(s*width-anchor);
        vertex({base.x+offset*view.nz,base.y+(1-t)*height,base.z-offset*view.nx},
               (a.x+s*a.w)*inverse,(a.y+t*a.h)*inverse);
    }
    C3D_ImmDrawEnd();
}

#include "lantern.inc"

void updateGomez(const Game& game) {
    const auto& p=game.player;
    auto anim=p.animation(game.room());
    bool bare=game.room().bare(anim.clip);
    const auto& cel=game.room().cel(anim.clip,anim.frame);
    static const GomezLibrary::Cel* old=nullptr;
    static bool oldBare=false;
    static auto oldPalette=light::PlayerPalette::Normal;
    auto palette=light::playerPalette(game.room());
    if (&cel==old && bare==oldBare && palette==oldPalette) return;
    oldPalette=palette;
    old=&cel;
    oldBare=bare;
    auto& a=cel.frame;
    auto* out=(uint32_t*)playerTex.data;
    const auto* src=gomez.pixels.data+cel.offset;
    for (unsigned y=0;y<a.h;++y) for (unsigned x=0;x<a.w;++x) {
        uint32_t color=gomez.palette[*src++];
        if (bare && (color>>24)>((color>>16)&255)+40) color=0;
        unsigned addr=Canvas::offset(x,y)%4096+(y/8)*512;
        out[addr]=light::playerColor(color,palette);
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
    float opacity=game.hurtOpacity()*(1-game.sight.blend);
    if (opacity<=0) return;
    const auto& player=game.player;
    const auto& room=game.room();
    auto anim=player.animation(room);
    const auto& a=room.frame(anim.clip,anim.frame);
    float center=player.spriteAnchor(room,a);
    Vec3 pos=game.hero();
    const bool tour=game.act==Act::DotSpiral || game.act==Act::DotTour || game.act==Act::DotPan;
    if (tour && game.location==World && !game.dotDone) {
        // After ExitDoor the collision anchor is still inside the doorway.
        // Use the same front face as in play, fixed to the village during
        // the orbit. From the reverse side the house must still occlude it.
        Vec3 front=Room::unproject(room.side,0,0,.5f);
        pos.x+=front.x;
        pos.z+=front.z;
    }
    v.align(pos,center/16.f);
    float top=0,bottom=1;
    if (!game.pipe.crop(pos.y,a.h/16.f,top,bottom)) return;
    // Both eyes see Gomez at exactly the same LCD coordinates.
    v.stereo(false);
    C3D_TexBind(0,&playerTex);
    bool normal=game.effect!=Reward::OpeningDoor && game.act==Act::Free && game.phase==Playing && !game.enteringTunnel && !game.warp.travelling &&
                !game.presenting() && game.effect!=Reward::Chest && player.clip!=EnterDoor &&
                player.clip!=ExitDoor && player.clip!=Victory;
    // During the flyover the camera passes behind the village. The
    // sprite and its contact patch must both go through the depth test,
    // including the last turn before Dot starts talking.
    // Keep the actor on his world plane while Dot's camera passes
    // behind him. Advancing him toward the rotating eye crosses walls.
    if (normal) {
        // The source face sits on the front of a unit box. The centre
        // of a doorway is up to 7/16 of a block behind its painted door.
        // Move only in depth, including on intermediate camera angles.
        float offset=.5f;
        if (player.hanging>=0 || player.pulling()) {
            // A straight ledge grab places the body a quarter of its
            // width beyond the held face. Its collision anchor remains
            // at the block center for the hoist. Project the extra depth
            // onto the camera so the reverse view still hides the body.
            float half=player.hanging>=0 ? room.platforms[player.hanging].halfDepth() : .5f;
            float facing=(player.gripSide&1) ? v.nx : v.nz;
            if (player.gripSide&2) facing=-facing;
            float reach=fmaxf(0,half+Player::Radius*.5f-offset);
            // The pull sheet still overlaps the lip until the idle frame.
            // Keep clearance throughout the animation, including side views.
            if (player.pulling() && !player.background)
                offset+=Player::Radius*.5f*(1.f-fmaxf(0,facing));
            offset+=reach*fmaxf(0,facing);
        }
        pos.x+=v.nx*offset;
        pos.z+=v.nz*offset;
    }
    if (normal) {
        // PICA depth is reversed. Only draw the hidden texels through a
        // nearer surface. A leaf or a single edge can cut through a frame,
        // and each eye has a different occlusion mask.
        if (stencilAvailable()) C3D_StencilTest(true,GPU_EQUAL,0,NoSilhouette,0);
        C3D_DepthTest(true,GPU_LESS,GPU_WRITE_COLOR);
        texturedOpacity(.5f*(1-game.fade)*opacity,0);
        billboard(v,64,a,pos,center/16.f,player.left,0,0,top,bottom);
        if (stencilAvailable()) C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
        C3D_DepthTest(true,GPU_GEQUAL,room.lesserGate() ? GPU_WRITE_ALL : GPU_WRITE_COLOR);
    } else if (game.presenting() || game.warp.travelling) C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    else if (game.effect==Reward::Chest || tour) C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    else C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    if (game.sight.active || opacity<1) texturedOpacity(opacity,color&0xffffff);
    else textured(color);
    if (room.outside()) shadowReceiver(true);
    billboard(v,64,a,pos,center/16.f,player.left,0,0,top,bottom);
    if (room.outside()) shadowReceiver(false);
    C3D_TexBind(0,&meshes[room.info.atlas==1024].texture(room));
    if (game.location==Elders && game.glassesOpacity()>0) {
        const auto& s=room.sprites[game.history.global&WorldHistory::Finished64 ? 13 : 12];
        Vec3 anchor=game.hat();
        v.parallax(smooth((anchor.y-player.pos.y-.796875f)/1.5f));
        anchor.y-=.125f;
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        texturedOpacity(game.glassesOpacity(),0xffffff);
        billboard(v,room.info.atlas,room.frame(s.idle,0),anchor,.5f,false,1,.25f);
        textured();
    }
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
Daylight drawSky(const View& v,const Game& game,u32 fade,bool gradientOnly=false) {
    const auto& r=game.room();
    const auto size=r.info.atlas;
    auto& atlas=meshes[1].texture(r);
    const auto* pixels=static_cast<const uint32_t*>(atlas.data);
    Daylight day;
    Vec3 clouds{1,1,1};
    const auto& sun=game.sun;
    bool city=game.location==IndustrialCity;
    bool rays=!gradientOnly && game.air.waterfront && !game.sight.active && sun.hour<=19.2 && sun.night()<.5f;
    bool stencil=rays && stencilAvailable();
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    C3D_AlphaTest(true,GPU_GREATER,0);
    for (unsigned i=0;i<r.info.sprites;++i) {
        const auto& s=r.sprites[i];
        if (gradientOnly && s.type!=Sky) continue;
        if (s.type!=Sky && s.type!=Stars && s.type!=SkyLayer) continue;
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
            day.fog=mix(color(frame,hour,frame.h/2),color(frame,hour+1,frame.h/2),phase-hour);
            // The light manager interpolates CPU samples at hour and hour+1.
            // The GPU background instead samples the same strip at normalized
            // U with linear filtering and wrap, half a texel farther left.
            if (city && !game.air.flash) {
                solid(0xff000000);
                screenQuad(v);
                textured(fade);
                continue;
            }
            float sample=phase-.5f;
            if (sample<0) sample+=frame.w;
            unsigned u=unsigned(sample),next=(u+1==frame.w) ? 0 : u+1;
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
                Vec3 ln=mix(color(frame,u,row),color(frame,next,row),sample-u);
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
            if (!gradientOnly) skyClouds(game,v,fade,day.fog);
        } else if (s.type==Stars) {
            float strength=(r.rainy() ? 1 : s.dx+sun.night()*(1-s.dx))*(1-game.fade);
            if (strength<.002f) continue;
            C3D_TexBind(0,&starsTex);
            textured(rgb({strength,strength,strength}));
            C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE_MINUS_DST_COLOR,GPU_ONE,GPU_ONE,GPU_ZERO);
            float dx=roundf(game.drawAngle()*128+v.center.x*2.f),dy=roundf(v.center.y*2.f);
            if (game.sight.active && game.sight.blend>0) {
                starPanorama(v,game.sight.yaw,game.sight.pitch,game.sight.blend,dx,dy);
            } else {
                C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
                for (unsigned j=0;j<4;++j) {
                    float x=(j&1) ? 203 : -203,y=(j&2) ? 120 : -120;
                    vertex(v.point(x/v.pixels,-y/v.pixels,-36),(x+256+dx)/512,(y+128-dy)/256);
                }
                C3D_ImmDrawEnd();
            }
            normalBlend();
            C3D_TexBind(0,&atlas);
            textured(fade);
        } else if (s.type==SkyLayer) {
            if (city && game.air.flash) continue;
            if (rays && !stencil) sunbeams(game,v,fade,2-int(s.id));
            bool separate=r.info.flags&32;
            if (separate) C3D_TexBind(0,&extraSky);
            bool markSky=stencil || (game.machines.lightning>0 && stencilAvailable());
            if (markSky) {
                unsigned mark=1+3*s.id/r.sky.count;
                C3D_StencilTest(true,GPU_ALWAYS,mark<<6,192,192);
                C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
            }
            playerLight.sky(true);
            unsigned rows=0;
            if (s.id<3 && !game.sight.active && game.flow.screen==Screen::Play &&
                !game.flow.tileTurning() && !bench::reference())
                rows=meshes[1].skyEnd[s.id];
            skyLayer(game,v,s,frame,separate ? 512 : size,day.fog,clouds,rows);
            playerLight.sky(false);
            if (markSky) {
                C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
                C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
            }
            if (separate) C3D_TexBind(0,&atlas);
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

// Static and animated surfaces use the same ambient and night floor.
// The moving surface only needs one colour per facing, never new vertices.
struct SurfaceTint {
    u32 ambient,minimum;
    u32 shade(u32 diffuse,Vec3 normal) const {
        if (!ambient) return diffuse;
        float key=light::faceKey(normal);
        if (key>=1) return diffuse;
        u32 value=light::lerpRgb(ambient,minimum ? diffuse : 0xffffffffu,key);
        auto channel=[&](unsigned shift) {
            unsigned c=(value>>shift)&255,d=(diffuse>>shift)&255,low=(minimum>>shift)&255;
            return (minimum ? (c<low ? low : c) : (c*d+127)/255)<<shift;
        };
        return channel(0)|channel(8)|channel(16)|0xff000000u;
    }
};

#include "planes.inc"

void drawResidents(const View& v,const Game& game,Mesh& mesh,u32 color,SurfaceTint tint={}) {
    const auto& room=game.room();
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    for (unsigned i=0; i<room.info.sprites; ++i) {
        const auto& sprite=room.sprites[i];
        if (sprite.type!=Decoration && sprite.type!=Npc) continue;
        float time=(int(i)==game.speaker || game.act==Act::Delivery ? game.clock : game.elapsed)+.31f*i;
        if (sprite.type==Decoration) {
            drawPlane(v,game,sprite,time,mesh,color,tint);
            continue;
        }
        float opacity=game.npcOpacity(i);
        if (opacity<=0) continue;
        auto pose=game.pose(i);
        Vec3 p=pose.pos;
        if (sprite.owl()) time=game.owlState(sprite).age;
        if (game.delivering(sprite))
            time=game.mailAge-(game.mailAge>=game.insertAt ? game.insertAt : game.mailAge>=3 ? 3 : 0);
        // A non-looping action can hold its last frame, e.g. a closed shell.
        unsigned cel=sprite.patrol() && !game.delivering(sprite) ?
                     game.patrols[sprite.patrol()-1].cel(room,pose.clip) : room.atTime(pose.clip,time);
        const auto& a=room.frame(pose.clip,cel);
        float w=a.w/16.f,h=a.h/16.f;
        if (!v.perspective && (p.y>v.center.y+v.halfHeight || p.y+h<v.center.y-v.halfHeight ||
            fabsf(v.right(p))>v.halfWidth+w*.5f+.5f)) continue;
        v.align(p,w*.5f);
        if (opacity<1) {
            texturedOpacity(opacity,color);
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
        }
        billboard(v,room.info.atlas,a,p,w*.5f,pose.left,w,h);
        if (opacity<1) {
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
            textured(color);
        }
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

#include "appearance.inc"

terrain::Cache* filterFor(const View& v,const Game& game,const Mesh& mesh,unsigned side) {
    auto& cache=terrainCache[side];
    // Keep individual destructible batches in the mines, including during
    // partial rebuilds where the visible set changes between frames.
    if (game.location==AreaMineA || game.location==AreaMineWrap ||
        game.location==AreaMineBombPillar) return nullptr;
    if (!cache.indices || game.sight.active || mesh.quads<1024*6 || mesh.resident!=game.location ||
        v.perspective || !(v.mask&15) || (v.nx!=0 && v.nz!=0) ||
        game.flow.screen!=Screen::Play || bench::reference()) return nullptr;
    bool swap=v.nz==0;
    Vec3 p=game.assembling ? game.player.pos : game.hero();
    // ratio of maximum disparity to pixels per unit of depth. In this
    // projection the same slider multiplier appears in both factors.
    float reach=v.eye==0 ? 0.f : game.room().outside() ? 2.f/.23f : 2.f/.48f;
    terrain::Window window{game.location,v.mask,swap,swap ? v.center.z : v.center.x,
        v.center.y,swap ? p.x : p.z,v.halfWidth,v.halfHeight,reach};
    // The one-slope edge rejection assumes symmetric stereo.
    if (activeSamples==1 && v.frontGain==v.backGain && v.eye!=0 && v.pixels==24 && game.room().outside() &&
        !game.cinematic() && !game.summoned() && !game.ending.controls() &&
        game.player.grounded && game.player.speed==0 && fabsf(window.x)<128 &&
        fabsf(window.x*24-roundf(window.x*24))<.001f)
        window.slope=fabsf(v.eye)*v.frontGain;
    if (!side && game.room().bodyCount>=16)
        fixedWalls=terrain::restingWalls(game.room(),game.machines.poses);
    window.walls=fixedWalls;
#ifdef FEZ_DIAGNOSTICS
    if (!cache.valid || !cache.window.contains(window) || !cache.finished) terrainBuildMask|=1u<<side;
#endif
    auto base=cache.update(window,game.room(),mesh.vertices,1024,mesh.at(0));
    if (cache.used>base)
        GSPGPU_FlushDataCache(cache.indices+base*6,(cache.used-base)*6*sizeof(u16));
    return &cache;
}

void drawLitProp(const Mesh& mesh,const Room& room,const Batch& b,CubePose pose,float yaw,float opacity) {
    const auto& groups=mesh.prop[b.object==HatMesh];
    float c=cosf(yaw),s=sinf(yaw);
    auto* env=C3D_GetTexEnv(0);
    if (opacity<1) {
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT);
        C3D_AlphaTest(false,GPU_ALWAYS,0);
    }
    const u16* list=mesh.at(b.start);
    for (unsigned i=0;i<6;++i) {
        unsigned count=groups.start[i+1]-groups.start[i];
        if (!count) continue;
        Vec3 n=pose.rotate(PropFaces::normal(i));
        unsigned level=PropFaces::light(room.info,{n.x*c+n.z*s,n.y,n.z*c-n.x*s});
        // Each draw consumes the dirty flag. Mark the combiner again for this face.
        C3D_TexEnvColor(C3D_GetTexEnv(0),level*0x010101u|(unsigned(255*opacity)<<24));
        bench::geometry(count/3,1);
        C3D_DrawElements(GPU_TRIANGLES,count,C3D_UNSIGNED_SHORT,list+groups.start[i]);
    }
    textured();
}

// Only immutable bounds use the memo. Translating bodies use the same
// stereo frustum but their offsets are always read from the current pose.
struct GlassClip {
    C3D_Mtx matrix{};
    unsigned location=LocationCount;
    visibility::Frustum frustum;
    Vec3 eye{};
    bool settled=false;
    float width=0;
    uint8_t memo[terrain::Cache::MaxBatches]{};
    void prepare(const View& v,unsigned id,bool atEye) {
        if (id==location && settled==atEye && width==v.sharedWidth &&
            !memcmp(&matrix,&v.matrix,sizeof(matrix))) return;
        matrix=v.matrix;
        location=id;
        width=v.sharedWidth;
        eye=v.eyePosition;
        settled=atEye;
        frustum.set(matrix.r,width);
        memset(memo,0,sizeof(memo));
    }
    bool visible(const Batch& b,unsigned i) {
        if (i>=sizeof(memo)) return frustum.visible(b);
        if (!memo[i]) {
            bool hidden=settled && visibility::behindSolid(b,eye);
            memo[i]=!hidden && frustum.visible(b) ? 2 : 1;
        }
        return memo[i]==2;
    }
};
GlassClip glassClip;

// Interpolate the actual ambient and the fully lit texture with the
// world normal, then apply diffuse/night and the scene fade. State is
// unchanged for the articulated props, NPCs and all UI geometry.
struct TerrainLight {
    using Tint=SurfaceTint;
    C3D_TexEnv saved[5];
    unsigned count;
    bool enabled;
    explicit TerrainLight(Tint tint):count(tint.minimum ? 5 : 3) { begin(tint); }
    void begin(Tint tint) {
        enabled=tint.ambient!=0;
        if (!enabled) return;
        for (unsigned i=0;i<count;++i) saved[i]=*C3D_GetTexEnv(i);
        if (tint.minimum) {
            // At night, subtract and restore the ambient contribution
            // before sampling the texture. PICA saturates at zero.
            auto* e=C3D_GetTexEnv(0);
            C3D_TexEnvSrc(e,C3D_RGB,GPU_CONSTANT);
            C3D_TexEnvFunc(e,C3D_RGB,GPU_REPLACE);
            e=C3D_GetTexEnv(1);
            C3D_TexEnvColor(e,tint.ambient);
            C3D_TexEnvSrc(e,C3D_RGB,GPU_PREVIOUS,GPU_CONSTANT,GPU_PRIMARY_COLOR);
            C3D_TexEnvFunc(e,C3D_RGB,GPU_INTERPOLATE);
            for (unsigned i=2;i<4;++i) {
                e=C3D_GetTexEnv(i);
                C3D_TexEnvColor(e,tint.minimum);
                C3D_TexEnvSrc(e,C3D_RGB,GPU_PREVIOUS,GPU_CONSTANT);
                C3D_TexEnvFunc(e,C3D_RGB,i==2 ? GPU_SUBTRACT : GPU_ADD);
            }
            e=C3D_GetTexEnv(4);
            C3D_TexEnvSrc(e,C3D_RGB,GPU_PREVIOUS,GPU_TEXTURE0);
            C3D_TexEnvFunc(e,C3D_RGB,GPU_MODULATE);
            return;
        }
        C3D_TexEnvColor(C3D_GetTexEnv(0),tint.ambient);
        auto* e=C3D_GetTexEnv(1);
        C3D_TexEnvSrc(e,C3D_RGB,GPU_TEXTURE0,GPU_PREVIOUS,GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(e,C3D_RGB,GPU_INTERPOLATE);
        e=C3D_GetTexEnv(2);
        C3D_TexEnvColor(e,saved[0].color);
        C3D_TexEnvSrc(e,C3D_RGB,GPU_PREVIOUS,GPU_CONSTANT);
        C3D_TexEnvFunc(e,C3D_RGB,GPU_MODULATE);
    }
    // All quads in a movable batch have the same normal. Change only
    // the combiner constant while turning, leaving the shared VBO intact.
    void rotated(float key,const Header& h) const {
        auto* e=C3D_GetTexEnv(1);
        if (!enabled) {
            key=bounded(h.diffuse*(h.ambient+(1-h.ambient)*key));
            C3D_TexEnvSrc(e,C3D_RGB,GPU_PREVIOUS,GPU_CONSTANT);
            C3D_TexEnvFunc(e,C3D_RGB,GPU_MODULATE);
        } else if (count==5) {
            auto tint=light::lerpRgb(e->color,C3D_GetTexEnv(0)->color,key);
            C3D_TexEnvColor(e,tint);
            C3D_TexEnvSrc(e,C3D_RGB,GPU_CONSTANT);
            C3D_TexEnvFunc(e,C3D_RGB,GPU_REPLACE);
            return;
        } else {
            C3D_TexEnvSrc(e,C3D_RGB,GPU_TEXTURE0,GPU_PREVIOUS,GPU_CONSTANT);
        }
        C3D_TexEnvColor(e,rgb({key,key,key}));
    }
    void end() {
        if (!enabled) return;
        for (unsigned i=0;i<count;++i) *C3D_GetTexEnv(i)=saved[i];
        enabled=false;
    }
    ~TerrainLight() { end(); }
};

void drawBatches(const View& v, const Game& game, Mesh& mesh,bool ritual=false,terrain::Cache* cache=nullptr,
                 GlassClip* clip=nullptr,TerrainLight::Tint terrainTint={}) {
    TerrainLight sunlight(terrainTint);
    const auto& room=game.room();
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    const bool optimize=!bench::reference();
    const bool runs=optimize && !cache && !clip && !ritual && !v.perspective &&
        v.nx && v.nz && v.eye && room.outside() && room.info.batches>=128 &&
        room.info.batches<=terrain::Cache::MaxBatches;
    if (runs) turnRuns.prepare(v,room,mesh.quads);
    auto visible=[&](const Batch& b,unsigned i) {
        return clip ? clip->visible(b,i) : v.visible(b);
    };
    auto moved=[&](const Batch& b,Vec3 offset) {
        return clip ? clip->frustum.translated(b,offset) : v.visible(b,offset);
    };
    auto resting=[&](const Batch& b) {
        if (b.object<Dynamic || (b.mask&0x100)) return false;
        unsigned k=b.object-Dynamic;
        return visibility::restingWall(room.bodies[k],game.machines.poses[k]);
    };
    int page=-1;
    int stencil=-1;
    if (stencilAvailable()) C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
    for (unsigned i=0; i<room.info.batches; ++i) {
        const auto& b=room.batches[i];
        if (sunlight.enabled && b.start>=mesh.quads) sunlight.end();
        unsigned start=i;
        bool shared=runs && b.object==Static;
        if (shared) {
            i=turnRuns.last(start);
            if (turnRuns.hidden(start)) continue;
        }
        bool filtered=cache && i<cache->ready && cache->accepts(room,b);
        if (filtered) {
            i=cache->last(start);
            if (cache->ends[start]==cache->ends[i+1]) continue;
        }
        if (ritual!=(b.object==HatMesh || b.object==Hexahedron)) continue;
        if ((b.object>=HeartMesh && b.object<Dynamic) ||
            ((b.mask&0x100) && game.heart.phase==Game::Heart::Absent)) continue;
        bool door=b.object>0 && b.object<=room.info.portals;
        bool gate=door && room.doors[b.object-1].gate();
        if (door && !gate && game.unlocked(b.object-1)) continue;
        bool swinging=door && b.object==game.portal+1 && game.effect==Reward::OpeningDoor;
        if (swinging && game.effectTime>=2.25f) continue;
        float glow=0,glitch=-1;
        bool vanishing=false,rotated=false;
        if (b.object==Hexahedron) {
            if (game.hexOpacity()<=0) continue;
        } else if (b.object==HatMesh) {
            if (game.act!=Act::HatFall || game.glasses()) continue;
        } else if (b.object==LesserGate) {
            const auto& p=room.gateOrigin;
            if (!v.perspective && (fabsf(v.right(p))>v.halfWidth+4 || fabsf(p.y-v.center.y)>v.halfHeight+4)) continue;
        } else if (b.object>=Dynamic) {
            unsigned index=b.object-Dynamic;
            const auto& m=game.machines.poses[index];
            if (m.hidden) continue;
            const auto& body=room.bodies[index];
            rotated=m.angle.x || m.angle.z || (m.angle.y && (body.actor!=Bolt || b.start>=room.quadIndices));
            if (optimize && !filtered && !rotated && !moved(b,m.displacement)) continue;
            if (body.actor==LightningPlatform) {
                glow=game.machines.lightning;
                if (glow<=0) continue;
            }
            glitch=m.glitch;
            vanishing=body.actor==Bell || body.actor==Fork || body.actor==Qr ||
                      body.actor==ClockHand || body.actor==Monolith || body.actor==SuckBlock;
            if (game.machines.blockTime>0 && (body.actor==Box || body.actor==SinkBox)) {
                glitch=game.machines.blockTime-(game.location==AreaZuTetris ? 1 : 0);
                vanishing=true;
            }
        } else if (b.object==Windmill) {
            // The rotating blades leave the axis-aligned bounds of the
            // initial pose. Draw their full six-sided mesh at every angle.
        } else if (swinging) {
            // All faces of the hinged panel can become visible as it opens.
        } else if (gate || (b.object>=Moving && b.object<GoldMesh)) {
            if (!(b.mask&v.mask)) continue;
            if (optimize) {
                // Decals use only the depth bias below, even on gates.
                auto offset=gate ? ((b.mask&0x100) ? Vec3{} : game.gateOffset(b.object-1))
                                 : Vec3{0,v.snap(room.offsets[b.object-Moving+1]),0};
                if (!moved(b,offset)) continue;
            }
        } else if (!shared && !filtered && !visible(b,i)) continue;
        // Resting breakable tiles share the world matrix. Split the run as
        // soon as an individual tile moves, disappears or starts to glitch.
        bool wall=optimize && resting(b);
        unsigned count=b.count;
        if (shared) {
            const auto& last=room.batches[i];
            count=last.start+last.count-b.start;
        } else if (optimize && !filtered && (b.object==Static ||
            (b.object>=Dynamic && !rotated && glitch<0 && !glow && !game.ending.wash))) {
            while (i+1<room.info.batches) {
                const auto& next=room.batches[i+1];
                if (!visibility::adjacent(room.batches[i],next) ||
                    (wall ? !resting(next) : b.object!=next.object) ||
                    (b.start<mesh.quads && next.start>=mesh.quads)) break;
                if (b.object==Static) {
                    if (!visible(next,i+1)) {
                        if (!clip || i+2>=room.info.batches) break;
                        const auto& after=room.batches[i+2];
                        if (!visibility::bridgeClipped(next,after,mesh.quads) ||
                            !visible(after,i+2)) break;
                        count+=next.count+after.count;
                        i+=2;
                        continue;
                    }
                } else if (!moved(next,game.machines.poses[b.object-Dynamic].displacement)) break;
                count+=next.count;
                ++i;
            }
        }
        const u16* elements=mesh.at(b.start);
        if (filtered) {
            elements=cache->range(start,i,count,elements);
            if (!count) continue;
        }
        int flags=WorldSurface|((b.mask&0x200) ? NoSilhouette : 0);
        if (flags!=stencil && stencilAvailable()) {
            stencil=flags;
            C3D_StencilTest(true,GPU_ALWAYS,flags,WorldSurface|NoSilhouette,WorldSurface|NoSilhouette);
        }
        if (page!=int(b.page)) {
            // On Old 3DS the first indexed terrain draw after the background
            // can disappear, even with a frozen camera (LIGHTHOUSE_SPIN).
            // Order the two passes once per view, before the first live batch.
            if (page<0 && !ritual) GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_FLUSH,1);
            page=int(b.page);
            C3D_SetBufInfo(&mesh.buffers[page]);
        }
        // PICA maps -Z to depth. Bring coplanar paint toward the viewer
        // without changing screen X/Y. The shadows stay registered with the wall
        // even at grazing angles. Less than a trixel, including on D16.
        bool decal=(b.mask&0x100)!=0;
        bool statue=decal && game.location==Elders && game.skyFade()>0;
        if (wall) {
            // No pivot translation or rotation while the tiles are at rest.
        } else if (b.object>=Dynamic) {
            unsigned k=b.object-Dynamic;
            const auto& m=game.machines.poses[k];
            const auto& body=room.bodies[k];
            Vec3 p=body.pivot,d=m.displacement;
            if (body.actor==Bell) p.y+=3.5f;
            C3D_Mtx spin=v.matrix;
            Mtx_Translate(&spin,p.x+d.x,p.y+d.y,p.z+d.z,true);
            if (m.angle.y && (body.actor!=Bolt || b.start>=room.quadIndices))
                Mtx_RotateY(&spin,m.angle.y,true);
            if (m.angle.x) Mtx_RotateX(&spin,m.angle.x,true);
            if (m.angle.z) Mtx_RotateZ(&spin,m.angle.z,true);
            Mtx_Translate(&spin,-p.x,-p.y,-p.z,true);
            if (optimize && rotated && !v.perspective &&
                (!visibility::overlaps(b,spin.r[0]) || !visibility::overlaps(b,spin.r[1]))) continue;
            if (decal) spin.r[2].w-=1.f/8192;
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&spin);
        } else if (decal) {
            if (statue) {
                float fade=1-game.skyFade();
                if (!fade) continue;
                texturedOpacity(fade*fade*fade,0xffffff);
            }
            C3D_Mtx paint=v.matrix;
            if (b.object>=Moving && b.object<GoldMesh)
                Mtx_Translate(&paint,0,v.snap(room.offsets[b.object-Moving+1]),0,true);
            paint.r[2].w-=1.f/8192;
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&paint);
        } else if (swinging) {
            C3D_Mtx hinge=v.matrix;
            const auto& d=room.doors[game.portal];
            Vec3 axis=Room::unproject(d.side,d.center(),0,d.gateDepth());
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
            float orbit=0;
            CubePose pose=CubePose::receiver(game.ritual.rotation);
            if (game.act==Act::Beam) {
                float t=bounded((game.actTime-1)/3.5f);
                pose=pose.towards(CubePose::aligned(),sineEase(t));
            } else if (game.act>Act::Beam && game.act<=Act::Disappear) {
                if (game.act==Act::Matrix) {
                    orbit=game.ritual.orbit*float(2*M_PI);
                    Mtx_RotateY(&spin,orbit,true);
                }
                pose=CubePose::aligned();
            }
            orient(spin,pose);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&spin);
            drawLitProp(mesh,room,b,pose,orbit,game.hexOpacity());
            v.apply();
            continue;
        } else if (b.object==HatMesh) {
            C3D_Mtx spin=v.matrix;
            Vec3 p=game.hat();
            // The prop is drawn in front of the actor for depth testing.
            // Bring it onto his stereo plane before the LookUp cel takes over.
            v.parallax(smooth((p.y-game.player.pos.y-17.5f/16)/1.5f));
            Mtx_Translate(&spin,p.x,p.y,p.z,true);
            float yaw=20*(1-game.hatStep());
            Mtx_RotateY(&spin,yaw,true);
            // TINY_CHAPEAUAO occupies a corner of its unit art-object box.
            // Rotate the rendered portion about the centre of its bounds.
            Mtx_Translate(&spin,-.125f,.40625f,-.125f,true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&spin);
            drawLitProp(mesh,room,b,{0,0,0,1},yaw,1);
            v.stereo(true);
            v.apply();
            continue;
        }
        // Preserve the bomb's cutout and depth by tinting the textured mesh.
        bool flash=false;
        if (b.object>=Dynamic) {
            float fuse=game.machines.poses[b.object-Dynamic].fuse;
            flash=fuse>4 && fmodf(fuse*(fuse>5 ? 2 : 1),1.f)<.5f;
        }
        bool effect=sunlight.enabled && (glow>0 || glitch>=0);
        if (effect) sunlight.end();
        bool spinning=rotated && b.start<mesh.quads && !glow && glitch<0 &&
                      !playerLight.active && (sunlight.enabled || room.info.diffuse>0);
        C3D_TexEnv savedLight;
        if (spinning) {
            savedLight=*C3D_GetTexEnv(1);
            auto direction=light::rotateFace(b.mask,game.machines.poses[b.object-Dynamic].angle);
            sunlight.rotated(light::faceKey(direction),room.info);
        }
        C3D_TexEnv saved{};
        bool tint=glow>0;
        if (tint) {
            saved=*C3D_GetTexEnv(0);
            texturedOpacity(glow,0xeee4df);
        }
        auto draw=[&]() {
            bench::geometry(count/3,1);
            C3D_DrawElements(GPU_TRIANGLES,count,C3D_UNSIGNED_SHORT,elements);
        };
        // Filtered artwork carries authored alpha (sometimes below 1/2).
        // Keep the solid wall's depth and only blend the visible texels.
        if (b.mask&0x400) {
            C3D_AlphaTest(true,GPU_GREATER,0);
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
            draw();
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
            C3D_AlphaTest(true,GPU_GREATER,127);
        } else if (glitch>=0) drawAppearance(v,glitch,vanishing,b.object,mesh.texture(room),draw);
        else draw();
        if (decal && game.atWaterfall() && game.waterfall<0 && b.start<mesh.quads)
            sealCascade(room,mesh,b,room.batches[i]);
        if (flash) {
            auto* env=C3D_GetTexEnv(0);
            auto original=*env;
            textured(0xff0000ffu);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_CONSTANT);
            C3D_TexEnvFunc(env,C3D_RGB,GPU_REPLACE);
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0,GPU_CONSTANT);
            C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);
            C3D_TexEnvColor(env,0x800000ffu);
            C3D_AlphaTest(true,GPU_GREATER,63);
            C3D_DepthTest(true,GPU_EQUAL,GPU_WRITE_COLOR);
            draw();
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
            C3D_AlphaTest(true,GPU_GREATER,127);
            C3D_SetTexEnv(0,&original);
        }
        if (game.ending.wash>0 && b.object>=Dynamic &&
            room.bodies[b.object-Dynamic].actor==StargateRing) {
            saved=*C3D_GetTexEnv(0);
            solid(0xffffffu|(unsigned(game.ending.wash*255)<<24));
            C3D_DrawElements(GPU_TRIANGLES,b.count,C3D_UNSIGNED_SHORT,mesh.at(b.start));
            tint=true;
        }
        if (tint) {
            *C3D_GetTexEnv(0)=saved;
            C3D_AlphaTest(true,GPU_GREATER,127);
        }
        if (spinning) *C3D_GetTexEnv(1)=savedLight;
        if (effect) sunlight.begin(terrainTint);
        if (statue) textured();
        if (!wall && (b.object || decal)) v.apply();
    }
    if (stencil>=0) {
        C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
        C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
    }
}

// Flat effects use world-space quads and the same depth mapping as the mesh.
constexpr unsigned quad[]={0,1,2,2,1,3};
template<class Emit> void forRect(const View& v,Vec3 p,float w,float h,Emit emit) {
    for (unsigned i: quad) {
        float s=(i&1 ? .5f : -.5f)*w;
        emit(Vec3{p.x+s*v.nz,p.y+(i&2 ? .5f : -.5f)*h,p.z-s*v.nx});
    }
}

void rect(const View& v,Vec3 p,float w,float h) {
    forRect(v,p,w,h,[](Vec3 q){ vertex(q); });
}

void contactShadow(const View& v,const Game& game,unsigned side) {
    const auto& p=game.player;
    if (game.summoned() || game.presenting() || game.turning() || game.fade>=1 ||
        p.climbing>=0 || p.swimming() || p.sinking) return;
    const auto& r=game.room();
    auto plane=r.collision(p.background);
    float sign=p.background ? -1.f : 1.f;
    static float y;
    const float along=sign*r.across(p.pos),depth=sign*r.depth(p.pos);
#ifdef FEZ_DIAGNOSTICS
    if (bench::reference()) y=shadow::brute(plane,along,p.pos.y,depth);
    else
#endif
    if (!side) y=shadow::floor(plane,along,p.pos.y,depth);
    float height=p.pos.y-y;
    if (height>=4) return;
    float opacity=bounded(1-height*.25f)*(1-game.fade);
    Vec3 pos=game.hero();
    v.align(pos,0);
    pos.y=v.snap(y)-.03125f;
    v.stereo(false);
    if (game.effect==Reward::Chest || p.background || game.act==Act::DotSpiral ||
        game.act==Act::DotTour || game.act==Act::DotPan) C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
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
    auto model=[&](unsigned tag,Vec3 p,float angle,float roll=0,
                     const Game::Appearance* effect=nullptr,unsigned seed=0) {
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
        auto draw=[&]() { C3D_DrawElements(GPU_TRIANGLES,part->count,C3D_UNSIGNED_SHORT,mesh.at(part->start)); };
        if (effect) drawAppearance(v,effect->age,!effect->incoming(),seed,mesh.texture(room),draw);
        else draw();
        v.apply();
    };
    float time=game.clock;
    if (room.outside()) shadowReceiver(true);
    for (unsigned i=0;i<room.info.items;++i) {
        const auto& item=room.items[i];
        const auto& show=game.puzzle.exhibits[i];
        bool spawning=show.active() && show.phase!=Game::Appearance::Replace;
        if ((!game.available(i) && !spawning) ||
            (!item.looseGold() && item.kind!=AntiCube && item.kind!=SmallKey)) continue;
        if (!game.turning() && item.looseGold() && !(item.side&(1u<<room.side))) continue;
        Vec3 p=spawning ? ((game.puzzle.moved&(1u<<i)) ? game.puzzle.positions[i] : room.itemPos(i))
                        : game.floatingItem(i);
        if (!v.perspective && (fabsf(v.right(p))>v.halfWidth+1 || fabsf(p.y-v.center.y)>v.halfHeight+1)) continue;
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        textured(color);
        if (item.kind==AntiCube || item.kind==WholeCube || item.kind==SmallKey) {
            model(item.kind==WholeCube ? CubeMesh : item.kind==SmallKey ? KeyMesh : AntiMesh,
                  p,spawning ? 0 : 2*game.collector.time,0,spawning ? &show : nullptr,i);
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
        if (s>.5f && item.actor()!=TreasureMap && !item.artifact()) {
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
    // Rasterized at the final LCD size. Only the curls move.
    auto strip=[&](int x,int top,int width,int height,int u,int t) {
        uiStrip(v,x,top,width,height,u,t,width,height);
    };
    strip(202-half-20,y-4,20,body+4,0,0);
    if (half) strip(202-half,y,2*half,body,20,4);
    strip(202+half,y,16,body+4,bubble.w-16,4);
    if (tip.ink()>0) {
        texturedOpacity(tip.ink());
        // The text stays at its final scale. Reveal only the ink between
        // the curls while the parchment is still moving.
        int width=2*half+28;
        strip(200-width/2,y,width,body,(bubble.w-width)/2,128);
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
    const int w=bubble.w,h=bubble.h;
    if (line->group==Letter) {
        float amount=game.letter.opacity();
        fadeQuad(v,0,.4f*amount);
        texturedOpacity(amount);
        // Keep the original letter and prompt aligned on the left of the top LCD.
        constexpr int letterLeft=96;
        int paperTop=bubble.large ? 36 : 62;
        uiStrip(v,letterLeft,paperTop,w,h,0,0,bubble.w,bubble.h);
        if (game.letter.age>2) {
            texturedOpacity(amount*bounded(game.letter.age-2));
            int width=bubble.assistWidth;
            uiStrip(v,letterLeft,paperTop-(bubble.large ? 24 : 18),width,16,192,0,width,16);
        }
        return;
    }
    auto clamp=[](int x,int low,int high) { return x<low ? low : x>high ? high : x; };
    int left,top,prompt;
    texturedOpacity(game.pageTime*5);
    if (line->below()) {
        Vec3 cube=game.gem();
        left=clamp(200+int(roundf(v.right(cube)*v.pixels))+int(3.2f*v.pixels),6,394-w);
        top=clamp(120-int(roundf((cube.y-v.center.y)*v.pixels))-h+6,5,226-h);
        uiStrip(v,left,top,w,h,0,0,bubble.w,bubble.h);
        prompt=top+h-4;
    } else {
        Vec3 anchor=game.hero();
        float height=Player::Height;
        if (game.speaker>=0) {
            auto pose=game.pose(game.speaker);
            anchor=pose.pos;
            height=game.room().frame(pose.clip,0).h/16.f;
        } else if (dotSpeech(line->group)) {
            anchor=game.dot();
            height=.75f;
        }
        // Follow the projected head throughout camera moves. Clamp the box
        // separately so its pointer still tracks a speaker near either edge.
        int x=200+int(roundf(v.right(anchor)*v.pixels));
        int feet=120-int(roundf((anchor.y-v.center.y)*v.pixels));
        int head=feet-int(roundf(height*v.pixels))-3;
        bool map=line->group==MapHelp;
        bool flip=!map && head-h<5 && feet+3+h<=235;
        left=map ? 200-w/2 : clamp(x-w/2,6,394-w);
        top=map ? 8 : clamp(flip ? feet+3 : head-h,5,235-h);
        int tail=map ? w/2 : clamp(x-left,8,w-8);
        uiStrip(v,left,top+(flip ? 4 : 0),w,h-4,0,0,bubble.w,bubble.h-4);
        uiStrip(v,left+tail-3,top+(flip ? 0 : h-4),4,4,
                bubble.w/2-3,flip ? bubble.h : bubble.h-4,4,flip ? -4 : 4);
        prompt=top+h-8;
    }
    if (game.pageTime>game.promptAt) {
        texturedOpacity(5*(game.pageTime-game.promptAt));
        uiStrip(v,left+w-6,prompt,8,8,448,0,8,8);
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

void drawMenuCursor(const View& v,const MenuBox& box) {
    if (!box.present()) return;
    solid(0xffffffff);
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    auto strip=[&](float x,float y,float w,float h) {
        for (auto k:quad) vertex(lcd(v,x+(k&1 ? w : 0),y+(k&2 ? h : 0)));
    };
    strip(box.x,box.y,box.w,1);
    strip(box.x,box.y+box.h-1,box.w,1);
    strip(box.x,box.y+1,1,box.h-2);
    strip(box.x+box.w-1,box.y+1,1,box.h-2);
    C3D_ImmDrawEnd();
}

void drawTitle(const View& v,const Flow& f);

void frontEnd(const View& v,const Flow& f) {
    using S=Screen;
    auto s=f.screen;
    float t=f.time;
    v.stereo(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    if (s==S::Fez || s==S::Stars || s==S::Flight) {
        drawTitle(v,f);
        return;
    }
    if (f.paused) fadeQuad(v,0,.78f);
    else if (s<=S::SaveNotice) fadeQuad(v,0xffffff,1);
    else backdrop(v,f.elapsed,2);
    if (s==S::Polytron || s==S::Trixel) {
        C3D_TexBind(0,&menuStars);
        textured();
        uiStrip(v,0,0,400,240,0,0,400,240);
    }
    C3D_TexBind(0,&speechTex);
    textured();
    C3D_AlphaTest(true,GPU_GREATER,0);
    if (s!=S::White && s!=S::Exit) {
        if (s==S::Polytron || s==S::Trixel) {
            float in=bounded(2*t-.5f),out=bounded(2*(t-2));
            float remaining=1-bounded(4*(t-1.5f));
            float opacity=s==S::Polytron ? 1-remaining*remaining : in*in*(1-out*out);
            auto* env=C3D_GetTexEnv(0);
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0,GPU_CONSTANT);
            C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);
            C3D_TexEnvColor(env,0xffffff|(unsigned(255*opacity)<<24));
            C3D_AlphaTest(true,GPU_GREATER,0);
        }
        uiStrip(v,0,0,400,240,0,0,400,240);
    }
    if (s==S::Polytron) fadeQuad(v,0xffffff,(t-3)*4);
    if (s==S::Trapdoor) fadeQuad(v,0xffffff,fmaxf(1-8*t,(t-1.625f)*4));
    if (s==S::SaveNotice) {
        saveIndicator(v,0,2.5f,t*3,1);
        fadeQuad(v,0xffffff,fmaxf(1-8*t,(t-3)*4));
    }
    if (f.menu()) drawMenuCursor(v,menuSelector.rect);
}

void reboot(const View& v, const Game& game, const Room& room) {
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
#include "title_draw.inc"
#include "dot.inc"
#include "treasure.inc"
#include "liquid.inc"
#include "vistas.inc"
#include "clouds.inc"
#include "portals.inc"
#include "lesser.inc"
#include "starfield.inc"
#include "environment.inc"
#include "finale_draw.inc"
#include "heart_draw.inc"
#include "endfilm_draw.inc"
#include "first_person.inc"
#include "horizontal_draw.inc"
#include "quantum_draw.inc"
#include "holes_draw.inc"
#include "telescope_draw.inc"
#include "rain_draw.inc"

void drawLayers(const Game& game,const View& ui,float inspect,unsigned side,float depth) {
    bool first=game.sight.active && game.sight.blend>0;
    View v=first ? throughGlasses(ui,game,depth) : ui;
    const Room& room=game.displayRoom();
    Mesh& mesh=meshes[room.info.atlas==1024];
    bool white=game.flow.screen==Screen::Fez || game.flow.screen==Screen::Stars ||
               (game.flow.screen==Screen::Play && game.ending.stage==Finale::LastVillage &&
                game.ending.film==Finale::Splash);
    // The drum set is hidden while the violet field fades to black.
    // Clear in LCD space to avoid quantising the edges at extreme zoom.
    if (game.ending.stage==Finale::LastVillage && game.ending.film==Finale::DrumZoom &&
        game.ending.time<.75f && !game.flow.paused) {
        u32 c=FilmMesh::fade(FilmMesh::violet,1-game.ending.time/.75f);
        C3D_RenderTargetClear(screen[side],C3D_CLEAR_ALL,__builtin_bswap32(c),0);
        C3D_FrameDrawOn(screen[side]);
        return;
    }
    C3D_RenderTargetClear(screen[side],C3D_CLEAR_ALL,white ? 0xFFFFFFFF : 0x000000FF,0);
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
        reboot(v,game,room);
        return;
    }
    if (game.ending.rebuild() && endProjection.held && sceneImage.views) {
        v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        sceneImage.blend(v,side,false,1);
        return;
    }
    if (endProjection.standalone(game.ending)) {
        endProjection.draw(v,game,side);
        return;
    }
    endProjection.begin();
    if (game.overlay!=Overlay::None) {
        navigation(v,game,depth,side);
        return;
    }
    Daylight day;
    bench::split(bench::Setup);
    if (room.outside()) {
        if (first) { ui.apply(); ui.stereo(true); }
        playerLight.begin(ui,v,game,side);
        day=drawSky(ui,game,color);
        distantViews.draw(v,ui,game,day,mesh,color);
        if (game.faraway.landscape()) {
            playerLight.end(v);
            return;
        }
        if (first) { ui.apply(); ui.stereo(true); }
        if (game.air.waterfront) sunbeams(game,ui,color,stencilAvailable() ? -1 : 3);
        if (game.machines.lightning>0) lightningSky(ui,game,mesh);
        if (first) { v.apply(); v.stereo(true); }
        if (game.location==Elders) templeSky.draw(v,game,side);
        // Keep the rays behind the kit, the player and the platform.
        if (game.location==AreaDrum) endProjection.drum(v,game,mesh);
        if (game.act==Act::Warp && game.actTime>12) {
            v.stereo(false);
            fadeQuad(v,0,(game.actTime-12)/2.75f);
            v.stereo(true);
        }
        if (day.night>0) {
            Vec3 light=mix({1,1,1},day.fog,.4f*day.night);
            color=rgb(mix({0,0,0},light,1-game.fade));
        }
        // INDUS_CITY already has its authored diffuse and face key.
        // The flickering grid only changes the sky and sprite illumination.
        textured(color);
        if (!side) stereoQueue.submitPrefix(CommandFlags);
        // The left sky already ends its own command list. Give the right
        // eye the same pass boundary before its first indexed terrain draw.
        // Keep it queued with the right clear until the shared depth surface
        // is free. Never start or wait for another queue here.
        else if (stereoQueue.running) C3D_FrameSplit(CommandFlags);
        bench::split(bench::Sky);
        if (room.info.location==AreaQuantum) drawQuantum(v,game,mesh,side);
        auto* clip=first && !room.loops() && !bench::reference() ? &glassClip : nullptr;
        if (clip && !side) clip->prepare(v,game.location,game.sight.blend==1.f);
        if (first && playerLight.active) playerLight.bind(playerLight.uv,playerLight.projected);
        playerLight.terrain(room,color);
        TerrainLight::Tint tint{};
        if (day.apply && skyShadows.directional && !playerLight.active) {
            const auto& layer=skyShadows.layers[game.location];
            Vec3 a=light::ambient(room.info.ambient,day.fog,day.night,layer.foliage);
            tint.ambient=rgb(a);
            if (skyShadows.enabled && !layer.foliage && day.night>0) {
                Vec3 d=mix({1,1,1},day.fog,.4f*day.night);
                float f=1-game.fade;
                tint.ambient=rgb({f*a.x*d.x,f*a.y*d.y,f*a.z*d.z});
                tint.minimum=rgb({f*a.x,f*a.y,f*a.z});
            }
        }
        drawBatches(v,game,mesh,false,filterFor(v,game,mesh,side),clip,tint);
        // A left-eye terrain list reads immutable room geometry or
        // indices private to that eye. Start it while the CPU prepares
        // the rift outlines, residents and the rest of the scene.
        if (!side && (first || game.holes.enabled)) stereoQueue.submitPrefix(CommandFlags);
        if (first) horizontalFaces.draw(v,game,mesh,!side || room.loops());
        bench::split(bench::Terrain);
        shadowReceiver(true);
        drawResidents(v,game,mesh,color,tint);
        shadowReceiver(false);
        playerLight.end(v);
        if (game.summoned() && game.location==Elders) {
            radiance(v,game);
            drawBatches(v,game,mesh,true);
            fragments(v,game,mesh);
            spinRays(v,game);
        }
    } else {
        if (first) { v.apply(); v.stereo(true); }
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        drawBatches(v,game,mesh,false,filterFor(v,game,mesh,side));
        C3D_SetBufInfo(&mesh.buffers[0]);
        for (unsigned i=0; i<room.info.walls; ++i) {
            Wall w=room.walls[i];
            const auto* indices=mesh.at(room.info.indices+6*i);
            if (!(first ? w.faces(mesh.vertices,indices,v.eyePosition) : w.nx*v.nx+w.nz*v.nz>0))
                continue;
            const bool horizontal=w.nx==0 && w.nz==0;
            if (horizontal) {
                // Floor decals can be coplanar with hundreds of trile
                // triangles. Bias only clip Z so the texels stay put.
                C3D_Mtx raised=v.matrix;
                raised.r[2].w-=1.f/1024;
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&raised);
            }
            C3D_DrawElements(GPU_TRIANGLES,6,C3D_UNSIGNED_SHORT,indices);
            if (horizontal) v.apply();
        }
    }
    if (!room.outside()) {
        bench::split(bench::Terrain);
        drawResidents(v,game,mesh,color);
    }
    bench::split(bench::Residents);
    drawEnvironment(v,game,mesh);
    if (room.loops() && (first || v.center.y-v.halfHeight<0 ||
                         v.center.y+v.halfHeight>=room.info.height)) {
        // Draw the same triles and planes in the adjacent vertical span.
        // The player, UI and rewards under presentation have only one copy.
        View loop=v;
        float offset=game.player.pos.y<room.info.height*.5f ? -room.info.height : room.info.height;
        loop.center.y-=offset;
        Mtx_Translate(&loop.matrix,0,offset,0,true);
        loop.apply();
        C3D_TexBind(0,&mesh.texture(room));
        textured(color);
        drawBatches(loop,game,mesh);
        if (first) { loop.eyePosition.y-=offset; horizontalFaces.draw(loop,game,mesh,true); }
        drawResidents(loop,game,mesh,color);
        drawEnvironment(loop,game,mesh);
        if (!game.presenting() && room.info.items) drawFinds(loop,game,mesh,color);
        v.apply();
        v.stereo(true);
        C3D_TexBind(0,&mesh.texture(room));
    }
    bench::split(bench::Environment);
    if (game.holes.enabled) rifts.draw(v,ui,game,mesh,day.fog,side);
    if (room.hubGate()) gateRenderer.draw(v,game);
    drawGateLights(v,game,mesh);
    if (room.info.items || game.effect!=Reward::None) drawFinds(v,game,mesh,color);
    if (game.ending.stage==Finale::LastVillage) {
        if (game.ending.film==Finale::Pixelizer) {
            UnlitPass pass;
            v.stereo(false);
            C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
            fadeQuad(v,FilmMesh::violet,powf(sinf(bounded(game.ending.time/57)*float(M_PI/2)),4));
            v.stereo(true);
        }
    }
    bench::split(bench::Collectibles);
    bool intoGrid=game.ending.stage==Finale::LastVillage && game.ending.film==Finale::Pixelizer &&
                  game.ending.time>=54;
    if (game.act!=Act::Delivery && !game.warp.hidden() && game.ending.stage!=Finale::Exhibit && !intoGrid) {
        if (!first) contactShadow(v,game,side);
        bench::split(bench::Contact);
        if (game.location==IndustrialCity && !game.air.flash) {
            float hero=.68f*(1-game.fade);
            drawGomez(v,game,rgb({hero,hero,hero}));
        } else drawGomez(v,game,color);
    }
    bench::split(bench::PlayerSprite);
    if (first) ui.apply();
    skyShadows.draw(ui,game,day);
    if (first) v.apply();
    bench::split(bench::Shadows);
    drawLiquid(v,game,day,side);
    bench::split(bench::Liquid);
    if (room.rainy()) rainfall.draw(v,ui,game,mesh,side);
    if (first) ui.apply();
    bench::split(bench::Rain);
    colorGrade(ui,day,1-game.fade);
    bench::split(bench::Grade);
    if (first) { v.apply(); v.stereo(true); }
    drawBeams(v,game,mesh);
    if (room.hasGate()) drawGateFx(v,game);
    drawPrizes(v,game,side);
    bench::split(bench::Prizes);
    drawFinale(v,game,mesh);
    if (game.location==AreaTempleOfLove) loveTemple.draw(v,game,mesh,side,day);
    if (game.ending.stage==Finale::LastVillage &&
        (game.ending.film==Finale::ZoomOut || game.ending.film==Finale::Pixelizer)) {
        endProjection.draw(v,game,side);
        return;
    }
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
        drawDot(v,game,game.dot(),d.spin,d.scale,nullptr,nullptr,1,(d.yaw-game.drawAngle())*float(M_PI/2));
    }
    else if (game.preview.visible() && inspect==0) {
        const auto& d=game.preview;
        // The spinning silhouette and the destination image move as one.
        // Match Dot's interpolated camera, cancelling the LCD rounding
        // applied to the terrain. Otherwise the two independent motions can
        // put the image a pixel ahead for one frame as the camera settles.
        Vec3 center=d.center;
        if (!first && !game.cinematic()) {
            center.x+=v.snap(game.camera.x)-game.camera.x;
            center.y+=v.snap(game.camera.y)-game.camera.y;
            center.z+=v.snap(game.camera.z)-game.camera.z;
        }
        drawDot(v,game,center,d.time,d.scale,d.node<0 ? nullptr : &game.story.nodes[d.node],
                d.node==-2 ? &room : nullptr);
    }
    if (first) {
        v=ui;
        v.apply();
        v.stereo(true);
    }
    // The full-screen fade covers the glitch layer during the explosion.
    if (game.summoned()) faults(v,game);
    const float flash=game.flash();
    if (flash>0) {
        v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        if (game.act==Act::Matrix) {
            C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
            fadeQuad(v,0xffffffu,.6f*flash);
            normalBlend();
        } else fadeQuad(v,0xffffffu,flash);
    }
    if (game.puzzle.flash>0) {
        v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        fadeQuad(v,0xffffffu,bounded(game.puzzle.flash/.4f));
        v.stereo(true);
    }
    float death=game.deathFade();
    if (game.warp.white>0 || game.warp.black>0 || game.pipe.black>0 || death>0) {
        v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        fadeQuad(v,0xffffffu,game.warp.white);
        fadeQuad(v,0,fmaxf(death,fmaxf(game.warp.black,game.pipe.black)));
    }
    float village=game.ending.villageFade();
    if (village>0 && game.flow.screen==Screen::Play) {
        v.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        normalBlend();
        fadeQuad(v,0,village);
    }
    if (game.flow.paused) frontEnd(v,game.flow);
    else if (game.scope.visible()) drawTelescope(ui,game,side);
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

void drawEye(const Game& game,float inspect,unsigned side,float depth,bool native) {
    const auto* target=game.faraway.active() && game.phase==Leaving ?
                       distantViews.page.forSide(game.room().doors[game.portal].side) : nullptr;
    View v=viewFor(game,inspect,depth,target);
    if (native) {
        v.frontGain=game.flow.store.frontDepth/float(Store::MaxDepth);
        v.backGain=game.flow.store.backDepth/float(Store::MaxDepth);
    }
    drawLayers(game,v,inspect,side,depth);
    if (game.faraway.active()) distantViews.dissolve(v,side,game.faraway);
    bench::split(bench::Effects);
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
            maxSamples=activeSamples=scale*scale;
            u32 flags=displayTransfer|GX_TRANSFER_SCALING(scale==2 ? GX_TRANSFER_SCALE_XY : GX_TRANSFER_SCALE_NO);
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
    startup::Bundle bundle;
    if (storage::bundled() && !bundle.open(sceneReader.open(FEZ_DATA_DIRECTORY "/boot.bin"),lights))
        return "boot.bin";
    storage::loading(11);
    auto bytes=uintptr_t(_binary_room_shbin_end)-uintptr_t(_binary_room_shbin_start);
    shader=DVLB_ParseFile(_binary_room_shbin_start,bytes);
    if (!shader || R_FAILED(shaderProgramInit(&program)) ||
        R_FAILED(shaderProgramSetVsh(&program,&shader->DVLE[0]))) return "shader";
    if (!horizontalFaces.init()) return "horizontal shader";
    C3D_BindProgram(&program);
    matrixLoc=shaderInstanceGetUniformLocation(program.vertexShader,"transform");
    eyeLoc=shaderInstanceGetUniformLocation(program.vertexShader,"eye");
    eyeScaleLoc=shaderInstanceGetUniformLocation(program.vertexShader,"eyeScale");
    starScaleLoc=shaderInstanceGetUniformLocation(program.vertexShader,"starScale");
    vertexEffectLoc=shaderInstanceGetUniformLocation(program.vertexShader,"vertexEffect");
    orthoEyeLoc=shaderInstanceGetUniformLocation(program.vertexShader,"orthoEye");
    splitGainLoc=shaderInstanceGetUniformLocation(program.vertexShader,"splitGain");
    dollyLoc=shaderInstanceGetUniformLocation(program.vertexShader,"dolly");
    shardModeLoc=shaderInstanceGetUniformLocation(program.vertexShader,"litShards");
    faceLightLoc=shaderInstanceGetUniformLocation(program.vertexShader,"faceLight");
    if (faceLightLoc<0 || shardModeLoc<0x68 || shardModeLoc>=0x78) return "shard lighting";
    C3D_BoolUnifSet(GPU_VERTEX_SHADER,shardModeLoc,false);
    // citro3d expects DVLE register IDs, including the base for booleans.
    if (matrixLoc<0 || eyeScaleLoc<0 || eyeLoc<0 || starScaleLoc<0 || orthoEyeLoc<0x68 || orthoEyeLoc>=0x78 ||
        splitGainLoc<0x68 || splitGainLoc>=0x78 || dollyLoc<0x68 || dollyLoc>=0x78 ||
        vertexEffectLoc<0x68 || vertexEffectLoc>=0x78) return "projection";
    C3D_BoolUnifSet(GPU_VERTEX_SHADER,vertexEffectLoc,false);
    if (!playerLight.init()) return "player light";
    auto* a=C3D_GetAttrInfo();
    AttrInfo_Init(a);
    AttrInfo_AddLoader(a,0,GPU_SHORT,4);
    AttrInfo_AddLoader(a,1,GPU_SHORT,2);
    AttrInfo_AddLoader(a,2,GPU_UNSIGNED_BYTE,4);
    for (unsigned i=0;i<LocationCount;++i) {
        if (storage::bundled()) {
            if (!bundle.read(i,game.levels[i])) return "boot.bin";
        } else {
            FILE* file=openScene(i);
            if (!file) return sceneFiles[i];
            bool valid=game.levels[i].read(file) && game.levels[i].info.location==i;
            fclose(file);
            if (!valid) return sceneFiles[i];
        }
        storage::loading(11+63*(i+1)/LocationCount);
    }
    if (!meshes[0].reserve(game,false) || !meshes[1].reserve(game,true)) return "scene memory";
    for (auto& level:game.levels) if (level.info.flags&32) {
        if (!C3D_TexInit(&extraSky,512,512,GPU_RGBA8)) return "sky layers";
        C3D_TexSetFilter(&extraSky,GPU_NEAREST,GPU_NEAREST);
        C3D_TexSetWrap(&extraSky,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        break;
    }

    if (!C3D_TexInit(&cascadeTexture,128,128,GPU_RGBA8)) return "waterfall";
    C3D_TexSetFilter(&cascadeTexture,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&cascadeTexture,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    activeCascade=nullptr;
    if (!game.linked()) return "unlinked door volumes";
    if (!skyShadows.open()) return "shadows.bin";
    storage::loading(76);
    if (!navResources.load()) return "navigation.bin";
    storage::loading(83);
    if (!C3D_TexInit(&speechTex,512,256,GPU_RGBA8)) return "speech texture";
    if (!C3D_TexInit(&playerTex,64,64,GPU_RGBA8)) return "Gomez";
    C3D_TexSetFilter(&playerTex,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&playerTex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    // The 4 by 4 dust mask has one bright texel and a quarter-strength
    // horizontal and vertical neighbour. Use the corner of one PICA tile.
    if (!C3D_TexInit(&dustTex,8,8,GPU_L8)) return "beam dust";
    C3D_TexSetFilter(&dustTex,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&dustTex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    for (int y=0;y<8;++y) for (int x=0;x<8;++x) {
        int d=abs(x-2)+abs(y-1);
        static_cast<u8*>(dustTex.data)[Canvas::offset(x,y)]=!d ? 255 : d==1 ? 64 : 0;
    }
    C3D_TexFlush(&dustTex);
    if (!C3D_TexInit(&starsTex,512,256,GPU_RGBA8) ||
        !fileRead(FEZ_DATA_DIRECTORY "/stars.bin",starsTex.data,starsTex.size)) return "stars texture";
    C3D_TexSetFilter(&starsTex,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&starsTex,GPU_REPEAT,GPU_REPEAT);
    C3D_TexFlush(&starsTex);
    storage::loading(85);
    if (!C3D_TexInit(&glitchTex,512,512,GPU_RGBA8) ||
        !fileRead(FEZ_DATA_DIRECTORY "/glitch.bin",glitchTex.data,glitchTex.size)) return "glitch texture";
    C3D_TexSetFilter(&glitchTex,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&glitchTex,GPU_REPEAT,GPU_REPEAT);
    C3D_TexFlush(&glitchTex);
    storage::loading(88);
    if (!C3D_TexInit(&holeStars,64,64,GPU_RGBA8) ||
        !fileRead(FEZ_DATA_DIRECTORY "/hole-stars.bin",holeStars.data,holeStars.size)) return "hole stars";
    C3D_TexSetFilter(&holeStars,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&holeStars,GPU_REPEAT,GPU_REPEAT);
    C3D_TexFlush(&holeStars);
    if (!C3D_TexInit(&holeRips,64,64,GPU_RGBA8) ||
        !fileRead(FEZ_DATA_DIRECTORY "/hole-rips.bin",holeRips.data,holeRips.size)) return "hole fringe";
    C3D_TexSetFilter(&holeRips,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&holeRips,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    C3D_TexFlush(&holeRips);
    rifts.measure(static_cast<const u32*>(holeRips.data));
    if (!sceneImage.init()) return "screen capture textures";
    if (!C3D_TexInit(&menuStars,512,256,GPU_RGBA8)) return "menu star field";
    if (!endProjection.start()) return "noise.bin";
    storage::loading(91);
    if (!gateRenderer.start()) return "portals.bin";
    C3D_TexSetFilter(&menuStars,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&menuStars,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    C3D_TexSetFilter(&speechTex,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&speechTex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    C3D_TexEnvInit(C3D_GetTexEnv(0));
    C3D_CullFace(GPU_CULL_NONE);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ONE,GPU_ZERO);
    // Keep the eye-specific index lists intact while looking around.
    // The two stereo masks can expose different sides of a wall. Never
    // edit the left list while the GPU might still be reading it.
    constexpr size_t lists=2*terrain::Cache::Bytes;
    static_assert(sizeof(horizontal::Data)>=lists && lists%64==0);
    auto* base=static_cast<u16*>(linearAlloc(sizeof(horizontal::Data)+lists));
    horizontalFaces.shared=!base;
    // Retain the previous memory floor when the full pool cannot fit.
    if (!base) base=static_cast<u16*>(linearAlloc(sizeof(horizontal::Data)));
    if (!base) return "view memory";
    terrainCache[0].indices=base;
    terrainCache[1].indices=base+terrain::Cache::Quads*6;
    horizontalFaces.memory=reinterpret_cast<horizontal::Data*>(
        base+(horizontalFaces.shared ? 0 : lists/sizeof(u16)));
    waves.init();
    if (!distantViews.start(endProjection.noise)) return "vistas.bin";
    game.hasLandscapes=storage::bundled();
    game.reset();
    storage::loading(94);
    return nullptr;
}

#ifdef FEZ_DIAGNOSTICS
namespace {
struct ViewTiming {
    unsigned samples, cpuUs, gpuUs, captureUs, terrainWork;
};
ViewTiming viewHistory[ViewReturnFrames];
unsigned viewCount=0;
float captureMs=0;
}

void recordViewTiming(unsigned frame,uint64_t readbackTicks) {
    // The displayed image, CPU/GPU timings and previous capture cost
    // all describe the preceding submission. Log in RAM until the end.
    if (frame<ViewReturnFrames) {
        viewHistory[frame]={screenSamples(),unsigned(previousCPU*1000+.5f),
                            unsigned(C3D_GetDrawingTime()*1000+.5f),unsigned(captureMs*1000+.5f),
                            terrainBuildMask};
        viewCount=frame+1;
    }
    captureMs=float(readbackTicks)*(1000.f/SYSCLOCK_ARM11);
}

void resetProbeViews() {
    // Test Lab can run several jobs in the same process. Keep the
    // allocations but never carry view costs or counts across jobs.
    sampleBudget.reset();
    previousCPU=captureMs=0;
    viewCount=terrainBuildMask=0;
    for (auto& c:terrainCache) c.valid=false;
    glassClip.location=LocationCount;
    auto& h=horizontalFaces;
    h.location=LocationCount;
    h.available=h.retained=h.useMesh=false;
    h.merged=h.mergedPeak=h.mergedCalls=h.reuses=0;
    h.loads=h.frames=h.peak=h.calls=h.clipped=0;
    stereoQueue.frames=0;
    titleRenderer.frames=titleRenderer.pulses=titleRenderer.peak=titleRenderer.overflow=0;
}
#endif

void rendererStats(FILE* log) {
    if (!log || !screen[0] || !screen[1]) return;
    auto& fb=screen[0]->frameBuf;
#ifdef FEZ_DIAGNOSTICS
    bench::report(log);
    for (unsigned j=1;j<viewCount;++j) {
        const auto& t=viewHistory[j];
        fprintf(log,"aaFrame=%u samples=%u cpuUs=%u gpuUs=%u captureUs=%u terrainWork=%u\n",
                j,t.samples,t.cpuUs,t.gpuUs,t.captureUs,t.terrainWork);
    }
    fprintf(log,"parallelEyes=%u\nlookReuses=%u\n",stereoQueue.frames,horizontalFaces.reuses);
#endif
    if (titleRenderer.frames) fprintf(log,"titleFrames=%u titlePulses=%u titlePeak=%u titleOverflow=%u\n",
            titleRenderer.frames,titleRenderer.pulses,titleRenderer.peak,titleRenderer.overflow);
    fprintf(log,"lookFrames=%u lookPeak=%u lookCalls=%u\n",horizontalFaces.merged,horizontalFaces.mergedPeak,horizontalFaces.mergedCalls);
    if (horizontalFaces.frames) fprintf(log,"viewFrames=%u viewLoads=%u viewQuads=%u viewCalls=%u viewOverflow=%u\n",
            horizontalFaces.frames,horizontalFaces.loads,horizontalFaces.peak,horizontalFaces.calls,horizontalFaces.clipped);
    fprintf(log,"distantLoads=%u noiseRestores=%u\n",distantViews.loads,distantViews.restores);
    if (rifts.frames) fprintf(log,"holeFrames=%u holePeak=%u holeClipped=%u\n",rifts.frames,rifts.peak,rifts.clipped);
    fprintf(log,"atlasSlots=%u atlasHits=%u\n",atlasCache.limit,atlasCache.hits);
    fprintf(log,"riftInset=%u\n",rifts.inset);
    if (quantumStats.frames) fprintf(log,"quantumFrames=%u quantumPeak=%u quantumClipped=%u quantumFrozen=%u quantumReused=%u\n",
            quantumStats.frames,quantumStats.peak,quantumStats.clipped,quantumStats.still,quantumStats.reused);
    fprintf(log,"endingFrames=%u peakVertices=%u pixelSamples=%u lostTriangles=%u\n",
            endProjection.frames,endProjection.peak,endProjection.points,endProjection.overflow);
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

// Both views resolve to ordinary BGR8 before the LCD swap. Keep the hardware
// in 2D so the red and cyan channels reach both eyes even on a 2DS.
static u8* cyanPage=nullptr;
static bool composeStereo=false;
static constexpr unsigned lcdBytes=400*240*3;

bool render(const Game& game, const Panel& panel, float inspect, float depth, bool fullBright, bool adaptive) {
    composeStereo=game.flow.store.anaglyph && game.flow.screen==Screen::Play &&
                  (game.history.global&WorldHistory::Stereo);
    if (composeStereo && !cyanPage) {
        cyanPage=static_cast<u8*>(linearAlloc(lcdBytes));
        if (cyanPage) GSPGPU_FlushDataCache(cyanPage,lcdBytes);
    }
    if (!composeStereo && cyanPage) {
        linearFree(cyanPage);
        cyanPage=nullptr;
    }
    if (composeStereo) {
        composeStereo=cyanPage!=nullptr;
        depth=composeStereo ? .55f : 0.f;
    } else if (!game.flow.store.frontDepth && !game.flow.store.backDepth) depth=0;
    fixedWalls=false;
#ifdef FEZ_DIAGNOSTICS
    terrainBuildMask=0;
#endif
    // Anaglyph renders both eyes, then combines two native-size LCD pages.
    // Avoid supersampling either eye, including on the first frame.
    unsigned samples=composeStereo ? 1u : bench::samples();
    // Screens whose appearance depends on oversampling (the title, zoom,
    // map and pause transitions) stay at the full resolution.
    if (!samples && adaptive && game.flow.screen==Screen::Play && !game.flow.tileTurning() &&
        game.overlay==Overlay::None && !game.ending.controls() && game.act!=Act::Restart) {
        unsigned key=game.location*2+(depth>0);
        samples=sampleBudget.update(key,game.sight.active,previousCPU,C3D_GetDrawingTime());
    } else sampleBudget.reset();
    // A dense quantum field can exceed 130k dynamic vertices per eye.
    // Avoid a four-sample spike on entry, including fixed-clock replays.
    if (game.location==AreaQuantum && game.flow.screen==Screen::Play &&
        game.overlay==Overlay::None && !game.flow.tileTurning() && !bench::samples()) samples=1;
    selectSamples(samples);
    watch::mark(watch::Geometry,game);
    const auto& display=game.displayRoom();
    auto& mesh=meshes[display.info.atlas==1024];
    auto& world=meshes[1];
    // The flight has the sole use of sceneReader between these two
    // resident pages. An interrupted replay can jump to an interior.
    if (display.info.atlas!=1024) world.cancel();
    bool cruise=game.faraway.landscape() && world.resident==game.location;
    if (!cruise && !mesh.load(display,game.replayEpoch)) return false;
    if (!horizontalFaces.prepare(game)) return false;
    watch::mark(watch::Lighting,game);
    if (!skyShadows.prepare(game,fullBright)) return false;
    if (!distantViews.prepare(game,endProjection.noise)) return false;
    if (cruise) {
        const auto& dest=game.levels[game.room().doors[game.portal].target];
        if (dest.info.atlas==1024 && !world.prepare(dest,2)) return false;
    }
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
    } else if (flow.screen==Screen::Fez || flow.screen==Screen::Stars || flow.screen==Screen::Flight) {
        titleRenderer.prepare(flow.screen==Screen::Stars ? flow.time : 0,&flow.logo,
                              flow.screen==Screen::Flight ? flow.starTravel() : -1);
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
    if (returning && !wasReturning && menuSelector.rect.present()) {
        // The turning page samples the outgoing pause image directly.
        auto b=menuSelector.rect;
        int x=int(roundf(b.x)),y=int(roundf(b.y)),w=int(roundf(b.w)),h=int(roundf(b.h));
        Canvas c{panel,(uint32_t*)speechTex.data};
        c.rect(x,y,w,1,0xffffff); c.rect(x,y+h-1,w,1,0xffffff);
        c.rect(x,y,1,h,0xffffff); c.rect(x+w-1,y,1,h,0xffffff);
        C3D_TexFlush(&speechTex);
    }
    if (cachedScreen!=flow.screen || !flow.menu()) menuSelector={};
    if (wasOpening || flow.openingPause() || returning!=wasReturning) changed=true;
    wasOpening=flow.openingPause();
    wasReturning=returning;
    bool smoothUI=flow.tileTurning();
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
        // The entire flight now uses the title's vertex stream.
    } else if (boot || flow.title() || flow.menu()) {
        if (changed) {
            auto* data=(uint32_t*)speechTex.data;
            if (flow.title()) panel.splash(data,flow);
            else if (flow.menu()) panel.menu(data,game,&menuSelector.target);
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
               ((cachedPage || scroll!=Label::None) && bubble.large!=flow.store.largeText) ||
               (cachedPage && cachedPage->group==Letter && cachedLetters!=game.letter.visible())) {
        cachedPage=game.speech();
        cachedScroll=scroll;
        if (cachedPage) {
            cachedLetters=game.letter.visible();
            bubble=panel.bubble((uint32_t*)speechTex.data,*cachedPage,cachedLetters,flow.store.largeText);
            C3D_TexFlush(&speechTex);
        } else if (scroll!=Label::None) {
            bubble=panel.scroll((uint32_t*)speechTex.data,scroll,flow.store.largeText);
            C3D_TexFlush(&speechTex);
        }
    }
    if (game.ending.stage==Finale::LastVillage && flow.screen==Screen::Play) menuReady=false;
    // Animate geometry, leaving the full menu texture cached. Advance
    // once per update for both eyes, including catch-up after a stall.
    static float lastMenuTime=0;
    if (flow.menu()) {
        float steps=(flow.time-lastMenuTime)/Tick;
        menuSelector.advance(unsigned(fmaxf(0,fminf(6,roundf(steps)))));
        lastMenuTime=flow.time;
    }
    endProjection.prepare(game);
    bool stereo=depth>0;
    turnRuns.beginFrame();
    stereoQueue.begin(stereo && !bench::reference() && display.outside() &&
                      flow.screen==Screen::Play && !flow.tileTurning() && !game.ending.controls() &&
                      !game.cinematic() && game.overlay==Overlay::None);
    watch::mark(watch::DrawLeft,game);
    drawEye(game,inspect,0,depth,stereo && !composeStereo);
    u32 used,capacity;
    GPUCMD_GetBuffer(nullptr,&capacity,&used);
    used+=stereoQueue.partial;
    capacity+=stereoQueue.partial;
    if (used*4>commands.firstEye) commands.firstEye=used*4;
    // Both eyes draw the same geometry. Reserve extra state and alignment
    // space for the second list instead of ever appending past the end.
    if (stereo && 2*used+1024>capacity) {
        ++commands.monoFallbacks;
        stereo=false;
    }
    composeStereo=composeStereo && stereo;
#ifdef FEZ_PHYSICS_TEST
    bench::effects(composeStereo,game.holes.enabled ? rifts.volumes : 0,
                   game.holes.enabled ? rifts.quads : 0);
#endif
    const bool nativeStereo=stereo && !composeStereo;
    if (nativeStereo!=gfxIs3D()) gfxSet3D(nativeStereo);
    if (stereo) {
        watch::mark(watch::DrawRight,game);
        C3D_FrameSplit(CommandFlags);
        stereoQueue.handoff();
        drawEye(game,inspect,1,-depth,nativeStereo);
        ++commands.stereo;
    }
    commands.phase=flow.screen==Screen::Flight ? &commands.flight :
        flow.screen==Screen::Zoom ? &commands.zoom : flow.screen!=Screen::Play ? nullptr :
        game.location==House ? &commands.house : game.location==Village ? &commands.village : nullptr;
    sceneImage.track();
    return true;
}

unsigned screenSamples() { return activeSamples; }

void submitFrame(const Game& game) {
    stereoQueue.complete();
    bench::overlap(stereoQueue.submitted);
    if (composeStereo) {
        // Keep both targets linked, but skip their automatic LCD transfers
        // and swap. Retire the scene queue before resolving either eye.
        screen[0]->used=screen[1]->used=false;
        C3D_FrameEnd(CommandFlags);
        auto* left=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,nullptr,nullptr);
        for (unsigned i=0;i<2;++i) {
            watch::mark(i ? watch::ResolveRight : watch::ResolveLeft,game);
            auto& fb=screen[i]->frameBuf;
            // GX takes the pre-scale dimensions on both sides, just like
            // C3D_FrameBufTransfer. The flags downsample to 240 x 400.
            const u32 dim=GX_BUFFER_DIM(fb.width,fb.height);
            C3D_SyncDisplayTransfer(static_cast<u32*>(fb.colorBuf),dim,
                                    reinterpret_cast<u32*>(i ? cyanPage : left),dim,
                                    screen[i]->transferFlags);
        }
        watch::mark(watch::Combine,game);
        GSPGPU_InvalidateDataCache(left,lcdBytes);
        GSPGPU_InvalidateDataCache(cyanPage,lcdBytes);
        combineEyes(reinterpret_cast<u32*>(left),reinterpret_cast<const u32*>(cyanPage),lcdBytes/12);
        GSPGPU_FlushDataCache(left,lcdBytes);
        watch::mark(watch::Swap,game);
        gfxScreenSwapBuffers(GFX_TOP,false);
    } else C3D_FrameEnd(CommandFlags);
    previousCPU=C3D_GetProcessingTime();
#ifdef FEZ_DIAGNOSTICS
    // FrameBegin starts citro3d's CPU clock before LCD readback. Three
    // adjacent captures on a slow SD must not count as slow game frames.
    if (captureMs>0) previousCPU=fmaxf(0,previousCPU-captureMs);
#endif
    ++commands.frames;
    u32 bytes=u32(C3D_GetCmdBufUsage()*CommandBytes);
    if (commands.total<bytes) commands.total=bytes;
    if (commands.phase && *commands.phase<bytes) *commands.phase=bytes;
}

void stopRenderer() {
    if (cyanPage) { linearFree(cyanPage); cyanPage=nullptr; }
    // HOME -> Close may return APTCMD_WAKEUP_CANCEL without restoring
    // GPU rights. There is no next VBlank to wait for in that case.
    if (gspHasGpuRight() && !aptShouldClose()) C3D_FrameSync();
    waves.close();
    if (terrainCache[0].indices) linearFree(terrainCache[0].indices);
    for (auto& cache:terrainCache) { cache.indices=nullptr; cache.valid=false; }
    if (skyShadows.texture.data) C3D_TexDelete(&skyShadows.texture);
    navResources.release();
    C3D_TexDelete(&speechTex);
    C3D_TexDelete(&playerTex);
    C3D_TexDelete(&dustTex);
    C3D_TexDelete(&starsTex);
    C3D_TexDelete(&glitchTex);
    C3D_TexDelete(&holeStars);
    C3D_TexDelete(&holeRips);
    if (gateRenderer.texture.data) C3D_TexDelete(&gateRenderer.texture);
    if (distantViews.vertices) linearFree(distantViews.vertices);
    if (endProjection.noise.data) C3D_TexDelete(&endProjection.noise);
    C3D_TexDelete(&menuStars);
    sceneImage.release();
    if (extraSky.data) C3D_TexDelete(&extraSky);
    if (cascadeTexture.data) C3D_TexDelete(&cascadeTexture);
    for (Mesh& mesh:meshes) mesh.release();
    atlasCache.release();
    horizontalFaces.close();
    playerLight.close();
    shaderProgramFree(&program);
    DVLB_Free(shader);
    C3D_Fini();
}

} // namespace fez
