#pragma once
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include "flow.hpp"
#include "selection.hpp"
#include "atmosphere.hpp"

namespace fez {

constexpr float Tick = .017f;
enum Location : unsigned {
#define LEVEL(id,file,asset,name) id,
#include "levels.inc"
#undef LEVEL
    LocationCount
};
namespace audio {
// One pair per room, plus the optional 32-cube film on newer banks.
constexpr unsigned RoomPlans=2*LocationCount, Film32Plan=RoomPlans+1;
constexpr bool supportedPlans(unsigned count) {
    return count==RoomPlans || count==RoomPlans+2;
}
}
inline constexpr const char* sceneFiles[]={
#define LEVEL(id,file,asset,name) #file,
#include "levels.inc"
#undef LEVEL
};
inline constexpr const char32_t* sceneNames[]={
#define LEVEL(id,file,asset,name) U##name,
#include "levels.inc"
#undef LEVEL
};
constexpr unsigned PageSize=65532, PageCount=16;
enum Clip : unsigned {
#define ANIM(name,asset) name,
#include "gomez.inc"
#undef ANIM
    ClipCount
};
enum RoomSprite : unsigned { DoorHint, Hat, LetterTube, Boot };
enum Liquid : unsigned { Dry, Water, Blood, Lava, Sewer, Purple, Green };
enum SpriteType : unsigned { Decoration, Npc, Cloud, Sky, Stars, SkyLayer, EffectSprite };
enum Phase { Playing, Leaving, Arriving, Approaching };

struct Vec3 { float x, y, z; };
inline float bounded(float t) { return fminf(1, fmaxf(0,t)); }
inline float smooth(float t) { t=bounded(t); return t*t*(3-2*t); }
inline float sineEase(float t) { return .5f-.5f*cosf(float(M_PI)*bounded(t)); }
inline Vec3 mix(Vec3 a, Vec3 b, float t) {
    return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};
}
struct Vertex { int16_t x,y,z,w,u,v; uint8_t r,g,b,a; };
struct Header {
    char magic[4];
    uint32_t atlas, vertices, indices, platforms, clips, frames, walls, batches, climbs, sprites;
    uint32_t location, door, target, targetDoor;
    Vec3 focus, spawn;
    float doorLeft, doorRight, doorBottom, doorTop, doorDepth, height;
    uint32_t flags, front, portals, items, motions, secrets;
    float ambient,diffuse;
    uint32_t tunnels, liquid;
    float water, width, depth, panX, panY;
};
struct Tunnel {
    Vec3 low, high;
    uint32_t mask;
    bool pipe() const { return (mask>>4)!=0; }
    unsigned destination() const { return (mask>>4)-1; }
    Vec3 center() const { return mix(low,high,.5f); }
};
struct PipeRide {
    enum Phase { Off, Intake, FadeOut, FadeIn, Exit } phase=Off;
    float time=0,black=0;
    float lip=0;
    bool descending=false,pressed=false,landing=false,arrived=false;
    unsigned target=LocationCount;
    bool above() const { return descending==(phase==Intake || phase==FadeOut); }
    void setLip(const Tunnel& t) {
        // WELLAO ends at the floor trigger. SEWER_OUTAO hangs eight
        // trixels below the top of the trigger, above the collision plane.
        lip=above() ? t.low.y : t.high.y-8.f/16;
    }
    bool crop(float base,float height,float& top,float& bottom) const {
        if (phase==Off) return true;
        const float row=bounded((base+height-lip)/height);
        if (above()) bottom=row;
        else top=row;
        return top<bottom;
    }
};
enum Object : unsigned { Static, Windmill=17, LesserGate, Hexahedron=19, PaperMap, Moving,
                         GoldMesh=40, AntiMesh, KeyMesh, HatMesh, CubeMesh, Lid, Recess=64, HeartMesh=96, Dynamic=128 };
enum ItemKind : unsigned { GoldBit=4, Chest=22, WholeCube=23, SmallKey=25,
                           NumberCube=55, LetterCube, TriSkull, Tome, AntiCube=59,
                           TreasureMap=66, HeartPiece=84 };
enum RewardSource : unsigned { Loose, FromCode, FromFork, FromBell, FromBlocks,
                               FromClock, FromQR, FromRitual };
// ChangeToFarAwayLevel: the volume's landscape is a quarter-scale view
// of the receiving room. Keep one clock across the change of coordinates.
struct Faraway {
    static constexpr float Enter=1.25f,Duration=6,Blend=.75f,Reveal=Duration-2*Blend;
    float start=0,wide=0,end=0,time=-Enter;
    bool active() const { return start>0; }
    bool landscape() const { return active() && time>=0 && time<Reveal; }
    float pan() const { return smooth(1+time/Enter); }
    float progress() const { return smooth(time/Duration); }
    // Interpolate the width of the orthographic frustum. The very same
    // shot is expressed in destination blocks once the real room appears.
    float zoom() const {
        if (time<0) return start+(wide-start)*pan();
        float t=progress();
        float z=1/((1-t)/wide+t/(4*end));
        return time<Reveal ? z : z*.25f;
    }
};

struct Door {
    uint32_t id, side, target, targetDoor, lock, flags;
    float left,right,bottom,top,depth;
    float center() const { return (left+right)*.5f; }
    bool key() const { return lock==255; }
    bool far() const { return flags&1; }
    unsigned tiles() const { return (flags>>1)&255; }
    bool gate() const { return lock && !key(); }
    bool passage() const { return flags&512; }
    bool inactive() const { return flags&1024; }
    bool waterLocked() const { return flags&2048; }
    unsigned motion() const { return (flags>>12)&15; }
    float gateDepth() const { return depth+int16_t(flags>>16)/32.f; }
    bool hinged() const { return tiles() && (!lock || key()); }
};
struct Item {
    uint16_t kind;
    uint8_t contained,variant;
    uint32_t side,motion;
    Vec3 pos;
    unsigned actor() const { return kind==Chest ? contained : kind; }
    unsigned source() const { return kind==Chest ? unsigned(Loose) : contained; }
    bool artifact() const { return actor()>=NumberCube && actor()<=Tome; }
    bool looseGold() const { return kind==GoldBit || kind==WholeCube; }
};
struct PathSegment {
    float lift, seconds, before, after, acceleration, deceleration, jitter;
    float duration() const { return before+seconds+after; }
};
struct Motion {
    uint32_t group,count,end,flags;
    float offset;
    PathSegment steps[3];
    bool triggered() const { return flags&1; }
    bool piston() const { return flags&8; }
    bool persistent() const { return flags&2; }
    float duration() const;
    float sample(float elapsed, unsigned seed, bool* sticky=nullptr) const;
};
struct LightBeam {
    uint32_t clip;
    Vec3 pos;
    float rotation[4],width,height;
};
// Body coordinates are always in the authored, unrotated room. Meshes and
// collision shapes share this origin even when a handle is off centre.
struct AnimatedPlane {
    uint32_t flags;
    float rotation[4];
    unsigned actor() const { return (flags>>8)&255; }
    bool doubleSided() const { return flags&1; }
    bool cross() const { return flags&2; }
    bool billboard() const { return flags&4; }
    bool repeat() const { return flags&8; }
    bool luminous() const { return flags&16; }
    bool sync() const { return flags&32; }
    bool inscription() const { return flags&64; }
    bool neon() const { return flags&128; }
};

struct Cascade {
    // The lip and the first strip share a plane. Separate them by half
    // a trixel along the authored normal, independent of the camera.
    static Vec3 streamOrigin(Vec3 center,Vec3 normal) {
        return {center.x+normal.x/32,center.y,center.z+normal.z/32};
    }
    static constexpr unsigned Frames=288,Bytes=768;
    uint32_t colors[4]{};
    uint8_t cels[Frames][Bytes];
    void decode(uint32_t* tex,unsigned frame) const;
    static unsigned frame(bool splash,float age,float opening);
};
static_assert(sizeof(AnimatedPlane)==20 && sizeof(Cascade)==221200,"waterfall layout");

