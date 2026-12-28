#include <3ds.h>
#include "watch.hpp"
#include "room.hpp"
#include "storage.hpp"

namespace fez::watch {
namespace {
Thread worker;
LightEvent quit;
const char* path;
u32 context=0,frameNumber=0;
constexpr const char* names[]={
    "idle","input","update","audio","checkpoint","bottom","wait-gpu","prepare","left","right","submit",
    "trace","film","geometry","lighting","resolve-left","resolve-right","combine","swap","wait-lcd"
};
static_assert(sizeof(names)/sizeof(*names)==StageCount && StageCount<=32);
static_assert(LocationCount<=256 && unsigned(Screen::Flight)<32 && unsigned(Act::DotPan)<32);
const char* screenName(u32 screen) {
    switch (Screen(screen)) {
        case Screen::Flight: return "flight";
        case Screen::Zoom: return "zoom";
        case Screen::Play: return "play";
        case Screen::Pause: return "pause";
        default: return "menu";
    }
}

void monitor(void*) {
    u32 prev=0,last=0;
    unsigned quiet=0;
    while (LightEvent_WaitTimeout(&quit,1000000000LL)) {
        u32 value=__atomic_load_n(&context,__ATOMIC_RELAXED);
        u32 current=__atomic_load_n(&frameNumber,__ATOMIC_RELAXED);
        if (!value || value!=prev || current!=last || !aptIsActive()) quiet=0;
        else if (++quiet==5) {
            // One line per stall, never touch a save file. No SD I/O during
            // normal frames. A hard system lock can prevent even this write.
            if (FILE* f=fopen(path,"a")) {
                unsigned location=(value>>5)&255,screen=(value>>13)&31;
                fprintf(f,"time=%llu frame=%lu stage=%s scene=%s screen=%s(%u) phase=%lu act=%lu slot=%lu stereo=%lu\n",
                        osGetTime(),current,names[value&31],sceneFiles[location],screenName(screen),screen,
                        (value>>18)&3,(value>>20)&31,1+((value>>25)&3),(value>>27)&1);
                fclose(f);
            }
        }
        prev=value;
        last=current;
    }
}
} // namespace

void start(bool test) {
#ifdef FEZ_DIAGNOSTICS
    path=test ? "sdmc:/fez-stall.log" : FEZ_SAVE_DIRECTORY "/stall.log";
    // The test runner reuses the same SD root. Keep earlier stalls for
    // inspection without charging them to every subsequent replay.
    if (test) {
        char archive[80];
        snprintf(archive,sizeof archive,"sdmc:/fez-stall-%llu.log",osGetTime());
        rename(path,archive);
    }
#else
    (void)test;
    path=FEZ_SAVE_DIRECTORY "/stall.log";
#endif
    LightEvent_Init(&quit,RESET_STICKY);
    worker=threadCreate(monitor,nullptr,16384,0x2d,-2,false);
}
void frame(unsigned index) { __atomic_store_n(&frameNumber,index,__ATOMIC_RELAXED); }
void mark(Stage stage,const Game& g) {
    u32 value=stage==Idle ? 0 : u32(stage)|(u32(g.location)<<5)|(u32(g.flow.screen)<<13)|
              (u32(g.phase)<<18)|(u32(g.act)<<20)|(g.flow.slot<<25)|(u32(gfxIs3D())<<27);
    __atomic_store_n(&context,value,__ATOMIC_RELAXED);
}
void stop() {
    if (!worker) return;
    LightEvent_Signal(&quit);
    threadJoin(worker,U64_MAX);
    threadFree(worker);
    worker=nullptr;
}
} // namespace fez::watch
