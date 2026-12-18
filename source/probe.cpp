#ifdef FEZ_DIAGNOSTICS
#include "probe.hpp"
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
struct Step { u16 held,capture; };
Step* path=nullptr;
unsigned steps=0, reward=0;
FILE* pageLog;
bool filming=false,filmStereo=false,filmEveryTick=false,filmError=false;
unsigned filmStart=0;
bool skipToFilm=false;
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
    float angle;
} shown{};

void capture(const char* label, bool bottom=false, bool right=false) {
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

void event(const Game& game, unsigned frame, const char* text) {
    FILE* f=fopen("sdmc:/fez-trace.csv",frame ? "a" : "w");
    if (!f) return;
    if (!frame) fprintf(f,"frame,event,level,phase,transitions,falls,x,y,z,atDoor,clip,linearFree,"
                          "cameraX,cameraY,drawX,drawY,drawClip,drawFrame,drawLeft,"
                          "act,page,fez,dot,side,turns,stereo,cameraZ,drawZ,drawPage,drawAngle,grounded,"
                          "bits,keys,anti,maps,reward,menu,climbing,hanging,ride\n");
    const auto& p=game.player;
    fprintf(f,"%u,%s,%u,%u,%u,%u,%.4f,%.4f,%.4f,%d,%u,%lu,%.7f,%.7f,%.7f,%.7f,%u,%u,%d,"
              "%u,%d,%d,%d,%u,%u,%d,%.7f,%.7f,%d,%.7f,%d,%u,%u,%u,%u,%u,%u,%d,%d,%u\n",
            frame,text,game.location,unsigned(game.phase),game.transitions,game.falls,
            p.pos.x,p.pos.y,p.pos.z,int(p.atDoor(game.room())),unsigned(p.clip),
            (unsigned long)linearSpaceFree(),shown.camera.x,shown.camera.y,shown.pos.x,shown.pos.y,
            shown.clip,shown.index,int(shown.left),unsigned(game.act),game.page,game.fez,
            game.dotDone,game.room().side,game.turns,int(rightEye!=nullptr),shown.camera.z,
            shown.pos.z,shown.page,shown.angle,p.grounded,game.inventory.bits,game.inventory.keys,
            game.inventory.anti,game.inventory.maps,unsigned(game.effect),unsigned(game.overlay),
            p.climbing,p.hanging,p.motion);
    fclose(f);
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
    return skipToFilm && frame && frame+180<filmStart && frame+180<steps;
}
Mode requested() {
    FILE* f=fopen("sdmc:/fez-test.cfg","rb");
    if (!f) return Off;
    char mode[32]={};
    if (fgets(mode,sizeof(mode),f)) mode[strcspn(mode,"\r\n")]=0;
    fclose(f);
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
    useJournal=!strcmp(mode,"world-save");
    if (skipToFilm || useJournal || !strcmp(mode,"world")) {
        FILE* input=fopen("sdmc:/fez-run.bin","rb");
        if (!input) return Off;
        char magic[4];
        bool ok=fread(magic,1,4,input)==4 && !memcmp(magic,"FZK",3) &&
                (magic[3]=='1' || magic[3]=='2' || magic[3]=='3') &&
                fread(&steps,4,1,input)==1 && steps>0 && steps<=90000;
        if (ok) {
            fromStart=magic[3]=='2';
            fromBoot=magic[3]=='3';
            path=(Step*)malloc(steps*sizeof(Step));
            ok=path && fread(path,sizeof(Step),steps,input)==steps && fgetc(input)==EOF;
        }
        fclose(input);
        if (ok && (!useJournal || fromBoot)) return active=Expedition;
        free(path);
        path=nullptr;
    }
    return Off;
}

static unsigned startupPass=0,freeTicks=0;
static bool startupDone=false;
float depth(unsigned frame, Mode mode) {
    if (forceMono) return 0;
    if (mode==Startup) {
        if (startupPass<2) return float(startupPass);
        return bounded((60.f-fabsf(float(frame%160)-80))/60.f);
    }
    frame-=deliveryFrames;
    if (mode==Pages || mode==Expedition || mode==LightCheck || mode==Intro) return 1;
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

void keys(unsigned frame, Mode mode, const Game& game, u32& down, u32& held) {
    down=held=0;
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
            held=path[frame].held&0x0fff;
            down=held&~(frame ? path[frame-1].held : 0);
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
        for (auto drop:drops) if (t==drop) { down=KEY_A; held=KEY_DDOWN; }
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
    shown={game.camera,game.hero(),unsigned(p.clip),p.frameIndex,p.left,game.page,game.angle()};
}

bool done(unsigned frame, Mode mode) {
    if (mode==Startup) return startupDone || frame>=11500;
    if (mode==Intro) return (menuPass==3 && frame>=2300) || frame>=3150;
    if (mode==LightCheck) return frame>=800;
    frame-=deliveryFrames;
    if (mode==Pages) return frame==511;
    if (mode==Expedition) return frame>=steps;
    if (mode==Adventure) return (returnStart && frame>=returnStart+30) || frame>=26000;
    return frame>=(mode==Capture ? 584u : mode==Route ? 1498u : lapStart+lapFrames*8-1);
}

void finish(const Game& game) {
    free(path);
    free(runs);
    if (film && fclose(film)) filmError=true;
    if (filmError) event(game,99998,"capture-error");
    if (pageLog) fclose(pageLog);
    event(game,99999,repeatedBuffer ? "buffer-error" :
          initialFree==linearSpaceFree() ? "stable" : "changed");
}
} // namespace fez::probe
#endif
