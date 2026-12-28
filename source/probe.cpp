#ifdef FEZ_DIAGNOSTICS
#include "probe.hpp"
#include "lcd_sample.hpp"
#include "render.hpp"
#include "input_tape.hpp"
#include "benchmark.hpp"
#include "watch.hpp"
#include "audio.hpp"
#include <string.h>

namespace fez::probe {
namespace {
u8 *front, *rightEye;
const u8* bottomPage;
unsigned submissions=0, repeatedBuffer=0;
Mode active;
bool referenceFrames=false,forceMono=false;
bool biomes=false,lateBiomes=false,scaleCheck=false,haloTest=false;
constexpr unsigned ScaleAreas[]={House3D,World,Nature,IndustrialCity,AreaCmy,AreaSewerHub};
constexpr unsigned ScaleSpan=144;
constexpr unsigned ScaleSteps=Store::MaxScale-Store::OriginalScale+1;
constexpr unsigned ScaleFrames=ScaleSpan*(sizeof(ScaleAreas)/sizeof(ScaleAreas[0]))*ScaleSteps;
InputTape path;
unsigned steps=0, reward=0;
FILE* pageLog;
bool filming=false,filmStereo=false,filmEveryTick=false,filmError=false;
unsigned filmStart=0;
bool skipToFilm=false,marksOnly=false,logOnly=false;
FILE* traceLog=nullptr;
unsigned traceEvents=0;
FILE* film;
u32* runs=nullptr;
audio::Mix currentMix,lastMix;
constexpr unsigned climbStart=1500, lapStart=climbStart+2200, lapFrames=440;
constexpr unsigned storyClimb=633;
u32 initialFree;
unsigned seen=0;
unsigned homeStart=0, villageStart=0, returnStart=0, pageStart=0;
unsigned deliveryFrames=0,letterWait=0,neighborWait=0;
int lastPage=-1;
// Top LCD captures are one transfer behind the simulation. Keep the actual
// pose for that buffer so the host can check moving sprites against XNB.
struct Display {
    Vec3 camera, pos;
    unsigned clip, index;
    bool left;
    int page;
    float angle,pixels;
} shown{};

void capture(const char* label, bool bottom=false, bool right=false) {
    if (logOnly) return;
    // Read top only after C3D_FRAME_SYNCDRAW has completed the previous transfer.
    static u8 copy[400*240*3];
    unsigned size=(bottom ? 320 : 400)*240*3;
    const u8* src=bottom ? bottomPage : right ? rightEye : front;
    if (!src) return;
    if (!bottom) GSPGPU_InvalidateDataCache(right ? rightEye : front,size);
    const volatile u8* pixels=src;
    for (unsigned i=0; i<size; ++i) copy[i]=pixels[i];
    char path[80];
    snprintf(path,sizeof(path),"sdmc:/fez-%s%s.raw",label,right ? "-right" : "");
    FILE* f=fopen(path,"wb");
    if (f) { fwrite(copy,1,size,f); fclose(f); }
}

void compactLcd(unsigned level,unsigned value,unsigned tick,bool first,bool measureLight) {
    if (!logOnly || !front) return;
    FILE* file=fopen("sdmc:/fez-lcd.bin",first ? "wb" : "ab");
    if (!file) return;
    static LcdSample sample;
    for (unsigned eye=0;eye<(rightEye ? 2u : 1u);++eye) {
        u8* lcd=eye ? rightEye : front;
        GSPGPU_InvalidateDataCache(lcd,400*240*3);
        size_t bytes=sample.measure(lcd,level,value,tick,eye,measureLight,level==AreaCmy);
        if (fwrite(&sample,1,bytes,file)!=bytes) break;
    }
    fclose(file);
}

void event(const Game& game, unsigned frame, const char* text) {
    // Keep diagnostic SD traffic bounded on long, unattended hardware runs.
    // Two events at frame zero (start and load) share a single CSV header.
    const bool first=traceEvents==0;
    FILE* f=traceLog ? traceLog : fopen("sdmc:/fez-trace.csv",first ? "w" : "a");
    if (!f) return;
    ++traceEvents;
    if (first) fprintf(f,"frame,event,level,phase,transitions,falls,x,y,z,atDoor,clip,linearFree,"
                          "cameraX,cameraY,drawX,drawY,drawClip,drawFrame,drawLeft,"
                          "act,page,fez,dot,side,turns,stereo,cameraZ,drawZ,drawPage,drawAngle,grounded,"
                          "bits,keys,anti,maps,reward,menu,climbing,hanging,ride,"
                          "hearts,artifacts,gold,owls,flags,screen,actTime,screenTime\n");
    const auto& p=game.player;
    fprintf(f,"%u,%s,%u,%u,%u,%u,%.4f,%.4f,%.4f,%d,%u,%lu,%.7f,%.7f,%.7f,%.7f,%u,%u,%d,"
              "%u,%d,%d,%d,%u,%u,%d,%.7f,%.7f,%d,%.7f,%d,%u,%u,%u,%u,%u,%u,%d,%d,%u,"
              "%u,%u,%u,%u,%u,%u,%.6f,%.6f\n",
            frame,text,game.location,unsigned(game.phase),game.transitions,game.falls,
            p.pos.x,p.pos.y,p.pos.z,int(p.atDoor(game.room())),unsigned(p.clip),
            (unsigned long)linearSpaceFree(),shown.camera.x,shown.camera.y,shown.pos.x,shown.pos.y,
            shown.clip,shown.index,int(shown.left),unsigned(game.act),game.page,game.fez,
            game.dotDone,game.room().side,game.turns,int(rightEye!=nullptr),shown.camera.z,
            shown.pos.z,shown.page,shown.angle,p.grounded,game.inventory.bits,game.inventory.keys,
            game.inventory.anti,game.inventory.maps,unsigned(game.effect),unsigned(game.overlay),
            p.climbing,p.hanging,p.motion,game.inventory.hearts,game.inventory.artifacts,
            game.completedNodes(),game.owlCount(),unsigned(game.history.global),unsigned(game.flow.screen),
            game.actTime,game.flow.time);
    if (logOnly) {
        traceLog=f;
        if (!(traceEvents%64)) fflush(f);
    } else fclose(f);
}
} // namespace

void submitted(const u8* page) {
    if (bottomPage==page) ++repeatedBuffer;
    bottomPage=page;
}

// Only an explicit diagnostic replay records frames. Read the completed
// RGB8 transfer, not the physical desktop or any other application.
void trackSound(const audio::Mix& msg) {
    if (filming) currentMix=msg;
}

static bool writeEye(u8* pixels) {
    constexpr unsigned size=400*240*3;
    GSPGPU_InvalidateDataCache(pixels,size);
    unsigned n=0;
    u32 start=0,last=0;
    for (unsigned i=0;i<size;i+=3) {
        u32 value=pixels[i]|(pixels[i+1]<<8)|(pixels[i+2]<<16);
        if (value==last && i-start<256*3) continue;
        if (i>start) runs[n++]=last|(((i-start)/3-1)<<24);
        last=value;
        start=i;
    }
    runs[n++]=last|(((size-start)/3-1)<<24);
    return fwrite(&n,4,1,film)==1 && fwrite(runs,4,n,film)==n;
}

static void filmFrame(unsigned frame,Mode mode) {
    static_assert(sizeof(audio::Mix)==sizeof(float)*audio::Tracks+268,"audio record layout");
    if (filmError) return;
    if (!frame) {
        runs=(u32*)malloc(400*240*sizeof(u32));
        film=fopen("sdmc:/fez-film.bin","wb");
        unsigned samples=mode==Adventure ? 400 : 408;
        // FZM2 stores every tick for checking subpixel movement, including
        // consecutive left/right LCD transfers. FZM1 stores every other tick.
        u32 data[4]={filmEveryTick ? 0x324d5a46u : 0x314d5a46u,
                     samples,filmStereo ? 2u : 1u,sizeof(audio::Mix)};
        if (!runs || !film || fwrite(data,sizeof(data),1,film)!=1) filmError=true;
        return;
    }
    if (fwrite(&lastMix,sizeof(lastMix),1,film)!=1) { filmError=true; return; }
    if ((filmEveryTick || (frame&1)) &&
        (!front || !writeEye(front) || (filmStereo && !writeEye(rightEye ? rightEye : front))))
        filmError=true;
}

static void checkLowerScreen(unsigned frame) {
    ++submissions;
    if (!pageLog) pageLog=fopen("sdmc:/fez-pages.txt","wb");
    // Sample the actual front and back pages during rapid dialog changes.
    auto* page=(frame&1) ? bottomPage : gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,nullptr,nullptr);
    if (!(frame&1) && page==bottomPage) ++repeatedBuffer;
    unsigned hash=2166136261u;
    for (unsigned i=0;i<320*240*3;++i) hash=(hash^page[i])*16777619u;
    if (pageLog) fprintf(pageLog,"%u,%08x,%u\n",submissions,hash,repeatedBuffer);
}

