// Feed ordinary button presses into the same tick loop as the 3DS build.
// No position setters, teleport commands or inventory edits in this format.
#include "room.hpp"
#include "dot.hpp"
#include "starfield.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <cmath>
#include <algorithm>
#include <unistd.h>
using namespace fez;
namespace {
enum Pad : uint16_t { A=1,B=2,Select=4,Start=8,Right=16,Left=32,Up=64,Down=128,
                      R=256,L=512,X=1024,Y=2048 };
struct Step { uint16_t held, capture; };
std::vector<Step> path;
Game g;
const char* dataRoot=nullptr;
Player& p=g.player;
int line;
bool trace=false,fromStart=false,fromBoot=false;
bool checkLandings=false;
unsigned lastEvent=0;
std::vector<std::string> marks;
struct DotSample {
    float x=0,y=0,scale=0,angle=0;
    bool visible=false;
    Vec3 vertices[16]{};
};
DotSample previousDot;
std::ofstream dotTrack;
float biggestDotStep=0,biggestPanStep=0,biggestVertexStep=0;
unsigned panCount=0;
unsigned dotFrames=0;

void print(const char* label) {
    std::printf("%d %zu %s %s.%u u=%.3f xyz=(%.3f,%.3f,%.3f) v=%g %s c%d h%d f%u door%d "
                "bits%u keys%u anti%u maps%u page%d action%u act%u screen%u bg%d falls%u\n",
                line,path.size(),label,sceneFiles[g.location],g.room().side,g.room().across(p.pos),
                p.pos.x,p.pos.y,p.pos.z,p.vertical,p.grounded ? "floor" : "air",p.climbing,p.hanging,p.clip,
                p.door(g.room()),g.inventory.bits,g.inventory.keys,g.inventory.anti,g.inventory.maps,
                g.page,unsigned(g.effect),unsigned(g.act),unsigned(g.flow.screen),p.background,g.falls);
    std::fflush(stdout);
}

void expect(bool success,const std::string& msg) {
    if (success) return;
    print("FAILED");
    std::fprintf(stderr,"failed at line %d: %s\n",line,msg.c_str());
    std::exit(1);
}

void loadSceneData(Game& game) {
    for (unsigned i=0;i<LocationCount;++i) {
        auto fileName=std::string(dataRoot)+"/"+sceneFiles[i]+".bin";
        FILE* file=std::fopen(fileName.c_str(),"rb");
        assert(file && game.levels[i].read(file));
        std::fclose(file);
    }
    FILE* story=std::fopen((std::string(dataRoot)+"/story.bin").c_str(),"rb");
    assert(story && game.story.read(story));
    std::fclose(story);
    assert(game.linked());
}

// A door or warp can settle outwards onto the front face. On loading,
// the original safe position must be exact. Settling must keep both
// the projected floor and the collision layer.
Vec3 checkLanding(Game& replay,const Save& save) {
    save.restore(replay);
    expect(save.location==replay.location && save.bits==replay.inventory.bits &&
           save.keys==replay.inventory.keys && save.anti==replay.inventory.anti &&
           !std::memcmp(&save.progress,&replay.progress,sizeof(Progress)),"restored progression");
    Vec3 restored=replay.player.pos;
    if (!(save.flags&Save::HasPosition)) return restored;
    const auto& r=replay.room();
    const auto& p=replay.player;
    bool rear=save.flags&Save::Behind;
    expect(std::hypot(save.x-p.pos.x,save.y-p.pos.y,save.z-p.pos.z)<.03f &&
           r.side==save.side && p.background==rear,"save changed landing or layer");
    float origin=r.across(p.pos);
    for (int i=0;i<30;++i) replay.tick({});
    expect(p.grounded && fabsf(p.pos.y-save.y)<.03f &&
           fabsf(r.across(p.pos)-origin)<.03f && p.background==rear,"unsafe resumed floor");
    return restored;
}

// Probe the safe positions available to a pause between two saves. This
// copy never touches the slot journal or the running controller trace.
struct PauseTest {
    unsigned total=0,rear=0;
    Game replay;
    void update() {
        if (g.location==Elders || !g.fez || !g.dotDone || g.flow.screen!=Screen::Play ||
            g.phase!=Playing || g.act!=Act::Free || g.overlay!=Overlay::None) return;
        Save save{};
        save.capture(g);
        if (!(save.flags&Save::HasPosition)) return;
        if (!total) loadSceneData(replay);
        checkLanding(replay,save);
        expect(g.inventory.maps==replay.inventory.maps,"map inventory after pause");
        ++total;
        if (save.flags&Save::Behind) ++rear;
    }
} pauses;

// Cold boots use a separate slot journal. Run the same autosave policy as
// main.cpp, then load each new record on another copy of the scene data.
struct AutoSaves {
    char folder[64]="/tmp/fez-run-XXXXXX";
    unsigned serial=0;
    Game replay;
    std::string snapshotPrefix;
    unsigned restoredTours=0;