struct Body {
    uint32_t actor,id;
    int32_t group;
    uint32_t flags;
    Vec3 pos,pivot;
    float params[4];
    uint32_t extra,link;
};
struct BodyShape {
    Vec3 center,size;
    uint8_t face[4];
    uint32_t body;
};
struct ScriptRegion {
    Vec3 low, high;
    uint32_t source, sides;
};
static_assert(sizeof(ScriptRegion)==32,"script region");
struct ScriptAction {
    enum Trigger { EnterRegion=9, StartInside=10 };
    enum Operation { Checkpoint=11, MoveNutToHeight=12, MoveNutToEnd=13, SetWaterHeight=14 };
    uint32_t trigger,source,op,target;
    float delay,x,y,z;
};
static_assert(sizeof(Body)==64 && sizeof(BodyShape)==32 && sizeof(ScriptAction)==32,"mechanisms");
struct Secret {
    Vec3 low,high;
    uint32_t item;
    uint8_t length,sides;
    uint16_t source;
    uint8_t code[16];
};
struct Wall {
    float nx, nz;
    // In a perspective view the normal is tested against the eye's
    // side of the plane. Looking away can leave an edge on screen.
    bool faces(const Vertex* vertices,const uint16_t* indices,Vec3 eye) const {
        const auto& a=vertices[indices[0]];
        if (nx!=0 || nz!=0)
            return nx*(eye.x*64-a.x)+nz*(eye.z*64-a.z)>0;
        // The format stores X and Z only. A floor or ceiling has both
        // zero. Recover its Y sign from the original plane winding.
        const auto& b=vertices[indices[1]];
        const auto& c=vertices[indices[2]];
        float ny=float(c.z-a.z)*(b.x-a.x)-float(c.x-a.x)*(b.z-a.z);
        return (eye.y*64-a.y)*ny>0;
    }
};
// The four views face the camera towards the level from +Z, +X, -Z, -X.
// Collider ranges follow screen right; depth increases towards the camera.
struct Projection { uint32_t first, count, climb, climbs; };
struct Platform {
    float lo, hi, y, depth;
    uint8_t kind,surface,motion,height;
    float base;
    uint16_t thickness,flags;
    unsigned shape() const { return (flags>>3)&4095; }
    void setDisabled(bool off) { flags=(flags&32767)|(off ? 32768 : 0); }
    bool active() const { return !(flags&32768) && kind!=3; }
    bool solid() const { return active() && kind!=2; }
    bool harmful() const { return surface&128; }
    bool thin() const { return flags&1; }
    bool maskOnly() const { return flags&4; }
    float halfDepth() const { return thickness/64.f; }
    float front() const { return depth+halfDepth(); }
    float bottom() const { return y-height/16.f; }
    float previousTop(const float* offsets) const {
        return motion && offsets ? base+offsets[motion] : y;
    }
};
#include "contact_bands.inc"
struct Supports {
    const Platform *data;
    unsigned size;
    float maxWidth;
    bool rear=false;
    const Platform* begin() const { return data; }
    const Platform* end() const { return size ? data+size : data; }
    const ContactBands* bands=nullptr;
    Supports contacts(float lo,float hi) const;
    ContactBands::Range window(float lo,float hi,float low,float high) const;
    const Platform* nearest(float x,float y) const;
    const Platform* rider(unsigned motion,float x,float y,float depth) const;
    const Platform* floorAt(float x,float y,float depth,float previousY,
                            const float* previousOffsets=nullptr) const;
    bool exposed(const Platform& tile,float x) const;
    bool supportsFeet(const Platform& tile,float x,float depth) const;
    struct WallHit { float depth; bool behind, any; };
    WallHit walls(float x,float feet,float depth) const;
};
struct Sequence { uint32_t begin, count; };
struct Frame { uint16_t x, y, w, h; float seconds; };
struct Batch { Vec3 low, high; uint32_t start, count, page, mask, object; };
struct Climbable {
    float lo, hi, bottom, top, depth;
    uint32_t actor;
    bool vine() const { return (actor&255)==15; }
    unsigned motion() const { return (actor>>8)&15; }
    int body() const { return int((actor>>12)&511)-1; }
    unsigned side() const { return actor>>21; }
    void orient(unsigned view) { actor=(actor&0x1fffff)|(view<<21); }
    // Ladder tops are landings. Vines end where the player's hands can reach.
    float limit() const { return vine() ? fmaxf(bottom,top-.75f) : top; }
};
struct Sprite {
    uint32_t type, idle, walk, talk, id;
    Vec3 pos;
    float dx,dz,speed;
    unsigned npc() const { return id&255; }
    unsigned patrol() const { return type==Npc ? ((id>>8)&255) : 0; }
    unsigned actor() const { return (id>>16)&255; }
    unsigned voice() const { return id>>24; }
    bool owl() const { return type==Npc && actor()==76; }
    bool ghost() const { return type==Npc && actor()==38; }
    bool zu() const { return type==Npc && voice()>=1 && voice()<=5; }
    bool animal() const { return patrol() && !voice() && !ghost(); }
};
// Per-instance NpcAction clips in the local atlas. Slot zero is the
// permanent Up glyph, so zero also marks an unavailable animation.
struct NpcClips {
    enum Action : uint8_t { Gone,Idle,Idle2,Idle3,Walk,Turn,Talk,Burrow,Hide,ComeOut,TakeOff,Fly,Land };
    uint8_t clip[13],soundAction;
    uint16_t sound;
    float dy;
    static constexpr unsigned Limit=48;
};
static_assert(sizeof(NpcClips)==20,"NPC animation record");
struct RainRoof {
    int16_t x,y,z;
    uint8_t w,d;
    // The packed position is the surface center in 1/32 units. Width and
    // depth are full spans in sixteenths. RainHost samples up to half a
    // span along each world axis, then the splash spreads from that point.
    Vec3 contact(float u=0,float v=0) const {
        return {(x+w*u)/32.f,y/32.f,(z+d*v)/32.f};
    }
};
static_assert(sizeof(RainRoof)==8,"rain contact layout");
struct Horizon {
    uint32_t count,flags;
    float baseX,wind,baseHeight,stepY,stepX,scrollX,scrollY,spacing,windParallax,windDistance;
    bool tiled() const { return flags&1; }
    bool continuous() const { return flags&2; }
};
static_assert(sizeof(Horizon)==48,"sky layout");
static_assert(sizeof(Header)==168 && sizeof(Vertex)==16 && sizeof(Frame)==12 && sizeof(Platform)==28
              && sizeof(Batch)==44 && sizeof(Climbable)==24 && sizeof(Sprite)==44 && sizeof(Door)==44
              && sizeof(Item)==24 && sizeof(Motion)==104 && sizeof(LightBeam)==40 && sizeof(Secret)==48, "file layout");

// Keep collision and animation tables for the complete graph in ordinary
// memory. GPU buffers are shared by all rooms and are filled on demand.
template<class T, unsigned Capacity> struct Table {
    T* data=nullptr;
    Table()=default;
    Table(const Table&)=delete;
    Table& operator=(const Table&)=delete;
    ~Table() { free(data); }
    bool allocate(unsigned n) {
        free(data);
        data=nullptr;
        if (!n) return true;
        if (n>Capacity) return false;
        data=static_cast<T*>(malloc(n*sizeof(T)));
        return bool(data);
    }
    bool read(FILE* f, unsigned n) {
        return allocate(n) && (!n || fread(data,sizeof(T),n,f)==n);
    }
    T& operator[](unsigned index) { return data[index]; }
    const T& operator[](unsigned index) const { return data[index]; }
};

// Character sheets are global. Only the displayed cel needs a working
// texture on PICA, independent of the current level or its sky atlas.
struct GomezLibrary {
    struct Cel { uint32_t offset; Frame frame; };
    uint32_t palette[256]{};
    Sequence ranges[2][ClipCount]{};
    float duration[2][ClipCount]{};
    Table<Cel,2048> cels;
    Table<uint8_t,1048576> pixels;
    bool load(const char* root);
    const Cel& cel(bool bare,Clip clip,unsigned index) const {
        auto seq=ranges[bare][clip];
        return cels[seq.begin+index%seq.count];
    }
};
extern GomezLibrary gomez;

