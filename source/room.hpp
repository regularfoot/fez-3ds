#pragma once
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include "flow.hpp"

namespace fez {

constexpr float Tick = .017f;
enum Location : unsigned {
#define LEVEL(id,file,asset,name) id,
#include "levels.inc"
#undef LEVEL
    LocationCount
};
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
constexpr unsigned PageSize=65532, PageCount=12;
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
struct Tunnel { Vec3 low, high; uint32_t mask; };
enum Object : unsigned { Static, Windmill=17, LesserGate, Hexahedron=19, PaperMap, Moving,
                         GoldMesh=40, AntiMesh, KeyMesh, HatMesh, CubeMesh, Lid, Recess=64 };
enum ItemKind : unsigned { GoldBit=4, Chest=22, WholeCube=23, SmallKey=25, AntiCube=59, TreasureMap=66 };
struct Door {
    uint32_t id, side, target, targetDoor, lock, flags;
    float left,right,bottom,top,depth;
    float center() const { return (left+right)*.5f; }
    bool key() const { return lock==255; }
    bool far() const { return flags&1; }
    unsigned tiles() const { return (flags>>1)&255; }
    bool gate() const { return lock && !key(); }
    float gateDepth() const { return depth+int16_t(flags>>16)/32.f; }
    bool hinged() const { return tiles() && (!lock || key()); }
};
struct Item {
    uint16_t kind;
    uint8_t contained,variant;
    uint32_t side,motion;
    Vec3 pos;
    unsigned actor() const { return kind==Chest ? contained : kind; }
    bool looseGold() const { return kind==GoldBit || kind==WholeCube; }
};
struct Motion { float lift, seconds, offset; };
struct Secret {
    Vec3 low,high;
    uint32_t item,length;
    uint8_t code[16];
};
struct Wall { float nx, nz; };
// The four views face the camera towards the level from +Z, +X, -Z, -X.
// Collider ranges follow screen right; depth increases towards the camera.
struct Projection { uint32_t first, count, climb, climbs; };
struct Platform {
    float lo, hi, y, depth;
    uint8_t kind,surface,motion,height;
    float base;
    uint16_t thickness,flags;
    bool solid() const { return kind!=2; }
    bool thin() const { return flags&1; }
    bool maskOnly() const { return flags&4; }
    float halfDepth() const { return thickness/64.f; }
    float front() const { return depth+halfDepth(); }
    float bottom() const { return y-height/16.f; }
};
struct Supports {
    const Platform *data;
    unsigned size;
    float maxWidth;
    bool rear=false;
    const Platform* begin() const { return data; }
    const Platform* end() const { return data+size; }
    Supports contacts(float lo,float hi) const;
    const Platform* nearest(float x,float y) const;
    const Platform* floorAt(float x,float y,float depth,float previousY) const;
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
    bool vine() const { return actor==15; }
    // Ladder tops are landings. Vines end where the player's hands can reach.
    float limit() const { return vine() ? fmaxf(bottom,top-.75f) : top; }
};
struct Sprite { uint32_t type, idle, walk, talk, id; Vec3 pos; float dx, dz, speed; };
struct Horizon {
    uint32_t count,flags;
    float baseX,wind,baseHeight,stepY,stepX,scrollX,scrollY,spacing,windParallax,windDistance;
    bool tiled() const { return flags&1; }
    bool continuous() const { return flags&2; }
};
static_assert(sizeof(Horizon)==48,"sky layout");
static_assert(sizeof(Header)==168 && sizeof(Vertex)==16 && sizeof(Frame)==12 && sizeof(Platform)==28
              && sizeof(Batch)==44 && sizeof(Climbable)==24 && sizeof(Sprite)==44 && sizeof(Door)==44
              && sizeof(Item)==24 && sizeof(Motion)==12 && sizeof(Secret)==48, "file layout");

// Keep collision and animation tables for the complete graph in ordinary
// memory. GPU buffers are shared by all rooms and are filled on demand.
template<class T, unsigned Capacity> struct Table {
    T* data=nullptr;
    Table()=default;
    Table(const Table&)=delete;
    Table& operator=(const Table&)=delete;
    ~Table() { free(data); }
    bool read(FILE* f, unsigned n) {
        free(data);
        data=nullptr;
        if (!n) return true;
        if (n>Capacity) return false;
        data=static_cast<T*>(malloc(n*sizeof(T)));
        return data && fread(data,sizeof(T),n,f)==n;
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
    unsigned side=0;
    Table<Wall,64> walls;
    Table<Platform,65536> platforms;
    Table<Sequence,128> clips;
    Table<Frame,2048> frames;
    Table<Batch,3072> batches;
    Table<Climbable,256> climbs;
    Table<Sprite,128> sprites;
    Table<Door,16> doors;
    Table<Item,8> items;
    Table<Motion,8> motions;
    Table<Secret,4> secrets;
    Table<Tunnel,16> tunnels;
    float duration[128]{};
    float offsets[9]{};
    Vec3 flyover{};
    Vec3 gateOrigin{};
    Horizon sky{};
    unsigned warpTarget=LocationCount;
    long meshOffset=0;
    float minimumY=0, maxWidth=0;
    unsigned previousZoom=2;

    bool read(FILE* file);
    bool outside() const { return info.flags&1; }
    bool toxic() const { return info.liquid==Lava || info.liquid==Sewer; }
    float waterline() const { return info.water-(toxic() ? .25f : .5f); }
    bool rotatable() const { return !(info.flags&2); }
    bool pan() const { return info.flags&4; }
    bool fixed() const { return info.flags&16; }
    bool hasFlyover() const { return info.flags&64; }
    bool hiddenDot() const { return info.flags&128; }
    bool hasGate() const { return info.flags&4096; }
    bool hasLayers() const { return info.flags&8192; }
    bool lesserGate() const { return hasGate() && warpTarget!=info.location; }
    // The source scripts specify pixels per trixel at 720p. Preserve the
    // vertical field of view on 240 lines and use the full 400-pixel width.
    unsigned zoom() const { return info.flags&8 ? previousZoom : (info.flags>>8)&15; }
    // At 3:2 magnification each outdoor trixel spans exactly three
    // samples per axis on the 2x supersampled target. Camera motion
    // snaps to whole LCD pixels so this sampling phase stays fixed.
    static constexpr float OutdoorZoom=4.5f;
    float fieldZoom() const {
        // Seven-trile rooms occupy 224 lines at 2x. The taller interiors
        // use 26 pixels per trile to fit all nine rows on the 240-line LCD.
        if (!outside()) return zoom()==5 ? 6.f : zoom()==4 ? 26.f*3/16 : float(zoom());
        return !fixed() && !pan() ? OutdoorZoom : float(zoom());
    }
    unsigned front() const { return info.front; }
    Supports supports(unsigned view) const {
        return {platforms.data+views[view].first,views[view].count,maxWidth};
    }
    Supports supports() const { return supports(side); }
    Supports collision(bool background) const {
        auto plane=supports(background ? side^2 : side);
        plane.rear=background;
        return plane;
    }
    float frontAt(float x,float y) const;
    float across(Vec3 pos) const {
        float a=(side&1) ? -pos.z : pos.x;
        return (side&2) ? -a : a;
    }
    float depth(Vec3 pos) const {
        float d=(side&1) ? pos.x : pos.z;
        return (side&2) ? -d : d;
    }
    static Vec3 unproject(unsigned view,float along, float height, float layer) {
        if (view&2) { along=-along; layer=-layer; }
        return (view&1) ? Vec3{layer, height, -along} : Vec3{along, height, layer};
    }
    Vec3 point(float x,float y,float z) const { return unproject(side,x,y,z); }
    const Frame& frame(unsigned clip, unsigned number) const;
    float length(unsigned clip) const { return duration[clip]; }
    unsigned atTime(unsigned clip, float seconds) const;
    bool bare(Clip clip) const {
        bool before=info.location<=Village || (info.location>=School2D && info.location<=Elders);
        return before && clip!=Victory && clip!=WithFez;
    }
    unsigned count(Clip clip) const { return gomez.ranges[bare(clip)][clip].count; }
    const Frame& frame(Clip clip,unsigned number) const {
        return gomez.cel(bare(clip),clip,number).frame;
    }
    float length(Clip clip) const { return gomez.duration[bare(clip)][clip]; }
    unsigned atTime(Clip clip,float seconds) const;
    int entrance(unsigned volume) const;
    Vec3 doorway(unsigned index=0) const;
    Vec3 itemPos(unsigned i) const;
    void movePlatforms(float elapsed);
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
    bool jumpHeld=false;
};

struct Player {
    static constexpr float Radius=.3125f, Height=.9375f;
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
    void animate(const Room& room,const Input& input,float dt,bool wasGrounded);
    float ignoreHeight = -1000;
    bool grounded = true, left = false, background = false;
    Clip clip = Wakeup;
    unsigned frameIndex = 0;
    int climbing=-1, hanging=-1, corner=0;
    unsigned gripSide=0, motion=0, surface=0;
    float regrab=0, grace=0, jumpQueue=0, departure=0;
    float windup=0, sinceJump=1, runTime=0, airLimit=3.39575f;
    bool freeFall=false,descending=false,landing=false;
    bool sinking=false;
    float stroke=0, splashAge=1, immersion=0, splashSpeed=0;
    Vec3 splashPos{};
    bool swimming() const { return clip==Tread || clip==Swim; }
    bool swimStep(const Room& room,Input input,float dt);
    Vec3 hoistFrom{}, hoistTo{};

    void reset(const Room& room);
    void tick(const Room& room, Input input, float dt);
    bool atDoor(const Room& room) const;
    int door(const Room& room) const;
    int nearbyClimb(const Room& room, float direction) const;
    bool climbStep(const Room& room, Input input, float dt);
    bool ledgeStep(const Room& room, Input input, float dt);
    void hold(const Room& room, const Platform& tile, float x, int edge);
    void rotateGrip(const Room& room);
    bool pulling() const { return clip==Hoist || clip==PullFront || clip==PullCorner; }
    bool turnAllowed() const;
    void detach(Input input, bool jump);
    void launch(float factor);
    void hugWalls(const Room& room);
    void determineBackground(const Room& room);
    void moveHorizontal(float move,float dt);
    void pose(Clip next);
};

enum Speech : unsigned { Silent, Letter, Sign, Elder, Arrival, HexHello, HexGift, DotIntro, HexEnd,
    FirstBit, FirstCube, GateOpen, Treasure, KeyFound, Locked, MapFound, AntiFound, WorldMap,
    CoreTour, InventoryHelp, SecretPassage, MapHelp };
inline bool dotSpeech(unsigned group) {
    return group==DotIntro || (group>=FirstBit && group<=MapHelp);
}
enum class Act { Free, Meeting, Warp, Rise, Greeting, Beam, Matrix, Gift, Disappear,
                 BeamGrow, HatFall, Burst, Yay, FirstTurn, Shatter, Restart,
                 DotSpiral, DotTour, Delivery, DotPan };
struct Page {
    uint32_t group, focus, topLines;
    char16_t name[24], upper[4][48];
    float promptDelay() const;
    bool zu() const { return group==HexHello || group==HexGift || group==HexEnd; }
    bool below() const { return zu(); }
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
    Shot letterPath[16]{};
    Page pages[384]{};
    bool waitBefore[384]{};
    uint32_t nodeCount=0;
    MapNode nodes[160]{};
    bool read(FILE* file);
    int find(unsigned group) const;
};
static_assert(sizeof(Page)==444 && sizeof(Volume)==24, "story layout");
struct Pose { Vec3 pos; unsigned clip; bool left; };

static_assert(LocationCount<=MaxLevels,"progress capacity");
struct Inventory {
    unsigned bits=0, keys=0, anti=0, maps=0;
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
enum class Reward { None, Bit, Cube, Chest, Key, Map, Secret, Anti, OpeningDoor, Denied };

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
    static constexpr float beamWidth=5.5625f, beamFloor=26;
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
    bool wasMap=false;
    Tutorial caption{};
    int level=2,direction=0;
    unsigned version=0,face=0,selection[4]{};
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
    bool travelling=false, upHeld=false;
    bool hidden() const { return travelling && (phase==Braking || phase==Closing); }
    float rise() const { return .5f-.5f*cosf(raised*float(M_PI/2)); }
    Vec3 origin(Vec3 anchor,bool mask) const;
    struct Particle {
        Vec3 pos, color;
        float age, vy, vz, alpha;
        float brightness() const { return bounded(fminf(age/.6f,(6-age)/5.4f)); }
    };
    Particle particles[200]{};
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

struct Game {
    Room levels[LocationCount]{};
    Story story{};
    Player player;
    Vec3 camera{};
    float skySide=0,skyLast=0,skyStable=0,skyWind=0;
    void moveSky(float dt);
    Vec3 lookOrigin{},stickyCenter{};
    bool looking=false, lookReturning=false;
    float closest=0;
    Sun sun;
    Ceremony ritual;
    CameraPath tour;
    DotLight dotLight{};
    Tutorial tutorial{};
    DoorPreview preview{};
    LesserWarp warp{};
    GateState gates[16]{};
    unsigned gateLights=0, gateFades=0;
    float rumble=0;
    unsigned mailSegment=0;
    float mailTime=0, mailAge=-1, insertAt=0;
    unsigned location = House, portal=0, entry=0;
    Phase phase = Playing;
    Act act = Act::Free;
    float phaseTime = 0, elapsed = 0, clock = 0, fade = 0, actTime = 0;
    float fieldBlend=1;
    int page=-1, speaker=-1, turnDir=0, queuedTurn=0;
    float pageTime=0, promptAt=0;
    LetterViewer letter{};
    const char16_t* letterText=u"";
    float turnTime=0;
    bool lockDoor = false;
    // EnterTunnel first walks to the axis of the scripted volume, then
    // interpolates only depth for the two-quarter-turn camera transition.
    bool enteringTunnel=false;
    Vec3 tunnelFrom{},tunnelTo{};
    bool mailRead=false, metElder=false, fez=false, dotDone=false;
    Flow flow;
    float playTime=0;
    unsigned transitions = 0, falls = 0, turns=0;
    Vec3 safe{};
    unsigned safeSide=0;
    bool safeBackground=false;
    float safeTime=0, motionTime=0, recovery=0;
    Progress progress{};
    Inventory inventory{};
    Overlay overlay=Overlay::None;
    Navigation nav{};
    bool nodeVisited(unsigned i) const {
        return story.nodes[i].level<LocationCount && known(story.nodes[i].level);
    }
    bool complete(unsigned i) const;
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
    uint8_t nextLine[128]{};

    Room& room() { return levels[location]; }
    const Room& room() const { return levels[location]; }
    const Page* speech() const { return page<0 ? nullptr : &story.pages[page]; }
    bool lastPage() const;
    unsigned interaction(int* actor=nullptr) const;
    Pose pose(unsigned i) const;
    bool turning() const { return turnDir!=0; }
    bool canRotate() const;
    bool cinematic() const { return act!=Act::Free || page>=0 || overlay!=Overlay::None || busy() || warp.travelling ||
                                    enteringTunnel || player.sinking || player.clip==LetGoTomb; }
    bool warpStep(Input input,float dt);
    void arriveByWarp();
    bool tryTunnel();
    void crossTunnel(float dt);
    bool summoned() const { return act>=Act::Warp && act<=Act::Shatter; }
    bool eldersStep(Input input,float dt);
    void eldersCamera();
    float zoom() const;
    float hexOpacity() const;
    float skyFade() const {
        if (location!=Elders || act<Act::Beam) return 0;
        return act==Act::Beam ? sineEase(actTime/5) : 1;
    }
    float hatStep() const;
    Vec3 hat() const;
    float glitch() const;
    float angle() const;
    float flash() const;
    Vec3 gem() const;
    Vec3 hero() const;
    Vec3 dot() const;
    void spiral(float dt);
    void dotPan(int nextPage);
    void moveDot(float dt);
    void updateDot(float dt);
    bool linked() const;
    void reset();
    void markGround();
    void respawn();
    void moveEnvironment(float dt);
    bool busy() const;
    bool presenting() const {
        return effect==Reward::Map || effect==Reward::Anti || effect==Reward::Key || effect==Reward::Cube;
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
    void clearSceneState();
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
    void talk(unsigned group, int actor=-1);
    bool storyStep(Input input, float dt);
};

} // namespace fez