bool reference() { return referenceFrames; }
static bool fromStart=false,fromBoot=false,useJournal=false;
bool fresh() { return fromStart; }
bool boot() { return fromBoot; }
bool journal() { return active==Expedition && fromBoot && useJournal; }

bool skipDraw(unsigned frame) {
    // Keep every input and fixed physics tick. Only omit the lead-in to
    // explicitly trimmed expedition footage. Warm both buffers and audio.
    if (marksOnly) return !path.drawWindow(frame);
    return skipToFilm && frame && frame+180<filmStart && frame+180<steps;
}
Mode requested() {
    scaleCheck=lateBiomes=biomes=haloTest=false;
    bench::reset(false);
    resetProbeViews();
#ifdef FEZ_ATLAS_TEST
    // Load only the embedded cold-boot route. Never switch to a real save
    // slot or inherit an unrelated diagnostic config on the user's card.
    if (R_FAILED(romfsInit()) || !path.open("romfs:/atlas.bin") || path.version!=3)
        return Off;
    logOnly=marksOnly=fromBoot=true;
    steps=path.total;
    return active=Expedition;
#endif
#ifdef FEZ_PHYSICS_TEST
    logOnly=true;
    bench::reset(true);
    return active=Speed;
#endif
    FILE* f=fopen("sdmc:/fez-test.cfg","rb");
    if (!f) return Off;
    char mode[32]={};
    if (fgets(mode,sizeof(mode),f)) mode[strcspn(mode,"\r\n")]=0;
    fclose(f);
    traceEvents=0;
    size_t n=strlen(mode);
    logOnly=n>4 && !strcmp(mode+n-4,"-log");
    if (logOnly) mode[n-4]=0;
    if (char* suffix=strstr(mode,"-film")) {
        // Optionally capture only the end of a long ordinary input replay.
        if (char* begin=strchr(suffix,'@')) {
            filmStart=unsigned(strtoul(begin+1,nullptr,10));
            *begin=0;
        }
        filming=true;
        filmEveryTick=!strcmp(suffix,"-film3d60") || !strcmp(suffix,"-film60");
        filmStereo=!strcmp(suffix,"-film3d") || !strcmp(suffix,"-film3d60");
        *suffix=0;
    }
    if (char* suffix=strstr(mode,"-raw")) {
        referenceFrames=true;
        *suffix=0;
    }
    if (char* suffix=strstr(mode,"-mono")) {
        forceMono=true;
        *suffix=0;
    }
    if (!strcmp(mode,"endings")) return active=Endings;
    if (!strcmp(mode,"gates")) return active=Gateways;
    if (!strcmp(mode,"grips")) return active=Grips;
    if (!strcmp(mode,"survey")) return active=Survey;
    if (!strcmp(mode,"interiors")) return active=InteriorViews;
    if (!strcmp(mode,"view-return")) return active=ViewReturn;
    if (!strcmp(mode,"parlor-view")) return active=ParlorView;
    if (!strcmp(mode,"glasses")) return active=Glasses;
    if (!strcmp(mode,"selectors")) return active=Selectors;
    if (!strcmp(mode,"titles")) return active=Titles;
    if (!strcmp(mode,"speed")) { bench::reset(true); return active=Speed; }
    haloTest=!strcmp(mode,"halo-transition");
    scaleCheck=haloTest || !strcmp(mode,"scale-check");
    if (scaleCheck) return active=Rooms;
    lateBiomes=!strcmp(mode,"biomes-late");
    biomes=lateBiomes || !strcmp(mode,"biomes");
    if (biomes || !strcmp(mode,"rooms")) return active=Rooms;
    if (!strcmp(mode,"capture")) return Capture;
    if (!strcmp(mode,"route")) return Route;
    if (!strcmp(mode,"stress")) return Stress;
    if (!strcmp(mode,"story")) return Adventure;
    if (!strcmp(mode,"intro")) return Intro;
    if (!strcmp(mode,"startup")) return active=Startup;
    if (!strcmp(mode,"light")) return LightCheck;
    if (!strcmp(mode,"pages")) return active=Pages;
    if (!strcmp(mode,"world-skip") && filming && filmStart) skipToFilm=true;
    // Only the explicit cold-boot mode writes the isolated test saves.
    // Other controller tapes retain the original in-memory behaviour.
    bool savedMarks=!strcmp(mode,"world-save-marks") && !filming;
    useJournal=!strcmp(mode,"world-save") || savedMarks;
    marksOnly=savedMarks || (!strcmp(mode,"world-marks") && !filming);
    if (skipToFilm || useJournal || marksOnly || !strcmp(mode,"world")) {
        if (!path.open("sdmc:/fez-run.bin")) return Off;
        steps=path.total;
        fromStart=path.version==2;
        fromBoot=path.version==3;
        if (!useJournal || fromBoot) return active=Expedition;
        path.close();
    }
    return Off;
}

static unsigned startupPass=0,freeTicks=0;
static bool startupDone=false;
float depth(unsigned frame, Mode mode) {
    if (forceMono) return 0;
    if (mode==ViewReturn || mode==ParlorView || mode==InteriorViews || mode==Glasses || mode==Selectors ||
        mode==Survey || mode==Titles || mode==Grips) return 1;
    if (mode==Speed) return bench::slider();
    if (mode==Startup) {
        if (startupPass<2) return float(startupPass);
        return bounded((60.f-fabsf(float(frame%160)-80))/60.f);
    }
    frame-=deliveryFrames;
    if (mode==Endings || mode==Rooms || mode==Gateways || mode==Pages || mode==Expedition || mode==LightCheck || mode==Intro) return 1;
    if (mode!=Adventure || frame<162 || (frame>=388 && frame<398)) return 0.f;
    if (frame<178 || (frame>=393 && frame<406)) return .5f;
    return 1.f;
}