struct Room {
    Header info{};
    Projection views[4]{};
    unsigned eyepiece=0,display=0;
    bool keepFez=false;
    unsigned side=0;
    Table<Wall,64> walls;
    Table<Platform,98304> platforms;
    Table<uint32_t,98304> movable;
    unsigned movingRange[5]{};
    // Each projection ends with the contacts that only change on a turn.
    unsigned rotatingStart[4]{};
    ContactBands* bands=nullptr;
    void indexMovable(unsigned view);
    Table<Sequence,128> clips;
    Table<Frame,2048> frames;
    Table<Batch,3072> batches;
    Table<Climbable,256> climbs,initialClimbs;
    Table<Sprite,128> sprites;
    Table<Door,16> doors;
    static constexpr unsigned CryptCount=47;
    Table<Door,CryptCount> passages;
    Table<Item,16> items;
    Table<Motion,8> motions;
    Table<LightBeam,8> beams;
    unsigned planeCount=0;
    Table<AnimatedPlane,128> planes;
    Table<NpcClips,NpcClips::Limit> profiles;
    unsigned profileCount() const { return (info.flags>>16)&255; }
    int startHour() const { return int((info.flags>>24)&31)-1; }
    bool hourOnce() const { return info.flags&(1u<<29); }
    Table<Cascade,1> cascade;
    Table<Body,256> bodies;
    Table<BodyShape,4095> shapes;
    Table<ScriptAction,256> actions;
    Table<ScriptRegion,3> regions;
    unsigned regionCount() const { return info.flags>>30; }
    unsigned bodyCount=0,shapeCount=0,actionCount=0;
    unsigned quadIndices=0,beamCount=0;
    float started[8]{},seek[8]{},returnLift[8]{},water=0;
    bool reversing[8]{};
    Table<Secret,4> secrets;
    Table<Tunnel,16> tunnels;
    float duration[128]{};
    float offsets[9]{}, previousOffsets[9]{};
    Vec3 flyover{};
    Vec3 gateOrigin{};
    Horizon sky{};
    unsigned roofCount=0;
    Table<RainRoof,8192> roofs;
    unsigned warpTarget=LocationCount;
    long meshOffset=0;
    float minimumY=0, maxWidth=0;
    unsigned previousZoom=2,interiorPixels=0;

    bool read(FILE* file);
    bool standalone() const {
        return info.location==Elders || info.location==AreaDrum || info.location==AreaHexRebuild ||
               info.location==AreaOctoheahedron || info.location==AreaZuHouseRuinGate;
    }
    bool outside() const { return info.flags&1; }
    bool toxic() const { return info.liquid==Lava || info.liquid==Sewer; }
    float waterline() const { return water-(toxic() ? .25f : .5f); }
    bool cmy() const { return info.location==AreaCmy || info.location==AreaCmyB || info.location==AreaCmyFork; }
    bool rotatable() const { return !(info.flags&2); }
    // Keep the authored panorama flag for chest depth checks. At handheld
    // zoom only interiors fit a fixed centre or a constrained pan.
    bool panorama() const { return info.location!=AreaMineWrap && info.location!=AreaBigOwl && (info.flags&4); }
    bool pan() const { return !outside() && panorama(); }
    bool fixed() const { return !outside() && (info.flags&16); }
    bool hasFlyover() const { return info.flags&64; }
    bool hiddenDot() const { return info.flags&128; }
    bool hasGate() const { return info.flags&4096; }
    bool hasLayers() const { return info.flags&8192; }
    bool loops() const { return info.flags&16384; }
    bool rainy() const { return info.flags&32768; }
    bool waterfront() const {
        switch (info.location) {
        case Nature: case Lighthouse: case Arch: case Waterfall: case BellTower:
        case TwoWalls: case WaterTower: case AreaAncientWalls: case AreaFiveTowers:
        case AreaWallHole: case AreaWaterfallAlt: case AreaWaterPyramid: case AreaWeightswitchTemple:
            return true;
        default: return false;
        }
    }
    bool lesserGate() const { return hasGate() && warpTarget!=info.location; }
    bool hubGate() const { return hasGate() && warpTarget==info.location; }
    Vec3 gatePanel() const {
        auto p=gateOrigin;
        if (info.location==IndustrialHub) p.y-=1;
        return p;
    }
    // The source scripts specify pixels per trixel at 720p. Preserve the
    // vertical field of view on 240 lines and use the full 400-pixel width.
    unsigned zoom() const { return info.flags&8 ? previousZoom : (info.flags>>8)&15; }
    // 1x = 16 LCD pixels per block. Keep indoor and scripted framing.
    float fieldZoom(unsigned scale=Store::DefaultScale) const {
        if (scale==Store::OriginalScale) return float(zoom());
        if (outside()) return .75f*scale;
        return interiorPixels ? interiorPixels*3.f/16 : float(zoom());
    }
    unsigned front() const { return info.front; }
    Supports supports(unsigned view) const {
        return {views[view].count ? platforms.data+views[view].first : nullptr,views[view].count,maxWidth,false,bands};
    }
    Supports supports() const { return supports(side); }
    Supports collision(bool background) const {
        auto plane=supports(background ? side^2 : side);
        plane.rear=background;
        return plane;
    }
    bool sealed(unsigned view,float x,float y,float depth) const;
    float frontAt(float x,float y) const;
    bool pivotObstructs(const Door& door) const;
    static float across(unsigned view,Vec3 pos) {
        float a=(view&1) ? -pos.z : pos.x;
        return (view&2) ? -a : a;
    }
    static float depth(unsigned view,Vec3 pos) {
        float d=(view&1) ? pos.x : pos.z;
        return (view&2) ? -d : d;
    }
    float across(Vec3 pos) const { return across(side,pos); }
    float depth(Vec3 pos) const { return depth(side,pos); }
    static Vec3 unproject(unsigned view,float along, float height, float layer) {
        if (view&2) { along=-along; layer=-layer; }
        return (view&1) ? Vec3{layer, height, -along} : Vec3{along, height, layer};
    }
    Vec3 point(float x,float y,float z) const { return unproject(side,x,y,z); }
    const Frame& frame(unsigned clip, unsigned number) const;
    float length(unsigned clip) const { return duration[clip]; }
    unsigned atTime(unsigned clip, float seconds) const;
    bool bare(Clip clip) const {
        bool before=info.location==AreaStargate || info.location<=Village || (info.location>=School2D && info.location<=Elders);
        return !keepFez && before && clip!=Victory && clip!=WithFez;
    }
    // Floating has a dedicated no-hat sheet in the original SD format.
    // Reuse AirPanic's dressed frames without changing the action or its sounds.
    Clip sheet(Clip clip) const { return keepFez && clip==Floating ? AirPanic : clip; }
    unsigned count(Clip clip) const { return gomez.ranges[bare(clip)][sheet(clip)].count; }
    const GomezLibrary::Cel& cel(Clip clip,unsigned number) const {
        return gomez.cel(bare(clip),sheet(clip),number);
    }
    const Frame& frame(Clip clip,unsigned number) const { return cel(clip,number).frame; }
    float length(Clip clip) const { return gomez.duration[bare(clip)][sheet(clip)]; }
    unsigned atTime(Clip clip,float seconds) const;
    int entrance(unsigned volume) const;
    Vec3 doorway(unsigned index=0) const { return doorway(doors[index]); }
    Vec3 doorway(const Door& d) const;
    Vec3 itemPos(unsigned i) const;
    void movePlatforms(float elapsed,bool advance=false);
};

struct Input {
    float move = 0;
    bool jump = false, drop = false;
    float climb = 0;
    bool interact = false, back = false;
    int turn = 0;
    bool map=false, inventory=false;
    uint8_t code=0;
    float lookX=0, lookY=0;
    bool clampLook=false, start=false;
    int zoom=0;
    bool jumpHeld=false,interactHeld=false,view=false;
    int dragX=0,dragY=0;
};

struct TouchControls {
    enum Mode { Off, Map, Look } mode=Off;
    bool held=false,dragging=false;
    int x=0,y=0;
    void sample(Input& in,Mode context,bool touching,int px,int py) {
        if (context!=Map) in.dragX=in.dragY=0;
        if (!touching) {
            *this={};
            return;
        }
        if (!held) {
            held=true;
            mode=context;
            x=px; y=py;
            return;
        }
        // A gesture belongs to the screen where it began.
        if (mode!=context) mode=Off;
        if (mode==Off) return;
        int dx=px-x,dy=py-y;
        if (mode==Map) {
            // Accumulate deltas until the next simulation tick.
            if (!dragging && dx*dx+dy*dy<9) return;
            in.dragX+=dx;
            in.dragY+=dy;
            x=px; y=py;
        } else {
            // In play use the contact point as the centre of a virtual
            // C Stick. Holding the stylus still sustains its deflection.
            constexpr float dead=5, radius=52;
            float distance=sqrtf(float(dx*dx+dy*dy));
            if (distance<=dead) return;
            if (!in.lookX && !in.lookY) {
                float amount=fminf(1,(distance-dead)/(radius-dead))/distance;
                in.lookX=dx*amount;
                in.lookY=-dy*amount;
            }
        }
        dragging=true;
    }
};