    void resumeTour() {
        // A save during Dot's first conversation restarts the tour.
        // Read the real journal, then keep any subsequent writes on the
        // private instance so they cannot affect the recorded route.
        auto& copy=replay;
        copy.flow=Flow{};
        copy.flow.boot(folder);
        expect(copy.flow.store.sequence[0]==serial,"tour journal sequence");
        copy.flow.store.directory[0]=0;
        copy.flow.launch(copy,false);
        expect(copy.location==World && !copy.dotDone && copy.act==Act::DotSpiral &&
               copy.tour.visible && copy.tour.scale==50 && !copy.flow.writeError,
               "tour restored at the wrong camera");
        unsigned pages=0,pans=0;
        int last=-1;
        for (unsigned i=0;i<8000 && !copy.dotDone;++i) {
            if (copy.speech() && copy.page!=last) {
                last=copy.page;
                ++pages;
            }
            auto act=copy.act;
            expect(!copy.canRotate() && !copy.turns,"turn during restored tour");
            Input in{};
            in.back=(i%(3+serial*2))==0;
            in.turn=i%48==10 ? 1 : 0;
            copy.tick(in);
            if (copy.act==Act::DotPan && act!=Act::DotPan) ++pans;
        }
        expect(copy.dotDone && pages==33 && pans==3,"restored dialogue skipped a page or pan");
        for (int i=0;i<120;++i) copy.tick({});
        expect(copy.canRotate() && !copy.turns && !copy.falls,"restored dialogue left controls locked");
        Input turn{};
        turn.turn=1;
        copy.tick(turn);
        for (int i=0;i<40;++i) copy.tick({});
        expect(copy.turns==1 && copy.player.grounded,"first player turn after restored tour");
        ++restoredTours;
    }

    void start(bool roof=false) {
        expect(mkdtemp(folder)!=nullptr,"temporary autosave directory");
        auto snapshots=getenv("FEZ_SNAPSHOTS");
        if (snapshots) snapshotPrefix=std::string(snapshots)+(roof ? "/roof-" : "/");
        if (roof) {
            expect(snapshots,"missing snapshot directory");
            std::ifstream home(std::string(snapshots)+"/11.bin",std::ios::binary);
            std::ofstream slot(std::string(folder)+"/slot1.a",std::ios::binary);
            expect(home && (slot<<home.rdbuf()),"load recorded return home");
            serial=11;
        }
        g.flow.boot(folder);
        expect(g.flow.store.sequence[0]==serial,"initial journal readback");
        loadSceneData(replay);
    }

    void update() {
        auto& f=g.flow;
        if (f.screen==Screen::Play) f.checkpoint(g);
        expect(!f.writeError && f.slot==0,"slot one autosave");
        if (serial==f.store.sequence[0]) return;
        Store disk{};
        disk.load(folder);
        expect(disk.sequence[0]==f.store.sequence[0] && disk.sequence[0]>serial &&
               !disk.sequence[1] && !disk.sequence[2],"autosave sequence");
        serial=disk.sequence[0];
        auto& save=disk.slots[0];
        expect(save.used() && !std::memcmp(&save,&f.store.slots[0],sizeof(Save)),
               "autosave readback");
        if (!snapshotPrefix.empty()) {
            std::ifstream input(std::string(folder)+(serial&1 ? "/slot1.a" : "/slot1.b"),std::ios::binary);
            std::ofstream output(snapshotPrefix+std::to_string(serial)+".bin",std::ios::binary);
            expect(input && (output<<input.rdbuf()),"export recorded autosave");
        }
        auto restored=checkLanding(replay,save);
        if (!snapshotPrefix.empty() && save.location==World && !(save.flags&Save::MetDot))
            resumeTour();
        if (trace) std::printf("Autosave %u on tick %zu in %s, bits %u, side %u, rear %u, "
                              "restored at %.3f %.3f %.3f\n",
            serial,path.size(),sceneFiles[save.location],save.bits,replay.room().side,
            unsigned(replay.player.background),restored.x,restored.y,restored.z);
    }