// Walk to the letter box and talk to a resident. Only the keys vary in these
// replays; collision, automatic story triggers and door locks stay enabled.
static void storyInput(unsigned frame, const Game& game, u32& down, u32& held) {
    if (frame<storyClimb+144) {
        if (frame>=205 && frame<233) held=KEY_DRIGHT;
        if (frame>=255 && frame<390) held=KEY_DUP;
        if (frame>=420 && frame<442) held=KEY_DRIGHT;
        if (frame==463) down=KEY_X;
        if (frame==480) down=KEY_A;
        if (frame==570) down=KEY_B;
        if (frame>=522 && frame<548) held=KEY_DRIGHT;
        if ((frame==599 || frame==614 || frame==629 || frame==644) && game.speech()) down=KEY_B;
        if (frame>=650 && frame<698) held=KEY_DLEFT;
    } else if (game.speech()) {
        // A speech on the way home may be triggered by picking up the
        // bit on the landing. Pause the input timeline until B closes it.
        if (villageStart && game.location==World) ++villageStart;
        unsigned delay=filming ? (game.speech()->zu() ? 67 : 68+game.speech()->topLines*20) : 13;
        if (frame>=pageStart+delay) down=KEY_B;
    } else if (game.act==Act::FirstTurn && game.ritual.turns<4 &&
               game.actTime>4.35f+.91f*game.ritual.turns && !game.turning()) {
        down=KEY_R;
    } else if (game.location==House3D && !villageStart) {
        if (!homeStart) homeStart=frame;
        unsigned t=frame-homeStart;
        if (t>=156 && t<316 && (t-156)%40==0) down=KEY_L;
        if (t>=328 && t<356) held=KEY_DRIGHT;
        if (t>=382 && t<406) held=KEY_DUP;
    } else if (game.location==World && game.dotDone) {
        if (!villageStart) villageStart=frame;
        unsigned t=frame-villageStart;
        if (t>=60 && t<240 && (t-60)%45==0) down=KEY_R;
        if (t==260) down=KEY_L;
        if (t>=300 && t<322) held=KEY_DRIGHT;
        if (t>=350 && t<372) held=KEY_DLEFT;
        // Continue around the back. Climb, jump from the vines, turn in
        // mid-air and land on the side platform four blocks above the street.
        if (t==410 || t==596 || t==925) down=KEY_L;
        if (t>=450 && t<461) held=KEY_DLEFT;
        if (t>=485 && t<565) held=KEY_DUP;
        if (t==580) down=KEY_A;
        if ((t>=620 && t<662) || (t>=820 && t<919 && game.player.pos.z<37.65f)) held=KEY_DLEFT;
        if (t==722 || t==765) { down=KEY_A; held=KEY_DDOWN; }
        if ((t==724 || t==767) && game.player.clip==Lower) down=held=KEY_DDOWN;
        if (t>=965 && t<1003 && game.player.pos.x<30.30f) held=KEY_DRIGHT;
        if (t>=1020 && t<1035) held=KEY_DUP;
    } else if (game.location==House3D && game.phase==Playing && !returnStart) {
        returnStart=frame;
    }
}

void rightStick(unsigned frame,Mode mode,circlePosition& pos) {
    if (mode==LightCheck && frame>=260 && frame<340) pos={143,16};
}

static unsigned menuPass=0;
static void introKeys(const Game& g,u32& down,u32& held) {
    auto& f=g.flow;
    auto at=[&](float t){ return f.time>=t && f.time<t+Tick; };
    switch (f.screen) {
        case Screen::Fez: if (at(1.7f)) down=KEY_START; break;
        case Screen::Slots: if (at(1.05f)) down=KEY_A; break;
        case Screen::Main:
            if (!menuPass && at(.8f)) held=KEY_DDOWN;
            if (menuPass==2 && at(.8f)) held=KEY_DUP;
            if (at(1.35f)) down=KEY_A;
            break;
        case Screen::Options:
            if (menuPass==0 && at(.65f)) down=KEY_A;
            if (menuPass==1 && (at(.25f) || at(.45f))) held=KEY_DDOWN;
            if (menuPass==1 && at(.7f)) down=KEY_A;
            if (menuPass==2 && at(.5f)) down=KEY_B;
            break;
        case Screen::Controls:
            if (at(1.35f)) { down=KEY_B; menuPass=1; }
            break;
        case Screen::Audio:
            if (at(.31f)) held=KEY_DLEFT;
            if (at(1.f)) { down=KEY_B; menuPass=2; }
            break;
        case Screen::Play:
            if (menuPass==2 && at(3.2f)) down=KEY_START;
            break;
        case Screen::Pause: if (at(1.f)) { down=KEY_B; menuPass=3; } break;
        default: break;
    }
}

// Three clean starts via real menu input and disk-backed slots in an
// isolated directory. Run in mono, fixed stereo and with a moving slider.
static void startupKeys(const Game& g,u32& down,u32& held) {
    auto& f=g.flow;
    auto at=[&](float t){ return f.time>=t && f.time<t+Tick; };
    switch (f.screen) {
        case Screen::Fez: if (at(1.f)) down=KEY_START; break;
        case Screen::Slots:
            if (at(.25f) && f.choice!=startupPass) held=KEY_DDOWN;
            if (at(.55f) && f.choice==startupPass) down=KEY_A;
            break;
        case Screen::Main:
            if (f.slot!=startupPass) {
                if (at(.3f)) down=KEY_B;
            } else {
                if (at(.25f) && !f.choice) held=KEY_DDOWN;
                if (at(.55f) && f.choice==1) down=KEY_A;
            }
            break;
        case Screen::ConfirmNew: if (at(.35f)) down=KEY_A; break;
        case Screen::Play:
            if (g.location==House) {
                unsigned n=unsigned(f.time/Tick+.5f);
                if (n>=160 && n<185) held=KEY_DRIGHT;
                if (n==252) held=KEY_DUP;
            } else if (g.location==Village && g.phase==Playing && g.act==Act::Free) {
                ++freeTicks;
                if (freeTicks>=20 && freeTicks<44) held=KEY_DRIGHT;
                if (freeTicks==96) {
                    if (startupPass==2) startupDone=true;
                    else down=KEY_START;
                }
            }
            break;
        case Screen::Pause:
            if (at(1.2f)) held=KEY_DUP;
            if (at(1.5f) && f.choice==3) down=KEY_A;
            break;
        case Screen::ConfirmReturn:
            if (at(.35f)) { ++startupPass; freeTicks=0; down=KEY_A; }
            break;
        default: break;
    }
}

static void startupRecord(const Game& g,unsigned frame) {
    auto& f=g.flow;
    auto at=[](float now,float t){ return now>=t && now<t+Tick; };
    const char* label=nullptr;
    if (f.screen==Screen::Flight && at(f.time,3.f)) label="grid";
    if (f.screen==Screen::Zoom && at(f.time,3.f)) label="zoom";
    if (f.screen==Screen::Zoom && at(f.time,5.75f)) label="near";
    if (f.screen==Screen::Play && g.location==House && at(f.time,2.5f)) label="awake";
    if (g.act==Act::Delivery) {
        if (at(g.actTime,.4f)) label="door";
        if (at(g.actTime,4.f)) label="up";
        if (at(g.actTime,15.f)) label="down";
    }
    if (f.screen==Screen::Play && freeTicks==1) label="control";
    if (f.screen==Screen::Play && freeTicks==85) label="walk";
    if (!label) return;
    char name[32];
    snprintf(name,sizeof(name),"boot-%u-%s",startupPass,label);
    event(g,frame,name);
    capture(name);
    capture(name,false,true);
    if (f.writeError || !f.store.sequence[startupPass]) event(g,frame,"save-error");
}