struct Player {
    static constexpr float Radius=.3125f, Height=.9375f;
    static constexpr float CornerClearance=.2f;
    Vec3 pos{};
    float speed = 0, vertical = 0, timer = 0, idleTime = 0;
    unsigned idleRandom=0xe5711u;
    Clip previousIdle=Idle;
    bool specialIdle() const {
        return clip==IdleLook || clip==IdleSleep || clip==IdlePlay || clip==Yawn;
    }
    bool glancing() const {
        return clip==LookUp || clip==LookDown || clip==LookLeft || clip==LookRight;
    }
    void rest(const Room& room,const Input& input,float dt);
    void animate(const Room& room,const Input& input,float dt,bool wasGrounded,bool wasRunning);
    float ignoreHeight = -1000;
    bool grounded = true, left = false, background = false, ceiling=false;
    Clip clip = Wakeup;
    unsigned frameIndex = 0;
    int climbing=-1, hanging=-1, corner=0;
    // The short grab plays over the first strokes. Physics and input keep
    // using the live climb cycle, including during a jump off the wall.
    Clip climbIntro=Idle;
    float climbIntroTime=0;
    struct Animation { Clip clip; unsigned frame; };
    Animation animation(const Room& room) const {
        if (climbing>=0 && climbIntro!=Idle)
            return {climbIntro,room.atTime(climbIntro,climbIntroTime)};
        return {clip,frameIndex};
    }
    float lipReach=0;
    unsigned gripSide=0, motion=0, surface=0;
    float regrab=0, grace=0, jumpQueue=0, departure=0;
    // A vertical jump can meet a projecting wall above its launch floor.
    int takeoffView=-1;
    float takeoffDepth=0;
    float gravity=1, groundDelta=0, releaseDelta=0;
    float windup=0, sinceJump=1, runTime=0, airLimit=3.39575f;
    bool freeFall=false,descending=false,landing=false,ignoreFall=false;
    bool jetpack=false;
    bool sinking=false, leavingWater=false;
    unsigned carrying=0;
    float collisionRadius() const { return carrying ? .375f : Radius; }
    float collisionHeight() const { return carrying==1 ? 1.9375f : carrying ? 1.75f : Height; }
    float stroke=0, splashAge=1, immersion=0, splashSpeed=0;
    Vec3 splashPos{};
    bool swimming() const { return clip==Tread || clip==Swim; }
    bool swimStep(const Room& room,Input input,float dt);
    Vec3 hoistFrom{}, hoistTo{};

    void reset(const Room& room);
    void tick(const Room& room, Input input, float dt);
    bool atDoor(const Room& room) const;
    int door(const Room& room) const;
    int cryptDoor(const Room& room) const;
    int nearbyClimb(const Room& room, float direction, float move=0) const;
    bool climbStep(const Room& room, Input input, float dt);
    bool ledgeStep(const Room& room, Input input, float dt);
    void hold(const Room& room, const Platform& tile, float x, int edge);
    void rotateGrip(const Room& room);
    // A corner is the end of the recorded row. Its outward normal is
    // perpendicular to the view in which the player caught it.
    unsigned ledgeFace() const { return (gripSide+4+corner)&3; }
    bool pulling() const {
        return clip==Hoist || clip==PullFront || clip==PullCorner || clip==OverLadder;
    }
    bool changingGrip() const {
        return clip==Lower || clip==LowerCorner || clip==FrontToCorner || clip==BackToCorner || clip==CornerToBack;
    }
    bool downHeld=false,upHeld=false;
    float spriteAnchor(const Room& room,const Frame& frame) const {
        if (clip==Wakeup) return 6.5f;
        if (clip>=DrumsIdle && clip<=DrumsTwirl) return frame.w*.5f-8.f;
        // ActionType.GetOffset X, in trixels. The quad mirrors the anchor
        // with the sprite. Its Y origin is already at the soles.
        float mid=frame.w*.5f;
        switch (clip) {
            case IdlePlay: case CrushX: return mid+.5f;
            case IdleLook: case Teeter: case CarryHeavyJump: return mid+1;
            case IdleSleep: case Lift: case DropTrile: case Carry: case CarryWalk:
            case CarryJump: case Victory: case UnlockDoor: case ExitDoor:
            case CarryExit: case CarryHeavyEnter: return mid-1;
            case Push: case Throw: return mid-2;
            case ThrowHeavy: case Die: return mid-3;
            default: break;
        }
        // SideClimbingVine uses the ladder sheet three trixels closer
        // to the wall. The billboard mirrors this origin with the sprite.
        bool vine=clip==ClimbSide && climbing>=0 && room.climbs[climbing].vine();
        return frame.w*.5f-(vine ? 3.f : 0.f);
    }
    bool turnAllowed() const;
    void detach(Input input, bool jump);
    void launch(float factor);
    void hugWalls(const Room& room,const Vec3* previous=nullptr);
    void determineBackground(const Room& room);
    void moveHorizontal(float move,float dt);
    float sweep(const Supports& plane,float along,float next);
    float fallLimit(const Room& room) const {
        return room.info.location==AreaClock && departure>=68 ? 10.f : 8.f;
    }
    void pose(Clip next);
};

enum Speech : unsigned { Silent, Letter, Sign, Elder, Arrival, HexHello, HexGift, DotIntro, HexEnd,
    FirstBit, FirstCube, GateOpen, Treasure, KeyFound, Locked, MapFound, AntiFound, WorldMap,
    CoreTour, InventoryHelp, SecretPassage, MapHelp, BlackHoleHelp,
    Door32Help, Door64Help, FractalHelp, ArchHelp };
inline bool dotSpeech(unsigned group) {
    return group==DotIntro || (group>=FirstBit && group<=ArchHelp);
}
enum class Act { Free, Meeting, Warp, Rise, Greeting, Beam, Matrix, Gift, Disappear,
                 BeamGrow, HatFall, Burst, Yay, FirstTurn, Shatter, Restart,
                 DotSpiral, DotTour, Delivery, DotPan };
struct Page {
    uint32_t group, focus, topLines;
    char16_t name[24], upper[4][48];
    unsigned spokenLength() const;
    float promptDelay() const { return .8f+.03f*spokenLength(); }
    bool below() const { return group==HexHello || group==HexGift || group==HexEnd; }
    bool zu() const { return below() || (group&0x4000); }
};
struct LetterViewer {
    float age=0, fade=0;
    bool closing=false;
    unsigned visible() const { return unsigned(fminf(age*15,159)); }
    float opacity() const { float x=1-bounded(fade*4); return 1-x*x; }
};
struct Volume {
    Vec3 low, high;
    Vec3 center() const { return mix(low,high,.5f); }
    bool inside(Vec3 p, float margin=0) const {
        return p.x>=low.x-margin && p.x<=high.x+margin && p.y>=low.y && p.y<high.y;
    }
};
struct Shot {
    Vec3 point;
    float seconds,before,after,accel,decel;
    uint32_t sound;
};
static_assert(sizeof(Shot)==36,"camera path");
struct MapNode {
    uint32_t level,parent;
    Vec3 pos;
    float size;
    uint16_t x,y,w,h;
    uint8_t chests,locks,doors,cubes,bits,secrets,lesser,warp;
};
static_assert(sizeof(MapNode)==40,"map layout");
struct Story {
    uint32_t count=0, elder=0;
    Volume mail{}, summit{};
    Vec3 hexa{}, origin{}, sign{}, sights[3]{}, villageSize{}, barycenter{};
    Volume tutorials[10]{};
    struct GateTalk { Volume box; uint32_t side; } gateTalk[2]{};
    Vec3 stops[2]{};
    Shot letterPath[16]{};
    Page pages[384]{};
    bool waitBefore[384]{};
    uint32_t nodeCount=0;
    MapNode nodes[160]{};
    Volume holes[256]{};
    uint16_t firstHole[LocationCount+1]{};
    unsigned holeCount(unsigned l) const { return firstHole[l+1]-firstHole[l]; }
    bool read(FILE* file);
    int find(unsigned group) const;
};
static_assert(sizeof(Page)==444 && sizeof(Volume)==24, "story layout");
struct Pose { Vec3 pos; unsigned clip; bool left; };

