#ifdef FEZ_DIAGNOSTICS
#include "benchmark.hpp"
#ifdef FEZ_PHYSICS_TEST
#include "../tests/physics_reports.hpp"
#endif
#include "room.hpp"
#include <3ds.h>
#include <citro3d.h>
#include <string.h>

namespace fez::bench {
namespace {
constexpr unsigned Warm=30, Count=120, Span=Warm+Count+1;
#ifdef FEZ_PHYSICS_TEST
enum Path { NoHoles, FullScreen, Bounded, RedCyan, Adaptive, Paths };
constexpr const char* labels[]={"no-holes","full-screen","bounded","red-cyan","adaptive"};
#else
enum Path { Original, Full, Half, Native, Automatic, Paths };
constexpr const char* labels[]={"before","full","half","native","auto"};
#endif
enum Subject { Play, Goggles, Logo };
struct Trial { unsigned room; bool stereo,turn; Subject subject=Play; };
constexpr Trial trials[]={
#ifdef FEZ_PHYSICS_TEST
    {AreaRails,false,false},{AreaRails,true,false},
    {Waterfall,true,true},{AreaRails,true,true},
#else
    {House,false,false},{House,true,false},
    {Village,false,false},{Village,true,false},
    {World,false,true},{World,true,true},
    {Nature,true,false},{Waterfall,true,false},
    {AreaClock,true,false},{AreaMineWrap,true,false},
    {AreaLava,true,false},{AreaObservatory,true,false},
    {World,true,false,Goggles},{House,true,false,Logo},
#endif
};
constexpr unsigned Runs=sizeof(trials)/sizeof(*trials)*Paths;
#ifdef FEZ_PHYSICS_TEST
constexpr unsigned interval(unsigned) { return 1; }
#else
constexpr unsigned interval(unsigned index) {
    return index%Paths==Automatic && trials[index/Paths].subject==Goggles ? 2 : 1;
}
#endif
struct Totals {
#ifdef FEZ_PHYSICS_TEST
    unsigned composed=0,holes=0,peak=0,quads=0;
#endif
    uint32_t segments[SegmentCount]{};
    uint32_t usec=0,vblanks=0,misses=0,noSync=0;
    uint32_t logic=0,render=0,queue=0,wait=0;
    uint32_t triangles=0,calls=0,stereo=0,one=0,two=0,four=0;
    uint32_t p50=0,p95=0,p99=0,worst=0,cpu95=0,gpu95=0;
};
Totals results[Runs];
uint32_t intervals[Count],cpu[Count],gpu[Count];
bool active;
unsigned run,step;
u64 first,before,acquired,stamp;
u32 refresh;
unsigned faces,draws;
const Trial& trial() { return trials[run/Paths]; }
uint32_t us(u64 ticks) { return uint32_t(float(ticks)*(1000000.f/SYSCLOCK_ARM11)+.5f); }
void sort(uint32_t* list) {
    // At most 120 entries. Only executed after the measurement window.
    for (unsigned i=1;i<Count;++i) {
        uint32_t v=list[i];
        unsigned j=i;
        while (j && list[j-1]>v) { list[j]=list[j-1]; --j; }
        list[j]=v;
    }
}
}
void reset(bool enabled) {
    active=enabled;
    run=step=0;
    if (active) for (auto& t:results) t={};
}
#ifdef FEZ_PHYSICS_TEST
bool reference() { return false; }
static void saveTrial(unsigned index);
bool fullRiftPass() { return active && run%Paths==FullScreen; }
void focus(Game& g) {
    // Keep the same cluster framed across all paths and quarter-turns.
    g.camera=trial().room==AreaRails ? Vec3{25,18,6} : Vec3{19,26,9};
}
void effects(bool composed,unsigned visible,unsigned quads) {
    if (!active || step<Warm || step==Span-1) return;
    results[run].composed+=composed;
    auto& t=results[run];
    t.holes+=quads!=0;
    if (visible>t.peak) t.peak=visible;
    if (quads>t.quads) t.quads=quads;
}
void summary() {
    if (run+1!=Runs || step!=Span-1) {
        printf("FPS test interrupted\n");
        return;
    }
    if (!reports::archive(envIsHomebrew())) printf("Could not archive both runs\n");
    for (unsigned i=0;i<Runs;++i) {
        const auto& t=results[i];
        bool stereo=trials[i/Paths].stereo;
        bool color=stereo && i%Paths==RedCyan;
        bool ok=t.composed==(color ? Count : 0) && t.stereo==(stereo && !color ? Count : 0)
             && t.one+t.two+t.four==Count && (color ? t.one==Count : i%Paths==Adaptive || t.four==Count)
             && (i%Paths==NoHoles ? !t.holes : t.holes==Count && t.peak>=8);
        const char* name=i%Paths==RedCyan && !stereo ? "locked" : labels[i%Paths];
        printf("%s %s %-11s %5.1f FPS %s\n",trials[i/Paths].room==Waterfall ? "Falls" :
               trials[i/Paths].turn ? "Spin " : "Rails",stereo ? "3D":"2D",name,
               t.usec ? 1e6*Count/t.usec : 0.,ok ? "":"CHECK");
    }
}
// Restoring the default display after anaglyph also restores the game's
// sampling budget. The renderer overrides the fixed rate for active anaglyph.
unsigned samples() { return active && run%Paths!=Adaptive ? 4 : 0; }
#else
bool reference() { return active && run%Paths==Original; }
unsigned samples() {
    if (!active || run%Paths==Automatic) return 0;
    return run%Paths==Native ? 1 : run%Paths==Half ? 2 : 4;
}
#endif
void input(unsigned frame,Game& g,uint32_t& down,uint32_t& held) {
    first=stamp=svcGetSystemTick();
    run=frame/Span;
    step=frame%Span;
    faces=draws=0;
    if (!step) {
        g.newGame();
        g.location=trial().room;
        g.mailRead=true;
        g.fez=g.dotDone=g.metElder=g.location!=House && g.location!=Village;
        g.entry=0;
#ifdef FEZ_PHYSICS_TEST
        g.holeSeed=123;
        g.flow.store.worldScale=Store::MinScale;
        g.flow.store.stereo=true;
        g.flow.store.anaglyph=run%Paths==RedCyan;
        // The first pass has no glasses. The second unlocks them in RAM.
        if (trial().stereo) g.history.global|=WorldHistory::Stereo;
#endif
        g.reset();
#ifdef FEZ_PHYSICS_TEST
        g.progress.hints|=1u<<BlackHoleHelp;
        focus(g);
        g.holes.enabled=run%Paths!=NoHoles;
        for (auto& h:g.holes.image) h.age=1;
#endif
        g.progress.visit(g.location);
        g.sun.hour=17.75;
        g.lockDoor=false;
        if (trial().subject==Goggles) {
            g.history.global|=WorldHistory::FirstPerson;
            g.progress.hints|=1u<<MapHelp;
        }
        if (trial().subject==Logo) {
            // Fixed pulse stream for all five runs. Measure the overlap
            // of the coloured passes with the accelerating zoom.
            g.flow.fake=true;
            g.flow.logo={};
            g.flow.logo.start();
            g.flow.show(Screen::Stars);
            g.flow.time=1.5f;
        }
    }
    if (trial().subject==Logo) return;
    if (trial().subject==Goggles) {
        if (step==3) down=held=KEY_ZL;
        if (step>=40 && step<70) held=KEY_DDOWN;
        if (step>=70 && step<104) held=KEY_DRIGHT;
        if (step>=104 && step<136) held=KEY_DUP;
        return;
    }
    if (step<Warm) return;
    unsigned t=step-Warm;
    if (trial().turn) {
        if (t%30==0) down=held=KEY_R;
    } else if (trial().room==House || trial().room==Village) {
        if (t<35 || (t>=60 && t<95)) held=t<35 ? KEY_DRIGHT : KEY_DLEFT;
        if (t==8 || t==68) down=KEY_A;
        if ((t>=8 && t<16) || (t>=68 && t<76)) held|=KEY_A;
    }
}
float slider() {
#ifdef FEZ_PHYSICS_TEST
    if (run%Paths==RedCyan) return 0.f;
#endif
    return trial().stereo ? 1.f : 0.f;
}
bool stop(unsigned frame) { return frame+1>=Runs*Span; }
bool mark(unsigned frame,char (&name)[32]) {
    if (frame%Span!=Warm-3 && frame%Span!=Warm+Count) return false;
    snprintf(name,sizeof(name),"bench-%02u-%c",frame/Span,frame%Span<Warm ? 'a':'b');
    return true;
}
void geometry(unsigned triangles,unsigned calls) {
    if (active) { faces+=triangles; draws+=calls; }
}
void split(Segment segment) {
    if (!active || step<Warm || step==Span-1) return;
    auto now=svcGetSystemTick();
    results[run].segments[segment]+=us(now-stamp);
    stamp=now;
}
// The uncovered part of the left queue is a GPU wait, not CPU work.
static uint32_t firstWait;
void overlap(unsigned us) { firstWait=us; }
void wait() { split(Sound); before=svcGetSystemTick(); }
void begin() {
    const auto now=svcGetSystemTick();
    auto counter=C3D_FrameCounter(0);
    // The just-finished queue belongs to the previous input. The first
    // and last acquisition bracket exactly Count submitted frames.
    if (step>Warm) {
        auto& t=results[run];
        unsigned i=step-Warm-1;
        unsigned delta=counter-refresh;
        t.vblanks+=delta;
        t.misses+=delta>interval(run);
        t.noSync+=delta<interval(run);
        intervals[i]=us(now-acquired);
        t.usec+=intervals[i];
        gpu[i]=firstWait+uint32_t(C3D_GetDrawingTime()*1000+.5f);
        t.queue+=gpu[i];
        if (i==Count-1) {
            sort(intervals); sort(cpu); sort(gpu);
            t.p50=intervals[Count/2-1];
            t.p95=intervals[Count*95/100-1];
            t.p99=intervals[(Count*99+99)/100-1];
            t.worst=intervals[Count-1];
            t.cpu95=cpu[Count*95/100-1];
            t.gpu95=gpu[Count*95/100-1];
#ifdef FEZ_PHYSICS_TEST
            // The final sample is complete. SD writes here are outside
            // both measurement windows, before the next warmup.
            saveTrial(run);
#endif
        }
    }
    acquired=stamp=now;
    refresh=counter;
}
void end(bool stereo,unsigned samples) {
    split(Submit);
    if (step<Warm || step==Span-1) return;
    auto& t=results[run];
    uint32_t render=us(svcGetSystemTick()-acquired), logic=us(before-first);
    render-=firstWait<render ? firstWait : render;
    t.wait+=us(acquired-before)+firstWait;
    t.logic+=logic;
    t.render+=render;
    cpu[step-Warm]=logic+render;
    t.triangles+=faces; t.calls+=draws;
    t.stereo+=stereo;
    t.one+=samples==1; t.two+=samples==2; t.four+=samples==4;
}
static void reportRange(FILE* out,unsigned firstTrial,unsigned endTrial) {
    for (unsigned i=firstTrial;i<endTrial;++i) {
        const auto& t=results[i];
        const auto& s=trials[i/Paths];
#ifdef FEZ_PHYSICS_TEST
        fprintf(out,"fps=%.2f composed=%u holeFrames=%u peakVolumes=%u peakQuads=%u ",
                t.usec ? 1e6*Count/t.usec : 0.,t.composed,t.holes,t.peak,t.quads);
#endif
        fprintf(out,"trial=%u scene=%s mode=%s eyes=%u turn=%u elapsed=%lu blanks=%lu missed=%lu unsynced=%lu "
                "p50=%lu p95=%lu p99=%lu worst=%lu logic=%lu render=%lu gpu=%lu wait=%lu cpu95=%lu gpu95=%lu "
                "triangles=%lu draws=%lu stereo=%lu x1=%lu x2=%lu x4=%lu interval=%u\n",
                i,s.subject==Logo ? "title" : s.subject==Goggles ? "glasses" : sceneFiles[s.room],
                labels[i%Paths],s.stereo ? 2 : 1,unsigned(s.turn),
                t.usec,t.vblanks,t.misses,t.noSync,t.p50,t.p95,t.p99,t.worst,t.logic/Count,t.render/Count,
                t.queue/Count,t.wait/Count,t.cpu95,t.gpu95,t.triangles/Count,t.calls/Count,t.stereo,t.one,t.two,t.four,interval(i));
        fprintf(out,"profile=%u",i);
        constexpr const char* names[]={"sim","sound","setup","sky","terrain","residents","environment",
                                       "collectibles","contact","player","shadows","liquid","rain",
                                       "grade","prizes","effects","submit"};
        static_assert(sizeof(names)/sizeof(*names)==SegmentCount);
        for (unsigned j=0;j<SegmentCount;++j) fprintf(out," %s=%lu",names[j],t.segments[j]/Count);
        fputc('\n',out);
    }
}
#ifdef FEZ_PHYSICS_TEST
static void saveTrial(unsigned index) {
    if (FILE* f=fopen("sdmc:/fez-trials.log",index ? "a" : "w")) {
        reportRange(f,index,index+1);
        fclose(f);
    }
}
#endif
void report(FILE* out) {
    if (!active || !out || run+1!=Runs || step!=Span-1) return;
#ifdef FEZ_PHYSICS_TEST
    fprintf(out,"bench=rifts runs=%u warm=%u count=%u adaptive=1 anaglyph1x=1\n",Runs,Warm,Count);
#else
    fprintf(out,"bench=2 runs=%u warm=%u count=%u\n",Runs,Warm,Count);
#endif
    reportRange(out,0,Runs);
}
} // namespace fez::bench
#endif