// Tick the real controllers between sampled frames. Only the two fixtures
// (gate arrival and summit) inject coordinates. No file in the save
// directory is opened, even when the titles switch to the end credits.
namespace {
#include "ending_probe.inc"
}
constexpr unsigned SurveyFrames=14;
static unsigned interiors[LocationCount],interiorCount;
// The LCD transfer lags one tick. Leave 14 full ticks for the renderer
// before sampling each fixed hour, even on the first frame in a new room.
// The long pass leaves time for two-second rifts, speech, rain and
// independent rays. Its four samples fall on ticks 83,119,155 and 191.
constexpr unsigned GateFrames=40, GatePanels=20;
unsigned skyWarmup() { return lateBiomes ? 48 : 0; }
unsigned skyFrames() { return lateBiomes ? 36 : 15; }
constexpr unsigned hours[]={12,18,0,6};
unsigned roomFrames() { return biomes ? skyWarmup()+skyFrames()*4 : 16; }
unsigned biomeHour(unsigned frame) {
    unsigned local=frame%roomFrames();
    return hours[local<skyWarmup() ? 0 : (local-skyWarmup())/skyFrames()];
}
constexpr unsigned GateScenes[]={Nature,AreaGraveyardGate,AreaSewerHub,IndustrialHub,AreaZuCityRuins};
static void gateScene(Game& g,unsigned frame,u32& down,u32& held) {
    unsigned id=frame/GateFrames;
    if (frame%GateFrames==0 && id<=GatePanels) {
        g.newGame();
        for (auto h:GateScenes) g.progress.visit(h);
        g.fez=g.dotDone=true;
        g.location=id==GatePanels ? unsigned(Nature) : GateScenes[id/4];
        g.entry=0;
        g.reset();
        auto& r=g.room();
        r.side=id%4;
        auto at=r.gatePanel();
        g.player.pos=r.point(r.across(at),at.y-2,r.depth(at)+2);
        g.player.pose(Idle);
        g.markGround();
        g.camera=g.warp.focus=at;
        g.lockDoor=false;
    }
    if (id<GatePanels && frame%GateFrames==10) down=KEY_R;
    if (frame==GateFrames*GatePanels+12) down=held=KEY_DUP;
}
// Renderer stress fixture only. Sweep the entry in each selected area,
// including those where story progression normally prevents use of the
// glasses. The "glasses" controller replay tests the actual activation.
void survey(unsigned frame,Game& game) {
    unsigned k=frame%SurveyFrames;
    if (!k || (active==Survey && !game.room().outside())) return;
    auto& s=game.sight;
    s.active=true;
    s.returning=false;
    s.elapsed=.45f;
    s.origin=game.camera;
    s.blend=k==1 ? .5f : 1;
    s.yaw=k<2 ? 0 : (k-2)*float(M_PI/4);
    s.pitch=k<2 ? 0 : k<10 ? .58f : -.42f;
}