static_assert(LocationCount<=MaxLevels,"progress capacity");
struct Inventory {
    unsigned bits=0, keys=0, anti=0, maps=0, artifacts=0, hearts=0;
    unsigned mapMask=0,artifactMask=0;
    uint8_t mapOrder[9]{},artifactOrder[4]{};
    unsigned cubes() const { return bits/8+anti; }
};
struct Tutorial {
    // The trigger can change while the previous parchment is still rolling up.
    Label scroll=Label::None, shown=Label::None;
    float time=0,visible=0,closed=0,looked=0;
    unsigned inside=0;
    bool waitJump=false,waitLook=false,waitLedge=false,waitHoist=false,closing=false;
    void show(Label id,float duration=0) {
        if (scroll==id) return;
        scroll=id;
        time=duration;
        if (shown!=Label::None) closing=true;
        else { shown=id; closed=visible=0; }
    }
    void hide(Label id) { if (id==scroll) show(Label::None); }
    void tick(float dt) {
        if (shown==Label::None) return;
        if (!closing && time>0 && (time-=dt)<=0) show(Label::None);
        if (visible<.5f) visible+=dt;
        else if (closing && (closed+=dt)>.5f) {
            shown=scroll;
            closed=visible=0;
            closing=false;
        }
    }
    float unroll() const {
        float u=bounded(closed>0 ? 1-2*closed : 2*visible);
        return u<.5f ? 4*u*u*u : .5f-.5f*cosf(float(M_PI)*u);
    }
    float ink() const {
        float a=bounded((unroll()-.75f)*4);
        return a*a;
    }
};

struct Sun {
    double hour=12;
    void advance(float dt) {
        hour+=dt*(260.0/3600.0);
        if (hour>=24) hour=fmod(hour,24.);
    }
    float contribution(float start,float length) const {
        float u=float(hour)-start;
        if (u<0) u+=24;
        u*=3.f/length;
        return bounded(fminf(u,3-u));
    }
    float dawn() const { return contribution(2,4); }
    float dusk() const { return contribution(18,4); }
    float night() const { return contribution(20,8); }
};
enum class Overlay { None, Map, Inventory, Treasure };
enum class Reward { None, Bit, Cube, Chest, Key, Map, Secret, Anti, OpeningDoor, Denied, Heart };

struct ShardFlight {
    Vec3 origin{},right{};
    float time=0;
    unsigned slot=0;
    // At most eight segments have a non-black end in ColorSegments.
    // Keep their *world* positions even if Gomez moves or turns.
    struct Ring { Vec3 at,x,y; };
    static constexpr unsigned Capacity=9;
    Ring trail[Capacity]{};
    Vec3 anchor{};
    float lastStep=0;
    unsigned rings=0;
    float step() const {
        float left=1-bounded(time/3);
        return 1-left*left;
    }
    float intensity(unsigned j) const {
        float u=float(j+Capacity-rings)*.1f;
        return (1-cosf(u*float(M_PI/2)))*sqrtf(1-step());
    }
    void sample(Vec3 center);
};
struct Collector {
    ShardFlight flight[8]{};
    unsigned flying=0;
    float angle=0,hiddenFor=3,shownFor=0;
    bool assemble=false;
    int shining=-1;
    float untilChime=7, time=0;
    unsigned chime=0;
    uint32_t random=0xfeb413u;
    uint32_t nextRandom() {
        random^=random<<13;
        random^=random>>17;
        random^=random<<5;
        return random;
    }
    float radius() const {
        float s=7-untilChime,t=bounded(s);
        float eased=t<.5f ? 2*t*t : 1-2*(1-t)*(1-t);
        return .75f*(10*eased+7*s*s);
    }
    float opacity() const { return (1-bounded(hiddenFor-1))*bounded(shownFor); }
};

struct Ceremony {
    struct Word { float x, y, speed; unsigned glyph; };
    Word words[160]{};
    unsigned wordCount=0;
    float beamHeight=0, beamOpacity=0, beamOrigin=0;
    float trailTime=0;
    uint32_t matrixSeed=0x5e73da1;
    float randomWord();
    void matrix(const Room& r,float t,float dt);
    struct Spark {
        Vec3 pos,color;
        float speed,drift,age;
        float brightness() const { return bounded(fminf(age/3.75f,(15-age)/7.5f)); }
    };
    Spark sparks[200]{};
    unsigned sparkCount=0;
    float nextBatch=0,nextSpark=0;
    void sparkle(const Room& r,float dt,bool spawning);
    // The full-width shot in Elders spans 30 triles at zoom 2.
    static constexpr float wideRadius=400.f/(2*(16.f/3)),beamWidth=5.5625f,beamFloor=26;
    struct Ray {
        float angle, half, speed, age, opacity, length;
    };
    Ray rays[150]{};
    uint32_t random=0xf30171;
    unsigned rayCount=0;
    struct SpinRay {
        float yaw,roll,half,age,length;
    };
    SpinRay streaks[150]{};
    unsigned streakCount=0;
    struct Shard {
        Vec3 origin,direction,axis;
        float speed,yaw;
    };
    Shard shards[128]{};
    // The projected blocks keep their identity while the camera spins.
    // Hold only presentation state during the intentional video freezes.
    struct Faults {
        struct Block {
            int8_t x,y;
            uint8_t width,height,u,v,hidden;
        };
        static constexpr unsigned Capacity=402;
        Block blocks[Capacity]{};
        uint32_t seed=0x5ca7a9;
        unsigned active=0,allocated=0,hold=0,steps=0;
        float rate=1,orbit=0,spread=0;
        float next();
        void animate(unsigned count,float dropout);
        void shatter(const Ceremony& h,float time);
        static unsigned countAt(float time);
    } faults;
    unsigned spinSteps=0;
    Vec3 from{};
    float spin=225, target=0, rotation=0, hover=0;
    float orbit=0, orbitSpeed=0, finalOrbit=0, explosion=0, spread=0;
    float waves[64]{}, nextWave=0, phi=0, dotAngle=0;
    unsigned wave=0;
    unsigned turns=0;
    void addSpin(int direction);
    void summon(float t,float dt);
    float chance();
    void spinRays(float dt);
    void generateCubes();
    void burst(float t,float dt);
};

struct CameraPath {
    Vec3 from{},to{},current{},aim{},center{},offset{};
    float duration=0, angle=0, yaw=0, pause=0;
    float spin=0, phase=0, scale=0, travel=0;
    bool visible=false, hiding=false;
    int nextPage=-1;
    unsigned script=Silent;
    bool returning=false;
};

struct DotLight {
    struct Ray { float length,width,angle,speed,hue,age; };
    Ray rays[48]{};
    unsigned count=0,seed=0x5ca1ab1e;
    float hue=0;
    void step(float dt,float turn);
};

struct Navigation {
    Vec3 center{};
    float time=0,angle=0,target=0,tilt=0,zoom=20,repeat=0;
    float closing=0,paper=0,flip=0,flipTarget=0;
    bool wasMap=false,bookOpen=false;
    static constexpr unsigned Sheets=9; // blank endpaper and eight printed leaves
    float cover=0,pages[Sheets]{},tiltObject=0,yawObject=0;
    unsigned leaf=0;
    uint8_t artifactSequence=0,artifactInputs=0,heartCodes=0;
    static float easePage(float t) { return t*(2-t); }
    bool spread(unsigned index) const {
        if (!bookOpen || cover!=1 || leaf!=index) return false;
        for (unsigned i=0;i<Sheets;++i) if (pages[i]!=(i<index ? 1.f : 0.f)) return false;
        return true;
    }
    void advanceBook() {
        cover=bounded(cover+Tick*(bookOpen ? 1/.875f : -1/.425f));
        for (unsigned j=0;j<Sheets;++j) {
            float duration=.25f+(bookOpen ? 0 : (8-j)*.15f/8);
            pages[j]=bounded(pages[j]+(j<leaf ? Tick : -Tick)/duration);
        }
    }
    Tutorial caption{};
    int level=2,direction=0;
    unsigned version=0,face=0,selection[4]{};
    CubeSelector highlight[2]{};
    float radius() const { return float(80>>level); }
    float appear() const {
        float u=1-bounded(time/.75f);
        return 1-u*u*u;
    }
    float sheet() const { return 1-(1-paper)*(1-paper); }
    float yaw() const { return angle+2*(1-appear()); }
    void title(unsigned anti) {
        constexpr Label tabs[]={Label::MenuCube_CubeShards,Label::MenuCube_Maps,
                                Label::MenuCube_Artifacts,Label::MenuCube_AntiCubes};
        caption.show(face==3 && !anti ? Label::None : tabs[face]);
    }
};

