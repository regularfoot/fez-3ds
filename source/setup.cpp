#include <3ds.h>
#include <string.h>
#include "boot_screen.hpp"
#include "storage.hpp"

extern "C" const uint8_t _binary_loading_bgr_start[];

namespace fez::storage {
namespace {
unsigned shown=101;
bool draw=false;
uint8_t* initialized[2]{};
#ifdef FEZ_DIAGNOSTICS
u64 started=0,stages[5]{};
unsigned swaps=0;
#endif
} // namespace

void beginLoading(bool visible) {
    draw=visible;
    shown=101;
    initialized[0]=initialized[1]=nullptr;
#ifdef FEZ_DIAGNOSTICS
    started=svcGetSystemTick();
    swaps=0;
    memset(stages,0,sizeof(stages));
#endif
    if (visible) {
        while (gspIsPresentPending(GFX_BOTTOM)) gspWaitForVBlank1();
        auto* pad=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,nullptr,nullptr);
        memset(pad,0,320*240*3);
        GSPGPU_FlushDataCache(pad,320*240*3);
        gfxScreenSwapBuffers(GFX_BOTTOM,false);
    }
    loading(0);
}

void checked(unsigned done,unsigned total) { loading(5*done/total); }

void loading(unsigned percent) {
#ifdef FEZ_DIAGNOSTICS
    constexpr unsigned milestones[]={5,11,74,94,100};
    for (unsigned i=0;i<5;++i)
        if (!stages[i] && percent>=milestones[i]) stages[i]=svcGetSystemTick()-started;
#endif
    if (!draw || percent==shown) return;
    // Do not block on a vblank per file. Write only an available back page.
    if (percent && percent<100 && gspIsPresentPending(GFX_TOP)) return;
    while (gspIsPresentPending(GFX_TOP)) gspWaitForVBlank0();
    auto* p=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,nullptr,nullptr);
    boot::Display top{p,400};
    if (p!=initialized[0] && p!=initialized[1]) {
        boot::illustration(top,_binary_loading_bgr_start);
        initialized[initialized[0]!=nullptr]=p;
    }
    boot::meter(top,percent,_binary_loading_bgr_start);
    GSPGPU_FlushDataCache(p,400*240*3);
    gfxScreenSwapBuffers(GFX_TOP,false);
    shown=percent;
#ifdef FEZ_DIAGNOSTICS
    ++swaps;
#endif
    if (percent==100) {
        while (gspIsPresentPending(GFX_TOP)) gspWaitForVBlank0();
        draw=false;
    }
}

#ifdef FEZ_DIAGNOSTICS
void timing(FILE* output) {
    auto ms=[](u64 ticks){ return unsigned(double(ticks)*1000/SYSCLOCK_ARM11+.5); };
    fprintf(output,"startup bundle=%u batch=%u scan=%u global=%u levels=%u textures=%u audioSave=%u totalMs=%u pages=%u\n",
            unsigned(bundled()),scanned(),ms(stages[0]),ms(stages[1]-stages[0]),ms(stages[2]-stages[1]),
            ms(stages[3]-stages[2]),ms(stages[4]-stages[3]),ms(stages[4]),swaps);
}
#endif

void instructions(const Result& result) {
    using namespace brand;
    using namespace boot;
    Display top{gfxGetFramebuffer(GFX_TOP,GFX_LEFT,nullptr,nullptr),400};
    Display pad{gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,nullptr,nullptr),320};
    backdrop(top);
    const char* heading=result.status==Status::Missing ? "GAME DATA REQUIRED" :
                        result.status==Status::Incompatible ? "DATA VERSION MISMATCH" :
                        result.status==Status::Incomplete ? "INCOMPLETE GAME DATA" : "COULD NOT LOAD";
    top.text(200,165,heading,gold);
    top.text(200,190,*result.name ? result.name : "FEZ 1.12 / PC",lavender,
             strlen(result.name)>26 ? 1 : 2);
    pad.box(0,0,320,240,night);
    pad.text(160,20,"ON YOUR COMPUTER",mint);
    pad.text(160,54,"RUN IMPORT.PYZ",ivory);
    pad.text(160,79,"CHOOSE YOUR FEZ FOLDER",ivory);
    pad.text(160,104,"THEN THE SD CARD ROOT",ivory);
    pad.box(20,136,280,37,violet);
    pad.text(160,147,"/3DS/FEZ/DATA",mint);
    if (result.status!=Status::LoadError)
        pad.text(82,202,"A  RECHECK",gold);
    pad.text(result.status==Status::LoadError ? 160 : 233,202,"START  EXIT",ivory);
    gfxFlushBuffers();
    gfxSwapBuffers();
    gspWaitForVBlank();
}
} // namespace fez::storage