void keys(unsigned frame, Mode mode, Game& game, u32& down, u32& held) {
    down=held=0;
    if (mode==Titles) {
        unsigned k=frame%372;
        if (!k) {
            game.flow.fake=frame>=372;
            game.flow.show(Screen::Fez);
        }
        if (k==76) down=held=KEY_START;
        return;
    }
    if (mode==ViewReturn || mode==ParlorView || mode==InteriorViews || mode==Selectors || mode==Glasses ||
        mode==Survey || mode==Grips) {
        const unsigned village=World;
        auto start=[&](unsigned location) {
            game.newGame();
            game.flow.show(Screen::Play);
            game.location=location;
            game.entry=0;
            game.fez=game.dotDone=game.metElder=game.mailRead=true;
            game.reset();
            game.sun.hour=15.5f;
            game.lockDoor=false;
            game.progress.visit(location);
            game.history.global|=WorldHistory::FirstPerson;
            game.progress.hints|=1u<<MapHelp;
        };
        if (mode==ViewReturn) {
            // Walk past the mailbox, let the camera settle, then look
            // around. Lock the time of day to compare static stonework.
            if (!frame) start(village);
            game.sun.hour=12;
            if (frame>=15 && frame<65) held=KEY_DRIGHT;
            // Repeat without LCD readback, to isolate the actual draw cost
            // and ensure a second entry can reuse the same room data.
            unsigned k=frame>=556 ? frame-400 : frame;
            if (k==156 || k==239) down=held=KEY_ZL;
            if (k>=188 && k<225) held=KEY_DRIGHT;
        } else if (mode==InteriorViews) {
            if (!frame) {
                interiorCount=0;
                for (unsigned i=0;i<LocationCount;++i) {
                    const auto& r=game.levels[i];
                    if (!r.outside() && r.rotatable() && r.info.walls) interiors[interiorCount++]=i;
                }
            }
            if (interiorCount && !(frame%SurveyFrames)) start(interiors[frame/SurveyFrames]);
        } else if (mode==ParlorView) {
            // Walk from the door to the fireplace, put on the glasses,
            // inspect the base, pan past the table and return to play.
            if (!frame) start(Parlor);
            if (frame>=15 && frame<38) held=KEY_DRIGHT;
            if (frame==100 || frame==365) down=held=KEY_ZL;
            if ((frame>=165 && frame<182) || (frame>=253 && frame<328)) held=KEY_DRIGHT;
            if (frame>=183 && frame<207) held=KEY_DDOWN;
            if (frame>=236 && frame<253) held=KEY_DUP;
        } else if (mode==Grips) {
            unsigned k=frame%180,n=frame/180;
            if (n<2) {
                if (!k) {
                    start(village);
                    auto& r=game.room();
                    auto& p=game.player;
                    r.side=0;
                    p.pos={n ? 31.64f : 35.36f,n ? 34.f : 35.f,35.5f};
                    p.grounded=false;
                    p.climbing=n ? 0 : 5;
                    p.gripSide=0;
                    p.pose(Climb);
                    game.camera=p.pos;
                    game.camera.y+=1;
                }
                if (k>=16 && k<68) held=n ? KEY_DLEFT : KEY_DRIGHT;
                if (k>=88 && k<156) held=n ? KEY_DRIGHT : KEY_DLEFT;
            } else {
                if (!k) {
                    start(Nature);
                    auto& r=game.room();
                    r.side=2;
                    auto& p=game.player;
                    p.background=false;
                    p.hold(r,r.platforms[1705],-8.2454f,0);
                    game.camera={6.3354f,10.73066f,13.7738f};
                }
                if (k>=40 && k<60) held=KEY_DLEFT;
                if (k==72 || k==101) down=held=KEY_R;
                if (k==135 || k==161) down=held=KEY_L;
            }
        } else if (mode==Survey) {
            if (!(frame%SurveyFrames)) start(frame/SurveyFrames);
        } else if (mode==Selectors) {
            unsigned k=frame%60,n=frame/60;
            if (!k) {
                start(village);
                if (n<2) game.flow.show(n==0 ? Screen::Main : Screen::Slots,n==0 ? 1 : 0);
            }
            // Let the game draw its live background before the cube freezes it.
            if (n>=2 && k==3) {
                    game.overlay=Overlay::Inventory;
                    game.nav={};
                    game.nav.time=1;
                    game.nav.face=n-1;
                    game.nav.angle=game.nav.target=float(n-1);
                    game.inventory.maps=1;
                    game.inventory.artifacts=1;
                    game.inventory.mapOrder[0]=0;
                    game.inventory.artifactOrder[0]=0;
            }
            if (k==8 || k==32) down=held=(k==8 && n>=2) ? KEY_DRIGHT : KEY_DDOWN;
            if (k==46) down=held=KEY_DUP;
        } else {
            const unsigned locations[]={village,Nature,Waterfall,AreaMineWrap,AreaLava,AreaObservatory};
            unsigned k=frame%180;
            if (!k) start(locations[frame/180]);
            if (k==15 || k==150) down=held=KEY_ZL;
            if (k>=50 && k<75) held=KEY_DDOWN;
            if (k>=82 && k<113) held=KEY_DRIGHT;
            if (k>=116 && k<148) held=KEY_DUP;
        }
        return;
    }
    if (mode==Speed) { bench::input(frame,game,down,held); return; }
    if (mode==Gateways) { gateScene(game,frame,down,held); return; }
    if (mode==Endings) { endingFixture(game,frame); return; }
    if (mode==Rooms) {
        if (scaleCheck) {
            unsigned k=frame%ScaleSpan,j=frame/ScaleSpan;
            if (!k) {
                game.newGame();
                game.flow.show(Screen::Play);
                game.flow.store.worldScale=haloTest ? Store::MinScale+2*(j/2) : Store::OriginalScale+j%ScaleSteps;
                game.location=haloTest ? (j%2 ? AreaSewerHub : AreaCmy) : ScaleAreas[j/ScaleSteps];
                game.entry=0;
                game.fez=game.dotDone=game.metElder=game.mailRead=true;
                game.reset();
                game.lockDoor=false;
                game.progress.visit(game.location);
                game.history.global|=WorldHistory::FirstPerson;
                game.progress.hints|=1u<<MapHelp;
            }
            game.sun.hour=12;
            if (k==19 || k==57) down=held=KEY_ZL;
            if (k==99) down=held=KEY_R;
            return;
        }
        // Renderer smoke test only. The Expedition tape runner never
        // changes rooms or player coordinates on the player's behalf.
        if (frame%roomFrames()==0) {
            unsigned l=frame/roomFrames();
            game.location=l;
            game.entry=0;
            game.fez=game.dotDone=l!=House && l!=Village && !(l>=School2D && l<=Elders);
            game.reset();
            if (biomes) {
                // A forced Mac load begins at the authored spawn. A deeper
                // exit in SEWER_START or SEWER_TO_LAVA would lower the liquid
                // for this comparison even though we never took that exit.
                const auto& r=game.room();
                if (r.info.liquid && game.player.pos.y+.5f<=r.water && r.info.spawn.y+.5f>r.water) {
                    game.player.pos=r.info.spawn;
                    game.markGround();
                }
                if (l==AreaDrum) {
                    // This room is usually entered by the finale. A direct
                    // load uses the left-hand landing in the Mac game.
                    game.room().side=3;
                    game.player.pos={5.9375f,10,15.5f};
                    game.camera={5.9375f,11.80208f,15.5f};
                    game.markGround();
                }
                game.settleWater();
            }
            game.progress.visit(l);
        }
        if (biomes) game.sun.hour=biomeHour(frame);
        else if (frame%roomFrames()==6) down=KEY_R;
        return;
    }
    if (mode==Startup) { startupKeys(game,down,held); return; }
    if (mode==Pages) return;
    if (mode==Intro) { introKeys(game,down,held); return; }
    if (mode==LightCheck) {
        if (frame>=430 && frame<532) held=KEY_DRIGHT;
        if (frame>=619 && frame<721) held=KEY_DLEFT;
        return;
    }
    // Recorded paths contain every tick, including non-interactive shots,
    // pauses and menu navigation. Only legacy scripted runs stop the clock.
    if (mode==Expedition) {
        if (frame<steps) {
            auto step=path[frame];
            if (game.replayEpoch) game.replayEpoch+=step.slept();
            held=step.buttons();
            down=held&~(frame ? path[frame-1].buttons() : 0);
        }
        return;
    }
    if (game.flow.screen!=Screen::Play) {
        if (game.flow.screen==Screen::Fez && game.flow.time>1.5f) down=KEY_A;
        return;
    }
    if (game.act==Act::Delivery) { ++deliveryFrames; return; }
    frame-=deliveryFrames;
    if (filming && mode==Adventure && game.speech() &&
        ((frame==480 && letterWait++<270) || (frame==599 && neighborWait++<98))) {
        ++deliveryFrames;
        return;
    }
    if (mode==Adventure) {
        if (frame<storyClimb+144 || frame>=storyClimb+1540) {
            storyInput(frame,game,down,held);
            return;
        }
        frame+=climbStart-storyClimb;
    }
    if (frame==196) { down=KEY_R; held=KEY_Y; }
    if (frame==232) down=KEY_L;
    if (frame>=270 && frame<298) held=KEY_DRIGHT;
    if (frame==322) down=KEY_A;
    if (frame==412) down=KEY_B;
    if (frame==420) down=KEY_A;
    if (frame==490) { down=KEY_R; held=KEY_Y; }
    if (frame==523) down=KEY_B;
    if (frame==533) { down=KEY_A; held=KEY_CPAD_DOWN; }
    if (frame==535 && game.player.clip==Lower) down=held=KEY_CPAD_DOWN;
    if (mode==Capture) return;
    if (frame>=593 && frame<621) held=KEY_DRIGHT;
    if (frame>=648 && frame<796) held=KEY_DUP;
    if (frame>=800 && frame<918) held=KEY_DRIGHT;
    if (frame==944) down=KEY_A;
    if (frame>=1040 && frame<1212) held=KEY_DLEFT;
    if (frame>=1240 && frame<1294) held=KEY_DRIGHT;
    if (frame>=1320 && frame<1476) held=KEY_CPAD_UP;
    if ((mode!=Stress && mode!=Adventure) || frame<climbStart) return;
    // Take the high path on the second visit, with only button inputs.
    if (frame<lapStart) {
        unsigned t=frame-climbStart;
        struct Hold { unsigned start, end; u32 key; };
        static constexpr Hold holds[]={
            {0,14,KEY_DUP}, {323,402,KEY_DRIGHT}, {426,516,KEY_DUP},
            {537,595,KEY_DLEFT}, {612,735,KEY_DUP}, {838,924,KEY_DUP},
            {939,992,KEY_DRIGHT}, {1100,1140,KEY_DRIGHT}, {1190,1230,KEY_DRIGHT},
            {1280,1324,KEY_DLEFT}, {1366,1456,KEY_DLEFT},
            {1995,2017,KEY_DLEFT}, {2050,2064,KEY_DUP}
        };
        static constexpr unsigned jumps[]={144,232,747,838,1015,1100,1190,1280,1480};
        static constexpr unsigned drops[]={1570,1608,1690,1750,1828,1885,1924};
        for (auto h:holds) if (t>=h.start && t<h.end) held=h.key;
        for (auto jump:jumps) if (t==jump) down=KEY_A;
        for (auto drop:drops) {
            if (t==drop) { down=KEY_A; held=KEY_DDOWN; }
            if (t==drop+2 && game.player.clip==Lower) down=held=KEY_DDOWN;
        }
        if (t==1565) down=KEY_B;
        return;
    }
    // Eight more round trips, without changing positions or scene IDs.
    unsigned t=(frame-lapStart)%lapFrames;
    if (t<14 || (t>=276 && t<290)) held=KEY_DUP;
    if (t>=144 && t<184) held=KEY_DRIGHT;
    if (t>=207 && t<247) held=KEY_DLEFT;
}