struct GateState {
    static Vec3 marker(unsigned index,unsigned count);
    float close=0, motion=0;
    unsigned lit=0;
    float step() const { return .5f-.5f*cosf(3.14159265f*bounded((motion-.5f)/3)); }
    float light(unsigned i,unsigned count) const {
        float t=bounded(2*close-i/(.666f*count+3.996f));
        return 1-cosf(t*1.57079633f);
    }
};

struct LesserWarp {
    enum Phase : unsigned { Down, Rising, Spinning, Lowering, Accelerating, Whiteout,
                            Braking, Closing, Arriving };
    Phase phase=Down;
    unsigned side=0;
    Vec3 center{};
    float clock=0, time=0, raised=0, angle=0, speed=0, intensity=0, spinVolume=0;
    float white=0, whiteAge=0, black=0;
    bool travelling=false, upHeld=false, major=false;
    unsigned destination=LocationCount;
    float panelTime[4]{};
    Vec3 focus{};
    float fadeDuration() const { return major ? 2.25f : 2.5f; }
    bool hidden() const { return travelling && (phase==Braking || phase==Closing); }
    float rise() const { return .5f-.5f*cosf(raised*float(M_PI/2)); }
    Vec3 origin(Vec3 anchor,bool mask) const;
    struct Particle {
        Vec3 pos, color;
        float age, vy, vz, alpha;
        float brightness() const { return bounded(fminf(age/.6f,(6-age)/5.4f)); }
    };
    Particle particles[400]{};
    unsigned count=0, seed=0x40f4;
    float velocity=1, frequency=1, emitAt=0, nextBatch=0, fade=1;
    void scatter(Vec3 anchor,float dt);
};

struct DoorPreview {
    int node=-1;
    bool skip=true;
    float time=0, phase=0, scale=0, travel=0;
    Vec3 center{}, offset{};
    bool active() const { return node!=-1; }
    bool visible() const { return active() || scale>=.01f; }
};

// Actor numbers are shared with the authored trile and art-object files.
enum BodyKind : unsigned {
    Spring=2, Box=5, Bomb=6, Breakable=7, PermanentWall=8, Vase=9, Watcher=12, Crystal=13,
    BigBomb=16, TntWall=17, Tnt=18, FloorSwitch=27, StickySwitch=29, WeightSwitch=30,
    SuckBlock=31, SpinBlock=34, Pivot=35, LightningPlatform=37, Tombstone=39,
    Valve=44, Fork=45, Geyser=49, Rail=50, Bolt=51, Crumbler=61, Timeswitch=67, WindingPost=68,
    Bookcase=71, Bell=77, RotatingGroup=78, SinkBox=81, Qr=82,
    RotatingArt=100, ClockHand=101, Monolith=102, GiantSkull=103, Raft=104, OwlHead=105, StargateRing=106, MotherCube=107, RailEdge=108, Orrery=109
};
struct BodyPose {
    Vec3 displacement{},angle{},velocity{},eyeOffset{};
    float time=0,amount=0,wait=0;
    int quarter=0,spin=0,slot=-1;
    unsigned stage=0;
    bool hidden=false,disabled=false,dirty=false;
    bool grounded=false,floating=false;
    float raftRadius=0;
    int floor=-1;
    float fuse=-1,blast=-1,rebuild=-1,glitch=-1;
    void rotateArt(const Body& b,float dt) {
        time+=dt;
        angle={b.params[0]*time*float(2*M_PI),b.params[1]*time*float(2*M_PI),
               b.params[2]*time*float(2*M_PI)};
    }
    Vec3 center(const Body& body) const {
        return {body.pos.x+displacement.x,body.pos.y+displacement.y,body.pos.z+displacement.z};
    }
    void place(const Body& body,Vec3 center) {
        shift({center.x-body.pos.x,center.y-body.pos.y,center.z-body.pos.z});
    }
    void enable(bool on) { if (on==disabled) { disabled=!on; dirty=true; } }
    void shift(Vec3 v) {
        if (v.x==displacement.x && v.y==displacement.y && v.z==displacement.z) return;
        displacement=v;
        dirty=true;
    }
};
struct Handling {
    enum Phase { None, Lifting, Holding, Placing, Tossing, Pushing } phase=None;
    int index=-1;
    float time=0;
    bool released=false;
    bool busy() const { return phase==Lifting || phase==Placing || phase==Tossing; }
};
// The same particles are seen by both eyes. Keep the storm's random
// stream independent of puzzles, holes and other gameplay systems.
struct RainSystem {
    struct Drop { Vec3 pos; float age,length,alpha; };
    struct Spray { Vec3 pos,velocity; float age,alpha; };
    static constexpr unsigned Drops=500, Splashes=210;
    Drop drops[Drops];
    Spray spray[Splashes];
    unsigned count=0,splashes=0;
    float remainder=0,distant=0,bolt=0,pan=0;
    Vec3 origin{},right{};
    uint32_t seed=1;
    float unit() {
        seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
        return float(seed&65535)/65536;
    }
    void splash(Vec3 at);
};
struct Mechanisms {
    BodyPose poses[256]{};
    float timers[256]{};
    Vec3 riderStart{},cameraStart{};
    int rider=-1,handle=-1;
    Handling hand{};
    float blockTime=0,orbit=0,watchLift=0;
    bool blockSolved=false,plates=false;
    float injury=0,lightning=0,storm=0,flashAge=1,flashRate=1,flashPower=1;
    unsigned flashes=0;
    Clip damage=Idle;
    bool fatal=false;
    uint32_t seed=0x5c72e8u;
    float chance() {
        seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
        return (seed&65535)/65535.f;
    }
    float turn=0,shake=0,strength=0,waterTarget=0,waterSpeed=0;
    unsigned activated=0,disabled=0,regions=0;
    bool checkpoint=false;
    bool locked() const { return rider>=0 || handle>=0 || hand.busy() || injury>0; }
};