    void finish() {
        if (restoredTours) {
            expect(restoredTours==4,"missing first-tour save");
            std::printf("OK: %u boots during Dot intro, 33 pages, three pans and controls restored each time\n",
                        restoredTours);
        }
        expect(serial>=2 && replay.location==g.location && replay.inventory.bits==g.inventory.bits &&
               replay.inventory.maps==g.inventory.maps && replay.doorCubes()==g.doorCubes(),
               "continue after final autosave");
        std::printf("OK: %u automatic disk saves reloaded, ended in %s with %u cubes\n",
                    serial,sceneFiles[replay.location],replay.doorCubes());
        for (auto file:{"/slot1.a","/slot1.b"})
            expect(!std::remove((std::string(folder)+file).c_str()),"remove test autosave");
        expect(!rmdir(folder),"remove test autosave folder");
    }
} autosaves;

// Check the in-game save path on a separate world. The controller tape
// and the continuous playthrough must remain entirely unaffected.
void checkpoint() {
    static Game copy;
    static bool loaded=false;
    if (!loaded) { loadSceneData(copy); loaded=true; }
    Save data;
    data.capture(g);
    char directory[]="/tmp/fez-continue-XXXXXX";
    expect(mkdtemp(directory)!=nullptr,"temporary save folder");
    Store store{};
    store.load(directory);
    expect(store.write(0,data),"checkpoint rejected");
    copy.flow=Flow{};
    copy.flow.boot(directory);
    expect(copy.flow.available() && copy.flow.store.sequence[0]==1,"checkpoint not read back");
    copy.flow.launch(copy,false);
    expect(!copy.flow.writeError && copy.flow.store.sequence[0]==2,"second checkpoint missing");
    for (auto file:{"/slot1.a","/slot1.b"})
        expect(!std::remove((std::string(directory)+file).c_str()),"remove test journal");
    expect(!rmdir(directory),"remove test folder");
    copy.flow.store.directory[0]=0;
    expect(g.location==copy.location && g.room().side==copy.room().side &&
           p.background==copy.player.background,"checkpoint changed side or layer");
    expect(fabsf(copy.player.pos.x-p.pos.x)<.03f && fabsf(copy.player.pos.y-p.pos.y)<.03f &&
           fabsf(copy.player.pos.z-p.pos.z)<.03f,"checkpoint changed position");
    expect(g.inventory.bits==copy.inventory.bits && g.inventory.keys==copy.inventory.keys &&
           g.inventory.anti==copy.inventory.anti && g.inventory.maps==copy.inventory.maps,
           "checkpoint changed inventory");
    for (unsigned i=0;i<g.room().info.portals;++i)
        if (g.room().doors[i].gate())
            expect(g.open(i)==copy.open(i) && g.unlocked(i)==copy.unlocked(i),
                   "checkpoint changed gate");
    for (int i=0;i<30;++i) copy.tick({});
    expect(copy.player.grounded && p.background==copy.player.background &&
           fabsf(copy.room().depth(copy.player.pos)-g.room().depth(p.pos))<.03f,
           "layer after resuming");
    if (g.location==Core || g.location==TwoWalls) {
        // Resume at the loose cube's pedestal and at both gate states.
        // Release Up first so the post-load door lock clears.
        for (int i=0;i<120;++i) copy.tick({});
        Input up{};
        up.climb=1;
        copy.tick(up);
        for (int i=0;i<800;++i) copy.tick({});
        unsigned expected=g.location==TwoWalls ? Nature : g.doorCubes()==3 ? Core : WallVillage;
        expect(copy.location==expected && copy.phase==Playing && copy.falls==0 &&
               copy.doorCubes()==g.doorCubes(),"portal or gate after load");
    }
    if (trace) std::printf("Resumed from disk in %s, %u cubes, %s\n",sceneFiles[g.location],
                           g.doorCubes(),p.background ? "rear" : "front");
}

void capture(const std::string& name) {
    expect(!path.empty() && !path.back().capture,"duplicate capture frame");
    marks.push_back(name);
    path.back().capture=uint16_t(marks.size());
    print(name.c_str());
}

// Exercise the exact culling and projection used by the stereo renderer,
// before any vertex limit can truncate the wide shot after the flash.
struct TempleField {
    unsigned frames=0,peak=0,at=0,changes=0;
    StarField::Projection previous{};
    void update() {
        float fade=g.skyFade();
        if (!fade) return;
        if (!frames) {
            std::vector<uint16_t> indices(6*StarField::MaxQuads);
            StarField::buildIndices(indices.data());
            constexpr unsigned order[]={0,1,2,2,1,3};
            for (unsigned i=0;i<indices.size();++i)
                expect(indices[i]==4*(i/6)+order[i%6],"star index order");
        }
        float angle=g.angle()*float(M_PI/2);
        float nx=sinf(angle),nz=cosf(angle);
        if (fabsf(nx)<.00001f) nx=0;
        if (fabsf(nz)<.00001f) nz=0;
        unsigned count=0;
        StarField::Projection params{g.camera,nx,nz,g.zoom(),fade,g.ritual.trailTime};
        if (!(params==previous)) ++changes;
        previous=params;
        StarField::project(params,
            [&](float left,float right,float y,float half,Vec3,float low,float high) {
                if (!(left<right && left>=-206 && right<=206 && fabsf(y)<=122 &&
                      half>0 && std::isfinite(low) && std::isfinite(high)))
                    expect(false,"invalid star or trail");
                ++count;
            });
        expect(count<=StarField::MaxQuads,"incomplete temple sky");
        if (count>peak) { peak=count; at=unsigned(path.size()-1); }
        ++frames;
    }