static void recordStory(unsigned frame, const Game& game) {
    auto eyes=[&](const char* name, bool bottom=false) {
        event(game,frame,name);
        capture(name);
        if (rightEye) capture(name,false,true);
        if (bottom) {
            char label[48];
            snprintf(label,sizeof(label),"bottom-%s",name);
            capture(label,true);
        }
    };
    if (game.page!=lastPage) {
        pageStart=frame;
        lastPage=game.page;
    }
    if (game.speech() && frame==pageStart+8) {
        char name[24];
        snprintf(name,sizeof(name),"text-%02d",game.page);
        eyes(name,true);
    }
    switch (frame) {
        case 158: eyes("flat-room"); break;
        case 170: eyes("half-room"); break;
        case 188: eyes("stereo-room"); break;
        case 387: eyes("stereo-street"); break;
        case 396: eyes("flat-street"); break;
        case 404: eyes("half-street"); break;
        case 457: eyes("mailbox",true); break;
        case 566: eyes("neighbor",true); break;
        case storyClimb+464: eyes("stereo-ladder"); break;
        case storyClimb+736: eyes("stereo-vine"); break;
    }
    auto moment=[&](Act a,float seconds) {
        return game.act==a && game.actTime>=seconds && game.actTime<seconds+Tick;
    };
    if (moment(Act::Warp,6.6f)) eyes("wire");
    if (moment(Act::Warp,18.3f)) eyes("warp");
    if (moment(Act::Rise,1.95f)) eyes("summon");
    if (moment(Act::Rise,6.4f)) eyes("elevated");
    if (moment(Act::Beam,7.37f)) eyes("beam");
    if (moment(Act::Matrix,7.57f)) eyes("matrix");
    if (moment(Act::BeamGrow,5.1f)) eyes("arch");
    if (moment(Act::HatFall,6.2f)) eyes("falling-fez");
    if (moment(Act::HatFall,17.92f)) eyes("gift");
    if (moment(Act::Burst,2.1f)) eyes("rays");
    if (moment(Act::Yay,.8f)) eyes("victory");
    if (moment(Act::FirstTurn,.75f)) eyes("wearing-fez",true);
    if (moment(Act::FirstTurn,4.2f)) eyes("rotate-tip",true);
    if (moment(Act::FirstTurn,4.55f)) eyes("first-turn");
    if (moment(Act::Shatter,.07f)) eyes("fragments");
    if (moment(Act::Shatter,1.36f)) eyes("shatter");
    if (moment(Act::Shatter,12.21f)) eyes("faults");
    if (moment(Act::Restart,4.2f)) eyes("reboot");
    if (moment(Act::DotSpiral,4.f)) eyes("dot");
    if (moment(Act::DotSpiral,9.f)) eyes("spiral");
    if (moment(Act::DotSpiral,16.3f)) eyes("arrival");
    if (moment(Act::DotPan,.8f)) {
        char name[32];
        snprintf(name,sizeof(name),"pan-%u",unsigned(game.story.pages[game.tour.nextPage].focus));
        eyes(name);
    }
    if (homeStart && !villageStart) {
        switch (frame-homeStart) {
            case 140: eyes("home3d",true); break;
            case 169: eyes("home-spin"); break;
            case 187: eyes("home-left"); break;
            case 227: eyes("home-back"); break;
            case 267: eyes("home-right"); break;
            case 317: eyes("home-front"); break;
            case 378: eyes("home-exit",true); break;
        }
    }
    if (villageStart) {
        switch (frame-villageStart) {
            case 54: eyes("world",true); break;
            case 72: eyes("rotate-east"); break;
            case 96: eyes("east3d"); break;
            case 117: eyes("rotate-south"); break;
            case 141: eyes("south3d"); break;
            case 162: eyes("rotate-west"); break;
            case 186: eyes("west3d"); break;
            case 207: eyes("rotate-north"); break;
            case 242: eyes("north3d"); break;
            case 320: eyes("side-run"); break;
            case 402: eyes("side-stop"); break;
            case 528: eyes("back-vines"); break;
            case 571: eyes("back-grip",true); break;
            case 592: eyes("vine-jump"); break;
            case 608: eyes("turn-in-air"); break;
            case 646: eyes("rotated-jump"); break;
            case 713: eyes("rotated-landing"); break;
            case 878: eyes("side-sprint"); break;
            case 1015: eyes("world-door",true); break;
        }
    }
    if (returnStart && frame==returnStart+18) eyes("home-again",true);
}