// The gate, summit and reconstruction each own their own time origin.
// Sample randomness on ticks so both eyes see exactly the same geometry.
struct Finale {
    enum Stage : unsigned {
        Off, Rings, Portal, Summit, Capture, Zoom, Flicker, Fill, First, Second,
        Failure, Crash, Smooth, Shine, Exhibit, LastVillage
    } stage=Off;
    static constexpr uint32_t GateFlag=1u<<16;
    Vec3 origin{},camera{};
    int body=-1;
    float time=0, angle=0, last=0, white=0, wash=0, zoom=.5f, glow=0, scale=1, glare=0;
    enum Film : unsigned {
        Wait, Pixelizer, GridWait, GridTurn, GridAlign, GridRise, FractalReveal,
        FractalSpin, AxisAppear, AxisPush, Helix, Strand, Tetra, Align, Pan,
        Rotate, CubeReveal, CubeZoom, DrumZoom, Solo, JumpUp, Splash,
        ZoomOut, Space, Dots, Noise, SwitchOff
    } film=Wait;
    bool hex=false,frozen=false,full=false;
    unsigned pixelStep=1, recycledShells=0;
    // Keep the movie's 720-line timing and the upper LCD's 5:3 framing.
    static constexpr unsigned filmHeight=720, filmWidth=filmHeight*400/240;
    unsigned pixelWidth() const { return filmWidth/pixelStep; }
    unsigned pixelHeight() const { return filmHeight/pixelStep; }
    float stepTime=0,radius=0;
    void cut(Film next) { film=next; stepTime=time=0; }
    unsigned noise=0,lit=0,count=0,light=0,rays=0;
    uint32_t colors[64]{};
    struct Ray { float age=0,angle=0,yaw=0,speed=0,width=0,length=0,light=0; };
    Ray beam[150]{};
    bool controls() const { return stage>=Capture; }
    // The village panorama starts from black after the door transition.
    float villageFade() const {
        if (stage!=LastVillage || film!=Wait || time>=.9375f) return 0;
        float t=time/.9375f;
        return 1-t*t*t;
    }
    bool rebuild() const { return stage>=Zoom && stage<=Shine; }
    void start(Stage next) { stage=next; time=last=angle=0; }
};
namespace audio { enum class Sound : uint16_t; }
struct Game {
    // Events can occur between two audio updates when the display skips
    // a frame. Keep the last twelve with their position at emission.
    struct WorldCue { audio::Sound id; int16_t pitch; float pan,gain; };
    static constexpr unsigned CueCapacity=12;
    WorldCue sounds[CueCapacity]{};
    unsigned soundSequence=0;
    void playAt(audio::Sound id,Vec3 at,float gain=1,float pitch=0);
    Room levels[LocationCount]{};
    ContactBands bands{};
    Story story{};
    Player player;
    Vec3 camera{};
    float skySide=0,skyLast=0,skyStable=0,skyWind=0;
    void moveSky(float dt);
    void wrapHeight();
    struct FirstPerson {
        Vec3 origin{};
        float elapsed=0,blend=0,yaw=0,pitch=0;
        bool active=false,returning=false;
    } sight;
    Vec3 sightPoint() const;
    bool sightStep(Input in,float dt);
    struct Telescope {
        enum Phase { Off,Opening,Viewing,Closing,Release } phase=Off;
        unsigned direction=0;
        int index=-3;
        float age=0,fade=0,remaining=0;
        bool active() const { return phase!=Off; }
        bool visible() const { return active() && phase!=Release; }
        int signal() const;
        int field() const { return remaining<.25f ? 2 : signal(); }
        void advance(float dt);
    } scope;
    bool telescopeStep(Input in,float dt);
    Vec3 lookOrigin{},stickyCenter{};
    bool looking=false, lookReturning=false;
    float closest=0;
    Sun sun;
    Ceremony ritual;
    CameraPath tour;
    DotLight dotLight{};
    Tutorial tutorial{};
    DoorPreview preview{};
    struct Passage {
        int door=-1;
        float glow=0,time=0;
        bool lit=false,opening=false,closing=false;
    } passage;
    void passageStep(float dt);
    bool nearPassage(unsigned i) const;
    bool sealedDoor(unsigned i) const;
    bool enabled(unsigned i) const;
    LesserWarp warp{};
    struct Heart {
        enum Phase { Waiting, Closing, Crumble, Shine, Absent } phase=Waiting;
        float age=0,time=0,wire=1;
        static constexpr Vec3 origin{10,24.5f,10};
        Vec3 center() const { return {origin.x,origin.y+.5f*sinf(.5f*age),origin.z}; }
        float scatter(Vec3 centroid) const {
            if (phase!=Crumble && phase!=Shine) return 0;
            float delay=1-2*centroid.y-centroid.z-centroid.x;
            float t=fmaxf(0,(phase==Shine ? time+7 : time)-delay)*.875f;
            return t*t;
        }
    } heart;
    bool heartCode(uint8_t input);
    bool heartStep(float dt);
    Finale ending{};
    void resetFinale();
    bool finaleStep(float dt);
    void finalRays(float t,float dt);
    void rebuildStep(float dt);
    void finalVillage(float dt);
    bool endingHouse() const { return location==AreaGomezHouseEnd32 || location==AreaGomezHouseEnd64; }
    bool endingVillage() const { return location==AreaVillageville3DEnd32 || location==AreaVillageville3DEnd64; }
    bool endingLevel() const { return location==AreaHexRebuild || endingHouse() || endingVillage(); }
    GateState gates[16]{};
    unsigned gateLights=0, gateFades=0;
    float rumble=0;
    unsigned mailSegment=0;
    float mailTime=0, mailAge=-1, insertAt=0;
    unsigned location = House, portal=0, entry=0;
    struct Crypt {
        unsigned steps=0;
        int from=-1,to=-1;
    } crypt;
    bool useCrypt();
    void emergeCrypt();
    Phase phase = Playing;
    Faraway faraway{};
    bool hasLandscapes=true; // Older SD packs predate vistas.bin.
    Act act = Act::Free;
    float phaseTime = 0, elapsed = 0, clock = 0, fade = 0, actTime = 0;
    float fieldBlend=1;
    float framingFrom=0, framingTime=0;
    bool filmCamera() const;
    bool levelLocksZoom() const { return location==AreaStargate; }
    void tickScene(Input input,float dt);
    float waterfall=-1,inscription=-1;
    struct Patrol {
        Vec3 pos{},heading{};
        unsigned sprite=0,seed=1;
        NpcClips::Action action=NpcClips::Idle;
        float phase=0,progress=0,walked=0,speed=1,timer=0,flight=0;
        bool left=false,behind=false;
        unsigned view=4,lastFlightFrame=0;
        unsigned cel(const Room& r,unsigned clip) const {
            return phase>=r.length(clip) ? r.clips[clip].count-1 : r.atTime(clip,phase);
        }
        unsigned next() {
            seed=seed*1664525u+1013904223u;
            return seed>>8;
        }
    };
    Patrol patrols[NpcClips::Limit]{};
    bool elder(const Sprite& s) const {
        return location==Village && s.type==Npc && s.npc()==story.elder;
    }
    bool delivering(const Sprite& s) const {
        return elder(s) && mailAge>=0 && mailAge<insertAt+14.5f;
    }
    void resetNpcs();
    void updateNpcs(float dt);
    struct OwlState {
        enum Phase { Hidden,FlyingIn,Landing,Perched,Calling,Departing,FlyingOut } phase=Hidden;
        int sprite=-1;
        Vec3 pos{},heading{};
        unsigned clip=0;
        float age=0,speed=0,call=0;
        bool left=false;
    };
    OwlState owls[4]{};
    int owlAnimation=-1,owlCall=-1;
    int ghost=-1;
    float ghostOpacity=0;
    unsigned roostCount=0;
    int owlIndex() const;
    unsigned owlCount() const { return __builtin_popcount((history.global>>4)&15); }
    void resetOwls();
    void updateOwls(float dt);
    void finishOwl(unsigned i);
    void openRoost();
    float npcOpacity(unsigned index) const;
    const OwlState& owlState(const Sprite& s) const { return owls[location==AreaOwl ? s.npc() : 0]; }
    bool atWaterfall() const { return location==Waterfall || location==AreaWaterfallAlt; }
    int page=-1, speaker=-1, turnDir=0, queuedTurn=0;
    unsigned pendingSpeech=Silent;
    float speakerTarget=0;
    float pageTime=0, promptAt=0;
    LetterViewer letter{};
    const char16_t* letterText=u"";
    float turnTime=0,viewTurn=0;
    bool lockDoor = false;
    // EnterTunnel first walks to the axis of the scripted volume, then
    // interpolates only depth for the two-quarter-turn camera transition.
    bool enteringTunnel=false;
    PipeRide pipe{};
    Vec3 tunnelFrom{},tunnelTo{};
    bool mailRead=false, metElder=false, fez=false, dotDone=false;
    Flow flow;
    float playTime=0;
    // The test runner supplies a repeatable calendar origin. A regular
    // session uses the hardware clock even across suspend and restart.
    uint32_t replayEpoch=0;
    uint32_t calendar() const;
    float clockSeconds() const;
    unsigned transitions = 0, falls = 0, turns=0;
    struct Checkpoint {
        Vec3 pos{};
        unsigned side=0;
        bool behind=false,ready=false;
    } checkpoint;
    Vec3 safe{};
    unsigned safeSide=0;
    bool safeBackground=false;
    float safeTime=0, motionTime=0, recovery=0, reloadFade=0;
    bool drowned=false;
    bool submergedLanding() const {
        return room().info.liquid && safe.y+Player::Height*.5f<room().water-.25f;
    }
    float hurtOpacity() const;
    float deathFade() const;
    Progress progress{};
    WorldHistory history{};
    struct BlackHoles {
        struct Glitch {
            Vec3 offset[3]{};
            float age=0;
            uint8_t mirror=0,visible=0;
        } image[16]{};
        int captive=-1;
        float time=0,buzz=0;
        bool enabled=false;
        uint32_t seed=1;
        float chance() {
            seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
            return (seed&65535)/65536.f;
        }
    } holes;
    uint32_t holeSeed=0;
    bool mandatoryHoles() const;
    void resetHoles();
    bool stepHoles(float dt);
    int intersectHole() const;
    struct Appearance {
        enum Phase : uint8_t { None, Reveal, Replace, Vanish } phase=None;
        float age=0;
        bool flash=false;
        bool incoming() const { return phase==Reveal; }
        bool active() const { return phase!=None; }
        bool locked() const { return active() && (phase!=Replace || age<=2); }
    };
    struct SecretState {
        Appearance exhibits[17]{};
        Vec3 positions[16]{};
        unsigned moved=0,waiting=0,clocks=0,waitingBonus=0;
        int fork=-1,signal=-1;
        float signalTime=0,volume=0,pan=0,music=1,flash=0;
        uint8_t local[16]{};
        Vec3 bonusPos{};
        unsigned bonus=0;
        float age=0, red=0, ticking=0;
        uint8_t turns[16]{};
        unsigned bellHits[4]{}, lastHit=4, stacked=0;
        float sinceHit=100, bellTime=0, strikeIn=0;
        Vec3 angle{},velocity{};
    } puzzle;
    void secretStep(float dt);
    void noteTurn(int direction);
    bool inPattern(const Secret& s) const;
    bool projectedVolume(Vec3 low,Vec3 high,unsigned sides) const;
    void solvePattern(unsigned j);
    void startAppearance(unsigned i,Appearance::Phase mode,bool flash=false);
    Vec3 spawnCenter(Vec3 p) const;
    void signalStep(float dt);
    void awardCode(unsigned level,unsigned slot);
    bool clockOpen(unsigned index) const;
    bool bellStep(Input in,float dt);
    void triggerPath(unsigned group,bool instant=false,bool reverse=false);
    void markAliases(unsigned level,unsigned index);
    void resetPuzzle();
    Mechanisms machines;
    RainSystem rain{};
    Atmosphere air{};
    void atmosphereStep(float dt);
    void resetMechanisms();
    void orbitStep(float dt);
    void rainStep(float dt);
    struct CodeDisplay {
        struct Lamp { float up=0,down=0,idle=0,light=0; bool on=false; };
        Lamp lamps[36]{};
    } panel;
    void codeDisplayStep(unsigned key,float dt);
    void parkRails(unsigned entrance);
    void railStep(unsigned index,bool rider,float dt);
    void settleWater();
    void entryActions();
    void scriptRegions();
    void moveNut(unsigned index,float dt);
    // Elapsed milliseconds of the current CMYKave song. One beat per
    // step of the 16-bit pattern, with continuity across connecting doors.
    unsigned crystalMs=0;
    void crystals(unsigned milliseconds,bool initial=false);
    void syncBodies();
    int standingOn() const;
    void storeTurn(unsigned i);
    void resetBlocks();
    void resetHazards();
    void detonate(unsigned i);
    void injure(Clip action,bool repel=false);
    bool hazardStep(float dt,int support);
    void watchStep(float dt,int support);
    void clearWall(unsigned i);
    bool blockStep(Input in,float dt,int support);
    void carryStep(float dt);
    void moveBlock(unsigned i,float dt,int support);
    void updatePlates(float dt,int support);
    bool slotsMatch() const;
    void blockPuzzle(float dt);
    void socketStep(unsigned i,float dt);
    void releaseBlock(bool toss);
    bool stonesAligned() const;
    void operateHandle(unsigned i,Input input,float dt);
    void windPost(unsigned i,float height);
    void dispatch(unsigned trigger,unsigned source);
    void execute(const ScriptAction& action);
    void spinBody(unsigned i,float dt,int support);
    bool mechanismStep(Input input,float dt);
    Inventory inventory{};
    Overlay overlay=Overlay::None;
    Navigation nav{};
    bool nodeVisited(unsigned i) const {
        return story.nodes[i].level<LocationCount && known(story.nodes[i].level);
    }
    bool complete(unsigned i) const;
    unsigned completedNodes() const {
        unsigned count=0;
        for (unsigned i=0;i<story.nodeCount;++i) count+=complete(i);
        return count;
    }
    void mapStep(Input in);
    void cubeStep(Input in);
    Reward effect=Reward::None;
    Collector collector{};
    float rewardSpin=0, rewardLift=0, returnView=0;
    bool assembling=false;
    Vec3 effectPos{};
    Vec3 chestCamera{};
    float effectTime=0;
    unsigned acquired=0, event=0, revision=0, cursor=0, mapSide=0;
    unsigned pending=0;
    uint8_t combination[16]{};