    void report() const {
        if (!frames) return;
        if (dotFrames) {
            expect(peak>5500,"incomplete wide shot after the hat lands");
            expect(changes<frames-130,"static sky should not be rebuilt during the burst");
        }
        std::printf("OK: %u sky frames, %u uploads, peak %u/%u quads at tick %u, %u indexed vertices\n",
                    frames,changes,peak,StarField::MaxQuads,at,peak*4);
    }
} temple;

void tick(unsigned held=0) {
    bool opening=g.effect==Reward::Chest;
    float time=g.effectTime;
    unsigned item=g.acquired, turns=g.turns;
    auto inventory=g.inventory;
    unsigned down=held&~(path.empty()?0:path.back().held);
    Input in{};
    in.move=(held&Right) ? 1 : (held&Left) ? -1 : 0;
    in.climb=(held&Up) ? 1 : (held&Down) ? -1 : 0;
    in.jump=down&A;
    in.jumpHeld=held&A;
    in.back=down&B;
    in.interact=down&X;
    in.inventory=down&Y;
    in.map=down&Select;
    in.start=down&Start;
    in.drop=in.jump && (held&Down);
    in.turn=(down&R) ? 1 : (down&L) ? -1 : 0;
    in.code=(down&A) ? 64 : (down&R) ? 32 : (down&L) ? 16 : (down&Right) ? 8 :
            (down&Left) ? 4 : (down&Down) ? 2 : (down&Up) ? 1 : 0;
    path.push_back({uint16_t(held),0});
    g.tick(in);
    if (g.location==Elders) temple.update();
    if (fromBoot) autosaves.update();
    if (checkLandings) pauses.update();
    if (g.assembling) {
        const auto& r=g.room();
        const auto origin=g.effectPos;
        const float gap=r.depth({origin.x-.5f,0,origin.z-.5f});
        const float boundary=r.side==0 ? r.info.depth : r.side==1 ? r.info.width : 0;
        expect(fabsf(gap+2-boundary)<.001f && fabsf(r.across(origin)-r.across(p.pos))<.001f,
               "assembled cube not positioned at front boundary");
        expect(fabsf(r.depth(g.hero())-boundary)<.001f && g.effect==Reward::Cube,
               "victory depth");
        expect(g.awardedGold()+1==g.receivedBits()/8,"cube counted before victory");
    }
    if (g.location==World && g.tour.visible && !g.tour.hiding && !g.dotDone) {
        Vec3 pos=g.dot();
        float a=g.angle()*float(M_PI/2),px=g.zoom()*16/3;
        DotSample now{((pos.x-g.camera.x)*cosf(a)-(pos.z-g.camera.z)*sinf(a))*px,
                      (pos.y-g.camera.y)*px,g.tour.scale,g.tour.yaw,true};
        DotShape shape(g.tour.spin,(now.angle-g.angle())*float(M_PI/2),now.scale*px);
        for (unsigned i=0;i<16;++i) now.vertices[i]=shape.corner(i);
        if (dotTrack.is_open()) {
            float left=0,right=0,top=0,bottom=0;
            for (const auto& v:now.vertices) {
                left=fminf(left,v.x);
                right=fmaxf(right,v.x);
                top=fminf(top,-v.y);
                bottom=fmaxf(bottom,-v.y);
            }
            float cx=200+now.x,cy=120-now.y;
            dotTrack<<path.size()-1<<','<<cx<<','<<cy<<','<<cx+left<<','<<cy+top<<','
                    <<cx+right<<','<<cy+bottom<<','<<unsigned(g.act)<<','<<g.page<<','
                    <<now.scale<<'\n';
        }
        if (previousDot.visible) {
            float delta=hypotf(now.x-previousDot.x,now.y-previousDot.y);
            if (delta>biggestDotStep) {
                biggestDotStep=delta;
                if (trace) std::printf("Dot at %zu: %.2fpx, (%.1f,%.1f) scale %.3f\n",
                                      path.size(),delta,now.x,now.y,now.scale);
            }
            if (g.act==Act::DotPan) {
                biggestPanStep=fmaxf(delta,biggestPanStep);
                if (g.actTime==0) {
                    ++panCount;
                    auto offset=g.room().point(.5f*cosf(g.tour.phase),.5f*sinf(2*g.tour.phase),0);
                    auto a=g.tour.aim,b=g.tour.from;
                    expect(fabsf(a.x-b.x-offset.x)<.00001f && fabsf(a.y-b.y-offset.y)<.00001f &&
                           fabsf(a.z-b.z-offset.z)<.00001f,"Dot pan reused the last page's offset");
                }
            }
            expect(std::isfinite(delta) && delta<5,"Dot jumped between frames");
            expect(fabsf(remainderf(now.angle-previousDot.angle,4))<.1f,"Dot rotation jumped");
            expect(fabsf(previousDot.scale-now.scale)<2.6f,"Dot changed size abruptly");
            for (unsigned i=0;i<16;++i) {
                Vec3 u=now.vertices[i],v=previousDot.vertices[i];
                float step=hypotf(now.x-previousDot.x+u.x-v.x,now.y-previousDot.y+u.y-v.y);
                // At the start Dot fills the entire screen and shrinks by
                // 5% per tick. Bound the motion relative to that real size.
                expect(std::isfinite(step) && step<delta+.1f*px*previousDot.scale,
                       "Dot vertex jumped during projection");
                if (previousDot.scale<=1)
                    biggestVertexStep=fmaxf(biggestVertexStep,step);
            }
        }
        ++dotFrames;
        previousDot=now;
    } else previousDot={};
    if (opening) {
        expect(g.turns==turns,"cinematic must not turn the world");
        if (g.effect==Reward::Chest) {
            expect(p.clip==OpenChest && !g.taken(item) && !g.canRotate(),"chest pose and control");
            expect(g.inventory.keys==inventory.keys && g.inventory.bits==inventory.bits &&
                   g.inventory.anti==inventory.anti,"award before presentation finished");
            float t=std::clamp((time+Tick-1)*.25f,0.f,1.f);
            float ease=t<.5f ? .5f-.5f*std::cos(t*3.14159265f) : t;
            float expected=t>.70710678f ? t*t : (t+ease)*.35355339f;
            expect(fabsf(g.angle()-g.room().side-4*expected)<.00001f,"chest orbit");
        } else {
            expect(time+Tick>=5 && time<8 && ((down&(A|X)) || time>7.95f),"presentation timing");
            expect(g.taken(item) && !g.available(item),"not collected");
        }
    }
    expect(std::isfinite(p.pos.x+p.pos.y+p.pos.z) && p.frameIndex<g.room().count(p.clip),"pose");
    expect(path.size()<=90000,"route too long");
    if (trace && g.event!=lastEvent) print("reward");
    lastEvent=g.event;
}

void wait(int frames, unsigned held=0) {
    for (int i=0;i<frames;++i) tick(held);
}

// Keep tapping B even during camera moves. Varying the reading speed
// starts each pan at a different phase of the idle figure eight.
void pacedDot(int interval) {
    expect((interval==0 || (interval>=2 && interval<=600)) && g.act==Act::DotTour,"Dot pace");
    const auto turns=g.turns;
    const int first=g.page;
    unsigned pages=0,ignored=0,next=0,seed=713;
    int last=-1;
    for (unsigned i=0;i<40000 && !g.dotDone;++i) {
        expect(!g.canRotate() && g.turns==turns,"camera lock during Dot dialogue");
        if (g.speech() && g.page!=last) {
            expect(g.page==first+int(pages) && g.speech()->group==DotIntro,"missing Dot page");
            last=g.page;
            ++pages;
        }
        bool press=i==next;
        if (press) {
            if (!g.speech()) ++ignored;
            seed=1664525u*seed+1013904223u;
            next+=interval ? unsigned(interval) : 2+(seed>>16)%218;
        }
        tick(press ? B : 0);
    }
    expect(g.dotDone && !g.speech() && g.act==Act::Free && pages==33 && panCount==3,
           "incomplete Dot tour");
    expect(biggestDotStep<4 && biggestPanStep<1,"Dot jumped during fast advance");
    std::printf("OK: B interval %d, %u pages, %u presses between lines, %u pans, max %.3f px/tick\n",
                interval,pages,ignored,panCount,biggestPanStep);
}

void settle() {
    for (int k=0;k<3000;++k) {
        if (g.act==Act::DotSpiral && g.room().hiddenDot()) {
            expect(!g.canRotate() && !g.speech() && g.tour.duration>0,"scripted flyover");
            float t=g.actTime/g.tour.duration;
            if (t>=.4f && t<.4f+Tick/g.tour.duration)
                capture(std::string(sceneFiles[g.location])+"-flyover");
        }
        if (g.page>=0) { wait(12); tick(B); tick(); }
        if (!g.turning() && !g.queuedTurn && g.phase==Playing && !g.cinematic() &&
            !g.pending && !p.windup && !g.collector.flying && !g.collector.assemble &&
            (p.grounded || p.climbing>=0 || p.hanging>=0) && fabsf(p.speed)<.01f) {
            wait(3);
            return;
        }
        tick();
    }
    expect(false,"did not settle");
}

void approach(float x,bool jump,bool grip) {
    float distance=100;
    for (int i=0;i<240;++i) {
        float stop=g.room().across(p.pos)+p.speed*(p.grounded ? Tick*.85f/.15f : fabsf(p.speed)/12.44f);
        distance=x-stop;
        if (i && (!jump || (i>=18 && p.grounded)) && fabsf(distance)<.075f) break;
        unsigned pad=std::fabs(distance)<.075f ? 0 : (distance>0 ? Right : Left);
        if (i<18 && jump) pad|=A;
        if (grip && i>4) pad|=Up;
        tick(pad);
        if (g.page>=0 || p.hanging>=0 || g.busy()) break;
    }
    if (grip) wait(28,Up);
    settle();
}

void run(const std::string& raw) {
    auto command=raw.substr(0,raw.find('#'));
    std::istringstream input(command);
    std::string op;
    if (!(input>>op)) return;
    if (op=="boot") {
        expect(path.empty(),"boot must precede all input");
        fromBoot=true;
        autosaves.start();
    } else if (op=="screen") {
        unsigned value=0;
        input>>value;
        for (int i=0;i<1800 && unsigned(g.flow.screen)!=value;++i) tick();
        expect(unsigned(g.flow.screen)==value,command);
    } else if (op=="act") {
        unsigned value=0;
        input>>value;
        for (int i=0;i<1800 && unsigned(g.act)!=value;++i) tick();
        expect(unsigned(g.act)==value,command);
    } else if (op=="read") {
        std::string prefix;
        input>>prefix;
        expect(g.speech(),command);
        if (const char* pace=std::getenv("FEZ_DOT_INTERVAL"); pace && prefix=="dot") {
            pacedDot(std::stoi(pace));
            return;
        }
        unsigned n=0;
        while (g.speech()) {
            int current=g.page;
            auto* page=g.speech();
            if (page->group==Letter) {
                wait(40);
                capture(prefix+"-greeting");
                wait(144);
                capture(prefix+"-typing");
                wait(195);
                tick(B);
                wait(70);
                capture(prefix+"-complete");
                tick(A);
                wait(8);
                capture(prefix+"-close");
                wait(40);
                expect(g.page<0 && g.mailRead && !g.cinematic(),"read letter");
                break;
            }
            unsigned duration=page->zu() ? 77 : 70+page->topLines*22;
            wait(24);
            expect(current==g.page && !g.canRotate(),"dialogue lock");
            capture(prefix+"-"+std::to_string(++n));
            wait(std::max(int(duration)-24,int((g.promptAt+.25f)/Tick)-24));
            if (n==1) capture(prefix+"-button");
            tick(B);
            tick();
            expect(g.page!=current && n<64,"next page");
            if (g.tour.nextPage>=0) {
                bool captured=false;
                for (int i=0;i<390 && g.tour.nextPage>=0;++i) {
                    tick();
                    if (!captured && g.act==Act::DotPan && g.actTime>=g.tour.duration*.5f) {
                        capture("dot-flight-"+std::to_string(n));
                        captured=true;
                    }
                }
                expect(g.tour.nextPage<0 && g.act==Act::DotTour && g.speech(),"Dot pan and pause");
            }
        }
    } else if (op=="fresh") {
        expect(path.empty(),"start must precede all input");
        fromStart=true;
        g.newGame();
    } else if (op=="pad") {
        int count;std::string keys;
        input>>count>>keys;
        unsigned mask=0;
        for (char key:keys) {
            switch(key) {
                case 'A':mask|=A;break; case 'B':mask|=B;break; case 'X':mask|=X;break;
                case 'P':mask|=Start;break;
                case 'Y':mask|=Y;break; case 'S':mask|=Select;break; case 'R':mask|=R;break;
                case 'L':mask|=L;break; case 'u':mask|=Up;break; case 'd':mask|=Down;break;
                case 'l':mask|=Left;break; case 'r':mask|=Right;break;
                default:expect(false,"pad symbol");
            }
        }
        std::string guard;
        if (input>>guard) {
            bool walking=guard=="rear";
            expect((walking || guard=="behind") && p.background && (!walking || p.grounded),
                   "need a rear contact");
            auto depth=g.room().depth(p.pos);
            for (int i=0;i<count;++i) {
                tick(mask);
                expect(p.background && (!walking || p.grounded) && fabsf(g.room().depth(p.pos)-depth)<.01f,
                       "movement changed layer or depth behind house");
            }
        } else wait(count,mask);
    } else if (op=="ride") {
        auto id=p.motion;
        expect(id && p.grounded,"no moving support");
        float base=p.pos.y-g.room().offsets[id],low=p.pos.y,high=p.pos.y;
        auto& m=g.room().motions[id-1];
        for (int i=1;i<=int(std::round(2*m.seconds/Tick));++i) {
            tick();
            expect(p.motion==id && p.grounded &&
                   fabsf(p.pos.y-base-g.room().offsets[id])<.0005f,"lost contact with moving platform");
            low=std::min(low,p.pos.y);
            high=std::max(high,p.pos.y);
            if (i%30==0) capture("ride-"+std::to_string(i/30));
        }
        expect(high-low>1.99f,"lift did not traverse both heights");
    } else if (op=="walk" || op=="jump" || op=="reach") {
        float x=g.room().across(p.pos),arg;
        if (input>>arg) x=arg;
        approach(x,op!="walk",op=="reach");
    } else if (op=="idle") settle();
    else if (op=="drop") { tick(A|Down); settle(); }
    else if (op=="door") {
        std::string expected;
        input>>expected;
        tick(); tick(Up); settle();
        expect(expected==sceneFiles[g.location],command);
    } else if (op=="face") {
        unsigned side;input>>side;
        unsigned steps=(side+4-g.room().side)&3;
        for (unsigned i=0;i<(steps==3 ? 1u : steps);++i) {
            tick();tick(steps==3 ? L : R);wait(28);
        }
        expect(g.room().side==side && !g.turning(),command);
    } else if (op=="at") {
        std::string room;unsigned side;float y;
        input>>room>>side>>y;
        expect(room==sceneFiles[g.location] && g.room().side==side &&
               std::fabs(p.pos.y-y)<.12f,command);
    } else if (op=="depth") {
        float target=0;
        input>>target;
        expect(std::fabs(g.room().depth(p.pos)-target)<.01f,command);
    } else if (op=="checkpoint") {
        checkpoint();
    } else if (op=="layer") {
        std::string side;
        input>>side;
        expect((side=="back" && p.background) || (side=="front" && !p.background),command);
    } else if (op=="bag") {
        unsigned bits,keys,anti,maps;
        input>>bits>>keys>>anti>>maps;
        expect(g.inventory.bits==bits && g.inventory.keys==keys &&
               g.inventory.anti==anti && g.inventory.maps==maps,command);
    } else if (op=="cubes") {
        unsigned count;
        input>>count;
        expect(g.doorCubes()==count && !g.inventory.anti,command);
    } else if (op=="gate") {
        int i=p.door(g.room());
        expect(i>=0 && g.room().doors[i].gate(),"expected a cube gate");
        const auto& d=g.room().doors[i];
        expect(g.room().depth(p.pos)>=d.gateDepth()+1,"behind the gate");
        std::string want;
        input>>want;
        if (want=="closed") {
            unsigned lit;
            input>>lit;
            expect(lit<d.lock && !g.open(i) && !g.gates[i].motion &&
                   g.gates[i].lit==lit && g.gates[i].close>=1,"locked gate light count");
        } else if (want=="opening") {
            for (int j=0;j<90 && !g.gates[i].motion;++j) tick();
            expect(g.gates[i].motion>0 && !g.open(i) && g.rumble && g.gates[i].lit==d.lock,
                   "gate animation started");
        } else if (want=="height") {
            float height;
            expect(bool(input>>height),"expected gate height");
            // A snapshot, without giving the door any extra ticks to open.
            expect(std::fabs(g.gateOffset(i).y-height)<.05f && g.open(i)==(height==4),
                   "unexpected lift height or passability");
        } else if (want=="open") {
            for (int j=0;j<280 && !g.open(i);++j) tick();
            expect(g.open(i) && g.unlocked(i) && fabsf(g.gateOffset(i).y)==4,"gate stayed closed");
            settle();
        } else expect(false,command);
    } else if (op=="chime") {
        int mark=g.collector.chime;
        int delay=0;
        while (int(g.collector.chime)==mark && ++delay<=414) tick();
        expect(g.collector.shining>=0 && g.collector.untilChime==7 && g.collector.radius()==0,command);
        float radius=0;
        for (int i=0;i<13;++i) {
            tick();
            expect(g.collector.shining>=0 && g.collector.radius()>radius,"growing ring");
            radius=g.collector.radius();
        }
    } else if (op=="preview") {
        std::string destination; input>>destination;
        int node=g.preview.node;
        if (destination=="off") expect(node==-1,command);
        else if (destination=="key") expect(node==-2 && g.preview.scale>.9f,command);
        else expect(node>=0 && g.preview.scale>1.8f &&
                    destination==sceneFiles[g.story.nodes[node].level],command);
    } else if (op=="overlay") {
        unsigned kind,side;input>>kind>>side;
        expect(unsigned(g.overlay)==kind && (!kind || g.mapSide==side),command);
    } else if (op=="falls") {
        unsigned falls;input>>falls;
        expect(g.falls==falls,command);
    } else if (op=="pose") {
        std::string name; unsigned frame=0; input>>name>>frame;
        static constexpr const char* names[]={
#define ANIM(name,asset) #name,
#include "gomez.inc"
#undef ANIM
        };
        for (int i=0;i<800 && (name!=names[p.clip] || frame!=p.frameIndex);++i) tick();
        expect(name==names[p.clip] && p.frameIndex==frame,command);
    } else if (op=="reward") {
        unsigned kind; input>>kind;
        expect(unsigned(g.effect)==kind,command);
    } else if (op=="mark") {
        std::string label;input>>label;capture(label);
    } else if (op=="show") print("status");
    else expect(false,op);
    if (trace && op!="mark" && op!="show") print(command.c_str());
}
} // namespace