void record(unsigned frame, Mode mode, const Game& game) {
    if (filming && frame>=filmStart) {
        watch::mark(watch::Film,game);
        filmFrame(frame-filmStart,mode);
    }
    watch::mark(watch::Trace,game);
    if (!frame) {
        initialFree=linearSpaceFree();
        event(game,frame,"start");
    }
    if (journal()) {
        static unsigned serial=0;
        static bool failed=false;
        const auto& flow=game.flow;
        if (!frame) serial=flow.store.sequence[0];
        if (flow.writeError && !failed) {
            event(game,frame,"save-error");
            failed=true;
        }
        if (serial!=flow.store.sequence[0]) {
            serial=flow.store.sequence[0];
            char label[32];
            snprintf(label,sizeof(label),"save-%u",serial);
            event(game,frame,label);
        }
    }
    if (game.transitions!=seen) {
        seen=game.transitions;
        event(game,frame,"switch");
    }
    if (mode==Grips) {
        unsigned k=frame%180,n=frame/180;
        if ((n<2 && (k==1 || k==16 || k==17 || k==33 || k==49 || (k>=58 && k<=64) ||
                     k==81 || (k>=88 && k<=91) || k==125 || k==157 || k==175)) ||
            (n==2 && (k==1 || k==6 || k==13 || k==21 || k==34 || k==47 || k==58 ||
                      k==68 || k==83 || k==100 || k==116 || k==133 || k==155 || k==179))) {
            char label[32];
            snprintf(label,sizeof(label),"grip-%u-%03u",n,k);
            event(game,frame,label);
            capture(label); capture(label,false,true);
        }
        return;
    }
    if (mode==Survey || mode==InteriorViews) {
        unsigned k=frame%SurveyFrames;
        if (!k) event(game,frame,"load");
        // Account for the one-frame delay of the LCD readback.
        if (mode==InteriorViews ? (k>=3 && k<=10) || k==12 :
            game.room().outside() && (k==3 || k==7 || k==11)) {
            char label[32];
            snprintf(label,sizeof(label),mode==InteriorViews ? "inside-%03u-%02u" : "survey-%03u-%02u",
                     mode==InteriorViews ? game.location : frame/SurveyFrames,k);
            event(game,frame,label);
            capture(label); capture(label,false,true);
        }
        return;
    }
    if (mode==Titles) {
        static unsigned pulse=0;
        // The LCD transfer contains the image submitted one tick earlier.
        unsigned k=frame%372;
        if (k && (k%12==0 || k==76 || k==370 || pulse)) {
            char label[32];
            snprintf(label,sizeof(label),"logo-%u-%03u-%u",frame/372,k,pulse);
            event(game,frame,label);
            capture(label); capture(label,false,true);
        }
        pulse=game.flow.logo.frames;
        return;
    }
    if (mode==ViewReturn) {
        // The LCD and screenSamples() refer to the same previous draw.
        // Transfer 266 is the first orthographic image after the dolly.
        u64 readback=0;
        if (frame==156 || frame==238 || frame==265 || frame==266 || frame==267 ||
            frame==269 || frame==282 || frame==296 || frame==328 || frame==418 || frame==546) {
            const auto begin=svcGetSystemTick();
            char label[32];
            snprintf(label,sizeof(label),"exit-%03u-%u",frame,screenSamples());
            event(game,frame,label);
            // The wire protocol uses fixed image names. Keep AA metadata
            // in the trace so the same files work on SD and via Wi-Fi.
            snprintf(label,sizeof(label),"exit-%03u",frame);
            capture(label);
            if (!forceMono) capture(label,false,true);
            readback=svcGetSystemTick()-begin;
        }
        recordViewTiming(frame,readback);
        return;
    }
    if (mode==ParlorView) {
        if (frame==10 || (frame>=33 && frame<=39) || frame==99 || frame==101 ||
            frame==116 || frame==140 || frame==183 || frame==210 || frame==235 ||
            (frame>=248 && frame<=328 && frame%4==0) || frame==364 || frame==380 || frame==395) {
            char label[32];
            snprintf(label,sizeof(label),"parlor-%03u",frame);
            event(game,frame,label);
            capture(label); capture(label,false,true);
        }
        return;
    }
    if (mode==Glasses || mode==Selectors) {
        bool cursor=mode==Selectors;
        unsigned span=cursor ? 60 : 180;
        unsigned k=frame%span;
        bool save=cursor ? (k==7 || (k>=9 && k<=18) || k==31 || (k>=33 && k<=42) || k==55) :
            (k==15 || k==16 || k==29 || k==49 || k==78 || k==113 || k==149 || k==164 || k==178);
        if (save) {
            char label[32];
            snprintf(label,sizeof(label),"%s-%u-%03u",cursor?"cursor":"view",frame/span,k);
            event(game,frame,label);
            capture(label); capture(label,false,true);
        }
        return;
    }
    if (mode==Speed) {
        char label[32];
        if (bench::mark(frame,label)) {
            event(game,frame,label);
            capture(label);
            if (bench::slider()>0) capture(label,false,true);
        }
        return;
    }
    if (mode==Gateways) {
        unsigned id=frame/GateFrames,k=frame%GateFrames;
        if (id<GatePanels && (k==8 || k==23)) {
            char label[32];
            snprintf(label,sizeof(label),"gate-%02u-%s",id,k==8 ? "day" : "turn");
            event(game,frame,label);
            capture(label);
        } else if (frame>=GateFrames*GatePanels && frame%36==0) {
            char label[32];
            snprintf(label,sizeof(label),"warp-%04u",frame-GateFrames*GatePanels);
            event(game,frame,label);
            capture(label);
        }
        return;
    }
    if (mode==Endings) {
        const auto& e=game.ending;
        unsigned code=endBranch*100000+unsigned(game.flow.screen)*1000+unsigned(e.stage)*32+unsigned(e.film);
        static unsigned prev=~0u,stageStart=0;
        if (!frame || code!=prev) { prev=code; stageStart=frame; }
        if (frame==stageStart+1 || ((frame-stageStart)%11==4 && game.flow.screen==Screen::Play)) {
            char label[48];
            snprintf(label,sizeof(label),"end%u-%04u-%02u-%02u-%02u",32<<endBranch,frame,
                     unsigned(e.stage),unsigned(e.film),unsigned(game.flow.screen));
            event(game,frame,label);
            capture(label);
        }
        return;
    }
    if (mode==Rooms) {
        if (scaleCheck) {
            unsigned k=frame%ScaleSpan;
            if (haloTest) {
                if (k<15 || k>90 || (frame/ScaleSpan/2!=1 && k%5)) return;
                char name[40];
                snprintf(name,sizeof(name),"halo-%03u-%u-%03u",game.location,game.flow.store.worldScale,k);
                event(game,frame,name);
                if (logOnly) {
                    compactLcd(game.location,game.flow.store.worldScale,k,frame==15,false);
                    FILE* f=fopen("sdmc:/fez-scales.csv",frame==15 ? "w" : "a");
                    if (f) {
                        if (frame==15) fprintf(f,"level,scale,tick,eye,lit\n");
                        for (unsigned eye=0;eye<(rightEye ? 2u : 1u);++eye) {
                            const u8* lcd=eye ? rightEye : front;
                            unsigned lit=0;
                            for (unsigned i=1;i<400*240*3;i+=3) lit+=lcd[i]>145;
                            fprintf(f,"%u,%u,%u,%u,%u\n",unsigned(game.location),
                                    unsigned(game.flow.store.worldScale),k,eye,lit);
                        }
                        fclose(f);
                    }
                }
                capture(name);
                if (rightEye) capture(name,false,true);
                return;
            }
            if (k!=14 && k!=52 && k!=94 && k!=113 && k!=141) return;
            char label[40];
            snprintf(label,sizeof(label),"scale-%03u-%u-%03u",game.location,game.flow.store.worldScale,k);
            event(game,frame,label);
            capture(label);
            if (rightEye) capture(label,false,true);
            compactLcd(game.location,game.flow.store.worldScale,k,frame==14,
                       k!=52 && (game.location==AreaCmy || game.location==AreaSewerHub));
            FILE* f=fopen("sdmc:/fez-scales.csv",frame==14 ? "w" : "a");
            if (f) {
                if (frame==14) fprintf(f,"level,scale,frame,pixels,angle,look,turn,heroX,heroY,cityFlash\n");
                float a=shown.angle*float(M_PI/2);
                float x=(shown.pos.x-shown.camera.x)*cosf(a)-(shown.pos.z-shown.camera.z)*sinf(a);
                fprintf(f,"%u,%u,%u,%.5f,%.5f,%d,%d,%.3f,%.3f,%d\n",
                        game.location,game.flow.store.worldScale,k,shown.pixels,shown.angle,
                        int(game.sight.active),int(game.turning()),200+x*shown.pixels,
                        120+(shown.camera.y-shown.pos.y-.46875f)*shown.pixels,int(game.air.flash));
                fclose(f);
            }
            return;
        }
        if (frame%roomFrames()==0) event(game,frame,"load");
        if (biomes) {
            unsigned local=frame%roomFrames();
            if (local<skyWarmup() || (local+1-skyWarmup())%skyFrames()) return;
            unsigned hour=biomeHour(frame);
            char label[32];
            snprintf(label,sizeof(label),"biome-%03u-%02u",game.location,hour);
            event(game,frame,label);
            capture(label);
            if (rightEye) capture(label,false,true);
            compactLcd(game.location,hour,local,frame+1==skyWarmup()+skyFrames(),false);
            FILE* f=fopen("sdmc:/fez-biomes.csv",frame+1==skyWarmup()+skyFrames() ? "w" : "a");
            if (f) {
                if (frame+1==skyWarmup()+skyFrames()) fprintf(f,"level,hour,x,y,z,side,pixels,px,py,pz,water,liquid,tick,speech\n");
                fprintf(f,"%u,%u,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%u,%u,%u\n",
                        game.location,hour,shown.camera.x,shown.camera.y,shown.camera.z,
                        shown.angle,shown.pixels,shown.pos.x,shown.pos.y+.46875f,shown.pos.z,game.room().water,unsigned(game.room().info.liquid),
                        local,unsigned(game.speech()!=nullptr));
                fclose(f);
            }
            return;
        }
        if (frame%roomFrames()==5 || frame%roomFrames()==roomFrames()-1) {
            char label[32];
            snprintf(label,sizeof(label),"room-%03u-%s",game.location,
                     frame%roomFrames()==5 ? "entry" : "turn");
            event(game,frame,label);
            capture(label);
        }
        return;
    }
    if (mode==Pages) { checkLowerScreen(frame); return; }
    if (mode==Startup) { startupRecord(game,frame); return; }
    if (mode==LightCheck) {
        const char* label=nullptr;
        if (frame%10==1 && frame<240) {
            char name[32];
            snprintf(name,sizeof(name),"hour-%02u",frame/10);
            capture(name); event(game,frame,name);
        }
        if (frame==256) label="default-look";
        if (frame==341) label="release";
        if (frame==428) label="hold";
        if (frame==487) label="approach";
        if (frame==617) label="follow";
        if (frame==742) label="return";
        if (label) { capture(label); capture(label,false,true); event(game,frame,label); }
        return;
    }
    if (mode==Intro || (mode==Adventure && game.flow.screen!=Screen::Play)) {
        auto& f=game.flow;
        auto at=[&](float t){ return f.time>=t && f.time<t+Tick; };
        if (at(.6f) || ((f.screen==Screen::Polytron || f.screen==Screen::Trixel) && at(f.screen==Screen::Polytron?2.36f:1.55f)) ||
            (f.screen==Screen::Fez && at(1.45f)) ||
            (f.screen==Screen::Stars && (at(1.6f) || at(2.8f) || at(3.75f) || at(4.5f))) ||
            (f.screen==Screen::Flight && (at(3.f) || at(6.f))) ||
            (f.screen==Screen::Zoom && (at(3.f) || at(4.5f) || at(5.22f) || at(5.9f))) ||
            (f.screen==Screen::Play && at(2.8f))) {
            char label[32];
            snprintf(label,sizeof(label),"ui-%02u-%u-%u",unsigned(f.screen),unsigned(f.time*10),menuPass);
            capture(label); event(game,frame,label);
        }
        return;
    }
    if (mode!=Expedition && game.act==Act::Delivery) {
        if (deliveryFrames==100 || deliveryFrames==250 || deliveryFrames==520 ||
            deliveryFrames==883 || deliveryFrames==1113) {
            char label[32];
            snprintf(label,sizeof(label),"delivery-%u",deliveryFrames);
            capture(label);
            capture(label,false,true);
            event(game,frame,label);
        }
        return;
    }
    frame-=deliveryFrames;
    if (mode==Expedition) {
        if (reward!=game.event) {
            reward=game.event;
            event(game,frame,"pickup");
        }
        char name[32];
        if (frame<steps && path[frame].capture) {
            snprintf(name,sizeof(name),"stop-%03u",path[frame].capture);
            event(game,frame,name);
            snprintf(name,sizeof(name),"bottom-stop-%03u",path[frame].capture);
            capture(name,true);
        }
        if (frame && frame<=steps && path[frame-1].capture) {
            snprintf(name,sizeof(name),"stop-%03u",path[frame-1].capture);
            capture(name);
            capture(name,false,true);
        }
        return;
    }
    if (mode==Adventure) {
        recordStory(frame,game);
        return;
    }
    if (frame>=lapStart) {
        if ((frame-lapStart)%lapFrames==199) event(game,frame,"street");
        if ((frame-lapStart)%lapFrames==426) event(game,frame,"home");
        return;
    }
    struct Sample { unsigned at; const char* name; bool bottom=false; };
    static const Sample samples[]={
        {25,"sleep"}, {178,"room"}, {179,"bottom",true}, {208,"turn"}, {228,"side"},
        {229,"bottom-side",true}, {262,"return"}, {310,"door"}, {311,"bottom-door",true},
        {354,"jump"}, {406,"land"}, {485,"shelf"}, {516,"shelf-side"}, {580,"drop"},
        {640,"exit-ready"}, {678,"exit"}, {755,"emerging"}, {790,"village"},
        {791,"bottom-village",true}, {869,"run"}, {934,"east"}, {979,"village-jump"},
        {1116,"panorama"}, {1148,"bottom-street",true}, {1238,"west"}, {1316,"return-ready"},
        {1350,"going-home"}, {1488,"home"}, {1489,"bottom-home",true},
        {climbStart+222,"roof"}, {climbStart+318,"balcony"}, {climbStart+420,"ladder-base"},
        {climbStart+464,"ladder"}, {climbStart+529,"bridge"}, {climbStart+652,"vines"},
        {climbStart+736,"vine-top"}, {climbStart+737,"bottom-vine",true},
        {climbStart+831,"upper-roof"}, {climbStart+935,"upper-street"},
        {climbStart+1224,"sky-step"}, {climbStart+1562,"summit"},
        {climbStart+1824,"drop-high"}, {climbStart+1984,"street-level"},
        {climbStart+2046,"threshold"}, {climbStart+2180,"back-inside"}
    };
    for (auto s:samples) {
        if (s.at!=frame || (mode==Capture && s.at>584)) continue;
        capture(s.name,s.bottom);
        event(game,frame,s.name);
    }
}