    Room& room() { return levels[location]; }
    const Room& room() const { return levels[location]; }
    // Only the two opening atlases contain the BIOS image. The 32-cube
    // restart keeps the simulation in HEX_REBUILD until the title appears.
    const Room& displayRoom() const {
        return act==Act::Restart && location!=Elders ? levels[Village] : room();
    }
    const Page* speech() const { return page<0 ? nullptr : &story.pages[page]; }
    bool lastPage() const;
    unsigned interaction(int* actor=nullptr) const;
    Pose pose(unsigned i) const;
    bool turning() const { return turnDir!=0; }
    bool canRotate() const;
    bool cinematic() const { return scope.active() || holes.captive>=0 || ending.controls() || act!=Act::Free || page>=0 || pendingSpeech || overlay!=Overlay::None || busy() || warp.travelling ||
                                    enteringTunnel || pipe.phase!=PipeRide::Off || player.sinking || player.clip==LetGoTomb; }
    bool warpStep(Input input,float dt);
    void arriveByWarp();
    unsigned warpDestination(unsigned side) const;
    bool hubStep(bool pressed,float dt);
    bool tryTunnel();
    bool pipeStep(Input in,float dt);
    void crossTunnel(float dt);
    bool summoned() const { return act>=Act::Warp && act<=Act::Shatter; }
    bool glasses() const { return (history.global&WorldHistory::Plus)!=0; }
    float glassesOpacity() const {
        if (!glasses()) return 0;
        if (act==Act::HatFall || act==Act::Burst) return 1;
        return act==Act::Yay ? bounded(1-actTime) : 0;
    }
    bool eldersStep(Input input,float dt);
    void eldersCamera();
    float zoom() const;
    float targetZoom() const;
    float pixelsPerUnit() const;
    float hexOpacity() const;
    float skyFade() const {
        if (location!=Elders || act<Act::Beam) return 0;
        return act==Act::Beam ? sineEase(actTime/5) : 1;
    }
    float hatStep() const;
    Vec3 hat() const;
    float glitch() const;
    float angle() const;
    float drawAngle() const;
    float flash() const;
    Vec3 gem() const;
    Vec3 hero() const;
    Vec3 dot() const;
    void spiral(float dt);
    void dotPan(int nextPage);
    void dotScript(unsigned group,int nextPage);
    void moveDot(float dt);
    void updateDot(float dt);
    bool linked() const;
    void reset(bool sameVisit=false);
    void markGround();
    void rememberCheckpoint();
    void respawn(bool restart=false);
    void moveEnvironment(float dt);
    bool busy() const;
    bool presenting() const {
        return effect==Reward::Map || effect==Reward::Heart || effect==Reward::Anti || effect==Reward::Key || effect==Reward::Cube;
    }
    float rewardStep() const { return bounded(.6f+effectTime*.25f); }
    unsigned receivedBits() const { return inventory.bits-collector.flying; }
    // BitDoorState reads CubeShards + SecretCubes. A part in flight or an
    // eighth part in the victory sequence has not awarded a cube yet.
    unsigned awardedGold() const {
        unsigned total=receivedBits()/8;
        return total && (collector.assemble || assembling) ? total-1 : total;
    }
    unsigned doorCubes() const { return awardedGold()+inventory.anti; }
    Vec3 collectorPos() const;
    Vec3 floatingItem(unsigned index) const;
    void updateCollector(float dt);
    void present(Reward what,Vec3 pos,unsigned index);
    float opening() const { return bounded((effectTime-1)*.25f); }
    float lidStep() const;
    bool known(unsigned level) const { return progress.knows(level); }
    bool taken(unsigned index) const { return progress.collected[location]&(1u<<index); }
    bool available(unsigned index) const;
    bool open(unsigned index) const;
    bool unlocked(unsigned index) const;
    void recount();
    void visit();
    void hint(unsigned group);
    void feedback(Reward reward,Vec3 pos);
    void collect(unsigned index);
    int chest() const;
    void checkItems();
    void checkSecret(uint8_t input);
    bool useDoor(unsigned index);
    float doorSwing() const {
        return .5f-.5f*cosf(3.14159265f*bounded((effectTime-1)/1.25f));
    }
    void approachDoor(float dt);
    bool adventureStep(Input in,float dt);
    bool menuStep(Input in);
    void clearSceneState(bool sameVisit=false);
    void change();
    void resume(bool tutorialDone);
    void newGame();
    void tick(Input input, float dt = Tick);
    void simulate(Input input,float dt);
    void updatePreview(float dt);
    void updateGates(float dt);
    Vec3 gateOffset(unsigned i) const;
    void beginDoor(unsigned index=0);
    void follow(float dt,Input input={});
    void updateTips(float dt,Input in);
    void deliver(float dt);
    Vec3 capsule() const;
    void turn(int direction, float dt);
    void enter(Act next);
    void approachSpeaker(unsigned group,int actor);
    void walkToSpeaker(float dt);
    void talk(unsigned group, int actor=-1);
    bool storyStep(Input input, float dt);
};

} // namespace fez