int main(int argc,char** argv) {
    if (argc<3) return 2;
    dataRoot=argv[1];
    assert(gomez.load(argv[1]));
    trace=getenv("FEZ_TRACE")!=nullptr;
    checkLandings=getenv("FEZ_CHECK_LANDINGS")!=nullptr;
    if (argc>=5) {
        dotTrack.open(argv[4]);
        assert(dotTrack.good());
        dotTrack<<"tick,x,y,left,top,right,bottom,act,page,scale\n";
    }
    loadSceneData(g);
    g.reset();
    if (argc==4 && std::string(argv[2])=="--roof-save") {
        std::ifstream tape(argv[3],std::ios::binary);
        uint32_t tag=0,count=0;
        tape.read(reinterpret_cast<char*>(&tag),4);
        tape.read(reinterpret_cast<char*>(&count),4);
        expect(tape && tag==0x334b5a46 && count>0 && count<=18000,"roof input header");
        fromBoot=true;
        autosaves.start(true);
        for (unsigned i=0;i<count;++i) {
            Step step{};
            tape.read(reinterpret_cast<char*>(&step),sizeof(step));
            expect(tape.good(),"truncated roof input");
            tick(step.held);
        }
        expect(g.flow.screen==Screen::Pause && g.player.background && autosaves.serial==14,
               "rooftop pause snapshot");
        autosaves.finish();
        return 0;
    }
    std::ifstream commands(argv[2]);
    assert(commands.good());
    std::string command;
    bool started=false;
    while (std::getline(commands,command)) {
        if (!started) {
            std::istringstream first(command.substr(0,command.find('#')));
            std::string op;
            if (first>>op) {
                if (op!="boot" && op!="fresh") g.resume(true);
                started=true;
            }
        }
        ++line;
        run(command);
    }
    print("end");
    temple.report();
    if (dotFrames)
        std::printf("Dot over %u frames, greatest displacement %.3f LCD pixels, %.3f during %u pans, "
                    "%.3f per corner after entrance\n",
                    dotFrames,biggestDotStep,biggestPanStep,panCount,biggestVertexStep);
    if (argc>=4) {
        wait(3);
        std::ofstream out(argv[3],std::ios::binary);
        out.write(fromBoot ? "FZK3" : fromStart ? "FZK2" : "FZK1",4);
        uint32_t n=uint32_t(path.size());
        out.write(reinterpret_cast<const char*>(&n),4);
        out.write(reinterpret_cast<const char*>(path.data()),path.size()*sizeof(Step));
        std::ofstream labels(std::string(argv[3])+".txt");
        for (auto& name:marks) labels<<name<<'\n';
        assert(out.good() && labels.good());
    }
    if (dotTrack.is_open()) {
        dotTrack.close();
        assert(dotTrack.good());
    }
    if (fromBoot) autosaves.finish();
    if (checkLandings) std::printf("OK: %u pause landings (%u in background), "
                                  "inventory, floor and layer stable for 30 steps\n",pauses.total,pauses.rear);
    return 0;
}