void trackBuffer(const Game& game) {
    if (filming) lastMix=currentMix;
    front=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,nullptr,nullptr);
    rightEye=gfxIs3D() ? gfxGetFramebuffer(GFX_TOP,GFX_RIGHT,nullptr,nullptr) : nullptr;
    const auto& p=game.player;
    auto anim=p.animation(game.room());
    shown={game.camera,game.hero(),unsigned(anim.clip),anim.frame,p.left,game.page,game.drawAngle(),game.pixelsPerUnit()};
}

bool done(unsigned frame, Mode mode) {
    if (mode==InteriorViews) return frame+1>=SurveyFrames*interiorCount;
    if (mode==Survey) return frame+1>=SurveyFrames*LocationCount;
    if (mode==Grips) return frame+1>=180*3;
    if (mode==ViewReturn) return frame+1>=ViewReturnFrames;
    if (mode==ParlorView) return frame+1>=400;
    if (mode==Glasses) return frame+1>=180*6;
    if (mode==Titles) return frame+1>=372*2;
    if (mode==Selectors) return frame+1>=60*4;
    if (mode==Speed) return bench::stop(frame);
    if (mode==Gateways) return frame>=GateFrames*GatePanels+655;
    if (mode==Endings) return endDone || frame>=2100;
    if (mode==Rooms) return frame+1>=(haloTest ? 6*ScaleSpan : scaleCheck ? ScaleFrames : roomFrames()*LocationCount);
    if (mode==Startup) return startupDone || frame>=11500;
    if (mode==Intro) return (menuPass==3 && frame>=2300) || frame>=3150;
    if (mode==LightCheck) return frame>=800;
    frame-=deliveryFrames;
    if (mode==Pages) return frame==511;
    if (mode==Expedition) return path.failed || frame>=steps;
    if (mode==Adventure) return (returnStart && frame>=returnStart+30) || frame>=26000;
    return frame>=(mode==Capture ? 584u : mode==Route ? 1498u : lapStart+lapFrames*8-1);
}

void finish(const Game& game) {
    path.close();
#ifdef FEZ_ATLAS_TEST
    romfsExit();
#endif
    free(runs);
    if (film && fclose(film)) filmError=true;
    if (filmError) event(game,99998,"capture-error");
    if (pageLog) fclose(pageLog);
    event(game,99999,path.failed ? "input-error" : repeatedBuffer ? "buffer-error" :
          initialFree==linearSpaceFree() ? "stable" : "changed");
    if (traceLog) { fclose(traceLog); traceLog=nullptr; }
}
} // namespace fez::probe
#endif
