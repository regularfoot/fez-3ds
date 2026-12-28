#include <3ds.h>
#include <citro3d.h>
#include <sys/stat.h>
#include <string.h>
#include "render.hpp"
#include "panel.hpp"
#include "probe.hpp"
#include "benchmark.hpp"
#include "frame_budget.hpp"
#include "frame_gaps.hpp"
#include "storage.hpp"
#include "audio.hpp"
#include "watch.hpp"
#ifdef FEZ_PHYSICS_TEST
#include "../tests/approach.hpp"
#endif

using namespace fez;
namespace {
Game game;
Panel panel;
#ifdef FEZ_PHYSICS_TEST
#include "../tests/physics_checks.inc"
#include "../tests/static_views.inc"
#include "../tests/glasses_lcd.inc"
#endif

const char* start() {
    if (!gomez.load(FEZ_DATA_DIRECTORY)) return "gomez.bin";
    storage::loading(6);
    FILE* f=fopen(FEZ_DATA_DIRECTORY "/panel.bin","rb");
    if (!f) return "panel.bin";
    bool ok=panel.read(f);
    fclose(f);
    if (!ok) return "panel.bin";
    storage::loading(9);
    game.letterText=panel.text(Label::GEEZER_LETTER);
    return startRenderer(game);
}

void clearLowerScreen() {
    // Keep both pages under CPU control, independent of top-eye transfers.
    gfxSetDoubleBuffering(GFX_BOTTOM,true);
    for (unsigned i=0;i<2;++i) {
        while (gspIsPresentPending(GFX_BOTTOM)) gspWaitForVBlank1();
        u8* pixels=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,nullptr,nullptr);
        memset(pixels,0,320*240*3);
        GSPGPU_FlushDataCache(pixels,320*240*3);
        gfxScreenSwapBuffers(GFX_BOTTOM,false);
        probe::submitted(pixels);
    }
    while (gspIsPresentPending(GFX_BOTTOM)) gspWaitForVBlank1();
}

void refreshLowerScreen() {
    static LowerScreen lower;
    // Don't wait on the bottom display in the game loop. Keep the dirty
    // state pending until a writable back page is available.
    if (gspIsPresentPending(GFX_BOTTOM)) return;
    if (!lower.update(game)) return;
    auto* pixels=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,nullptr,nullptr);
    lower.draw(pixels,panel,game,mapPixels());
    GSPGPU_FlushDataCache(pixels,320*240*3);
    gfxScreenSwapBuffers(GFX_BOTTOM,false);
    probe::submitted(pixels);
}


static float axis(s16 value) {
    return fabsf(float(value))>25 ? fmaxf(-1.f,fminf(1.f,value/145.f)) : 0.f;
}
} // namespace

int main() {
    gfxInitDefault();
    bool newHardware=false;
    if (R_SUCCEEDED(APT_CheckNew3DS(&newHardware)) && newHardware)
        osSetSpeedupEnable(true);
    const auto test=probe::requested();
#ifdef FEZ_ATLAS_TEST
    if (test!=probe::Expedition) {
        if (FILE* f=fopen("sdmc:/fez-error.txt","w")) {
            fputs("Atlas: cannot open embedded replay\n",f);
            fclose(f);
        }
        gfxExit();
        return 1;
    }
#endif
#ifdef FEZ_PHYSICS_TEST
    const bool showLoading=true;
#else
    const bool showLoading=test==probe::Off || test==probe::Startup;
#endif
    storage::beginLoading(showLoading);
    auto data=storage::inspect(FEZ_DATA_DIRECTORY,storage::checked);
    while (data.status!=storage::Status::Ready) {
        if (test) {
            if (FILE* f=fopen("sdmc:/fez-error.txt","w")) {
                fprintf(f,"SD data (%d): %s\n",int(data.status),data.name);
                fclose(f);
            }
            gfxExit();
            return 1;
        }
        storage::instructions(data);
        bool retry=false;
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown()&KEY_START) break;
            if (hidKeysDown()&KEY_A) { retry=true; break; }
            gspWaitForVBlank();
        }
        if (!retry) { gfxExit(); return 0; }
        storage::beginLoading(showLoading);
        data=storage::inspect(FEZ_DATA_DIRECTORY,storage::checked);
    }
    if (const char* error=start()) {
        storage::Result problem{storage::Status::LoadError,{}};
        snprintf(problem.name,sizeof(problem.name),"%s",error);
        storage::instructions(problem);
        if (test) {
            FILE* f=fopen("sdmc:/fez-error.txt","w");
            if (f) { fprintf(f,"%s\n",error); fclose(f); }
        }
        while (!test && aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown()&KEY_START) break;
            gspWaitForVBlank();
        }
        gfxExit();
        return 1;
    }

    if (test) {
        game.replayEpoch=604800;
    } else {
        mkdir("sdmc:/3ds",0777);
        game.flow.boot(FEZ_SAVE_DIRECTORY);
        // An unavailable or damaged preference must not prevent startup.
        // Fall back to the primary translation, then the original panel.
        if (storage::multilingual() && !panel.changeLanguage(game,FEZ_DATA_DIRECTORY "/languages.bin")
            && game.flow.store.language<LanguageCount) {
            game.flow.store.language=LanguageCount;
            panel.changeLanguage(game,FEZ_DATA_DIRECTORY "/languages.bin");
        }
    }
#ifdef FEZ_PHYSICS_TEST
    FILE* physics=fopen("sdmc:/fez-physics.log","w");
    if (physics) fprintf(physics,"hardware=%s\n",newHardware ? "new":"old");
    int failures=physics ? physicsChecks(game,physics) : -1;
    if (physics) fclose(physics);
    if (failures<0) {
        stopRenderer();
        gfxExit();
        return 1;
    }
    game.newGame();
    game.flow.show(Screen::Play);
#endif
    if (test==probe::Expedition) {
        if (probe::boot()) game.flow.boot(probe::journal() ? "sdmc:/fez-replay" : nullptr);
        else if (probe::fresh()) game.newGame();
        else game.resume(true);
    }
    if (test==probe::Intro) game.flow.boot(nullptr);
    if (test==probe::Startup) game.flow.boot("sdmc:/fez-startup");
    if (test==probe::LightCheck) {
        game.resume(true);
        game.location=World;
        game.reset();
    }
    clearLowerScreen();
    const bool diagnostic=test==probe::Capture || test==probe::Route || test==probe::Stress;

    if (test!=probe::Pages) audio::start(test!=probe::Off);
    storage::loading(100);
    // Leave a boot record on SD even if a diagnostic replay is interrupted.
    // Replace it with the final GPU and timing counters before "stable".
#ifdef FEZ_DIAGNOSTICS
    auto writeStats=[]() {
        if (FILE* f=fopen("sdmc:/fez-render.log","w")) {
            rendererStats(f);
#ifdef FEZ_PHYSICS_TEST
            reportStillViews(f);
            reportGlasses(f);
#endif
            storage::timing(f);
            fclose(f);
        }
    };
    if (test) writeStats();
#endif
    static FrameGaps motion;
    aptHookCookie saveHook{};
    if (!test) {
        game.flow.startWriter();
        aptHook(&saveHook,[](APT_HookType event,void*) {
            if (event==APTHOOK_ONSUSPEND || event==APTHOOK_ONSLEEP || event==APTHOOK_ONEXIT) {
                motion.interrupt();
                game.flow.pollWrites(true);
            }
        },nullptr);
    }
    watch::start(test!=probe::Off);
    FrameClock display;
    float accumulator=0, angle=0, target=0;
    bool inspecting=false;
    Input input{};
    TouchControls touchControls{};
#ifdef FEZ_PORT_SYNC
    int testResult=1;
#endif
    for (unsigned frame=0; aptMainLoop(); ++frame) {
        watch::frame(frame);
        watch::mark(watch::Input,game);
        hidScanInput();
        u32 down=hidKeysDown(), held=hidKeysHeld();
        if (test && (down&KEY_START)) break;
        circlePosition circle{},right{};
        hidCircleRead(&circle);
        if (irrstSharedMem) hidCstickRead(&right);
        if (test) {
            circle=right={};
            probe::rightStick(frame,test,right);
            probe::keys(frame,test,game,down,held);
        }
        if (diagnostic && game.phase==Playing && game.location==House) {
            if (inspecting && (down&KEY_B)) {
                angle=target=0;
                input={};
                down&=~KEY_B;
            }
            if (inspecting || (held&KEY_Y)) {
                if (down&KEY_L) target-=1;
                if (down&KEY_R) target+=1;
            }
        } else if (down&(KEY_L|KEY_R)) {
            input.turn=(down&KEY_R) ? 1 : -1;
        }
        input.interact|=bool(down&KEY_X);
        input.interactHeld=bool(held&KEY_X);
        if (diagnostic && (down&KEY_B) && !game.speech()) game.reset();
        else input.back|=bool(down&KEY_B);
        input.start|=bool(down&KEY_START);
        input.map|=bool(down&KEY_SELECT);
        input.inventory|=bool(down&KEY_Y);
        if (down&KEY_UP) input.code=1;
        if (down&KEY_DOWN) input.code=2;
        if (down&KEY_LEFT) input.code=4;
        if (down&KEY_RIGHT) input.code=8;
        if (down&KEY_L) input.code=16;
        if (down&KEY_R) input.code=32;
        if (down&KEY_A) input.code=64;
        input.move=axis(circle.dx);
        float length=hypotf(right.dx,right.dy);
        float amount=length>25 ? bounded((length-25)/120)/length : 0;
        input.lookX=right.dx*amount;
        input.lookY=right.dy*amount;
        if (!test) {
            auto mode=TouchControls::Off;
            if (game.overlay==Overlay::Map && !game.speech()) mode=TouchControls::Map;
            else if (game.flow.screen==Screen::Play && game.phase==Playing &&
                     !game.cinematic() && game.player.clip!=Die) mode=TouchControls::Look;
            touchPosition touch{};
            if (held&KEY_TOUCH) hidTouchRead(&touch);
            touchControls.sample(input,mode,held&KEY_TOUCH,touch.px,touch.py);
        }
        // The New 3DS C-stick lacks a click. ZR maps to ClampLook.
        if (game.overlay==Overlay::Map) {
            if (down&KEY_ZL) input.zoom=-1;
            if (down&KEY_ZR) input.zoom=1;
        } else {
            input.clampLook|=bool(down&KEY_ZR);
            input.view|=bool(down&KEY_ZL);
        }
        if (held&KEY_DLEFT) input.move=-1;
        if (held&KEY_DRIGHT) input.move=1;
        float climb=axis(circle.dy);
        if (held&KEY_UP) climb=1;
        if (held&KEY_DOWN) climb=-1;
        if (climb!=0) input.climb=climb;
        input.jumpHeld=bool(held&KEY_A);
        if (down&KEY_A) {
            input.jump=true;
            input.drop=bool(held&KEY_DOWN);
        }
        float dt=test==probe::Expedition || test==probe::Intro || test==probe::LightCheck || test==probe::Startup ||
            test==probe::Endings || test==probe::Rooms || test==probe::Gateways || test==probe::Speed ||
            test==probe::Glasses || test==probe::Selectors || test==probe::Survey || test==probe::Titles ||
            test==probe::Grips || test==probe::ParlorView || test==probe::InteriorViews || test==probe::ViewReturn
            ? Tick : test ? 1.f/60 : display.steps*(1.f/60);
        float step=dt*2.7f;
        angle+=fminf(step,fmaxf(-step,target-angle));
        if (angle==target && fabsf(angle)>=4) angle=target=fmodf(angle,4.f);
        inspecting=angle!=0 || target!=0;
        if (test) accumulator+=dt;
        unsigned updates=display.steps;
        if (test) {
            updates=0;
            while (accumulator>=Tick) { accumulator-=Tick; ++updates; }
        }
        bool advanced=false;
        watch::mark(watch::Update,game);
        if (updates) audio::syncCrystals(game);
        // Production can advance six ticks per frame. Diagnostics and
        // inspection keep their existing capture and camera clocks.
        bool catchUp=!test && !inspecting && updates>1;
        float soundDt=catchUp ? dt/updates : dt;
        for (unsigned i=0;i<updates;++i) {
            if (!inspecting) game.tick(input);
            if (catchUp && i+1<updates) audio::update(game,angle,soundDt,true);
            input.jump=input.drop=false;
            input.interact=input.back=input.start=false;
            input.map=input.inventory=input.clampLook=input.view=false;
            input.code=0;
            input.turn=0;
            input.zoom=0;
            input.dragX=input.dragY=0;
            input.climb=climb;
            advanced=true;
        }
        if (advanced) input.climb=0;
        auto& store=game.flow.store;
        if (store.languageMask && store.language!=panel.language &&
            !panel.changeLanguage(game,FEZ_DATA_DIRECTORY "/languages.bin")) {
            store.language=panel.language;
            game.flow.writeError=true;
            ++game.flow.version;
        }
#ifdef FEZ_PHYSICS_TEST
        if (test==probe::Speed) bench::focus(game);
#endif
        if (test==probe::Expedition && probe::skipDraw(frame)) continue;
        bench::split(bench::Simulation);
        watch::mark(watch::Sound,game);
        audio::update(game,angle,soundDt);
        if (test==probe::Survey || test==probe::InteriorViews) probe::survey(frame,game);
        if (test==probe::Pages) game.page=int(frame%(game.story.count+1))-1;
        if (test==probe::LightCheck && frame<240) game.sun.hour=frame*.1;
        if ((!test || test==probe::Startup || probe::journal()) && game.flow.screen==Screen::Play) {
            watch::mark(watch::Save,game);
            game.flow.checkpoint(game);
        }
        // Never open a log from the game loop while moving or from a HOME
        // callback. Wait for the pause menu and any outstanding save.
        // Audio also runs while the player stands still.
        if (!test && game.flow.screen==Screen::Play) motion.dirty=true;
        if (!test && motion.dirty && !game.flow.saving &&
            (game.flow.screen==Screen::Pause || game.flow.screen==Screen::Main ||
             game.flow.screen==Screen::Exit)) {
            motion.dirty=false;
            if (FILE* f=fopen(FEZ_SAVE_DIRECTORY "/frame-gaps.log","w")) {
                motion.report(f,SYSCLOCK_ARM11);
                audio::report(f);
                fclose(f);
            }
        }
        if (game.flow.screen==Screen::Exit && game.flow.time>=.35f) break;
        watch::mark(watch::Lower,game);
        const auto lowerStart=test ? 0 : svcGetSystemTick();
        refreshLowerScreen();
        watch::mark(watch::WaitLCD,game);
#ifdef FEZ_DIAGNOSTICS
        if (test==probe::Speed) bench::wait();
#endif
        const auto waiting=test ? 0 : svcGetSystemTick();
        // The CPU-owned map has its own pending check. Only capture tests
        // need to wait for both pages. Always retire the previous GPU list.
        auto syncDisplay=[test] {
            if (test && test!=probe::Speed) C3D_FrameSync();
            else waitForTopRefresh([]{ return C3D_FrameCounter(0); },
                                   []{ gspWaitForAnyEvent(); });
        };
        syncDisplay();
        const auto synced=test ? 0 : svcGetSystemTick();
        watch::mark(watch::WaitGPU,game);
        if (!C3D_FrameBegin(0)) {
            motion.interrupt();
            continue;
        }
        // Preserve the simulation tick and the deterministic replay clock.
        // Only the automatic benchmark measures the paced production path.
        if (!test || test==probe::Speed) {
            if (game.sight.active && game.flow.screen==Screen::Play &&
                game.overlay==Overlay::None && !bench::samples() &&
                display.needsSecondBlank(C3D_FrameCounter(0)))
                syncDisplay();
            display.sync(C3D_FrameCounter(0));
            if (!test) motion.begin(game,frame,display.previous,waiting,svcGetSystemTick(),lowerStart,synced);
        }
#ifdef FEZ_DIAGNOSTICS
        if (test==probe::Speed) bench::begin();
#endif
        if (test) probe::record(frame,test,game);
        watch::mark(watch::Scene,game);
        float slider=test ? probe::depth(frame,test) : bounded(osGet3DSliderState());
        if (!game.flow.store.stereo) slider=0;
        bool ok=render(game,panel,angle,slider>.01f ? slider : 0.f,probe::reference(),
                       !test || test==probe::Speed || test==probe::ViewReturn);
        if (test) probe::trackBuffer(game);
        watch::mark(watch::Submit,game);
        submitFrame(game);
        if (!test) motion.end(svcGetSystemTick(),gfxIs3D(),screenSamples());
#ifdef FEZ_DIAGNOSTICS
        if (test==probe::Speed) bench::end(gfxIs3D(),screenSamples());
#endif
        watch::mark(watch::Idle,game);
        if (!ok) {
            consoleInit(GFX_BOTTOM,nullptr);
            printf("Cannot load %s.\nCheck the SD card.\nSTART: exit.\n",sceneFiles[game.location]);
            while (!test && aptMainLoop()) {
                hidScanInput();
                if (hidKeysDown()&KEY_START) break;
                gspWaitForVBlank();
            }
            break;
        }
        if (test && probe::done(frame,test)) {
#ifdef FEZ_PHYSICS_TEST
            if (!checkStillViews()) ++failures;
            if (!checkGlasses()) ++failures;
#endif
#ifdef FEZ_PORT_SYNC
            testResult=0;
#endif
            break;
        }
    }
    watch::stop();
    if (test) {
        game.replayEpoch=604800;
#ifdef FEZ_DIAGNOSTICS
        writeStats();
#endif
        probe::finish(game);
    } else if (game.flow.screen==Screen::Play) game.flow.checkpoint(game,true);
    if (!test) {
        aptUnhook(&saveHook);
        game.flow.stopWriter();
    }
    audio::stop();
    stopRenderer();
#ifdef FEZ_PHYSICS_TEST
    consoleInit(GFX_BOTTOM,nullptr);
    printf("Physics failures: %d\n",failures);
    bench::summary();
#ifdef FEZ_PORT_SYNC
    if (failures) testResult=1;
#else
    printf("See fez-physics.log and fez-render.log\nPress START to exit.\n");
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown()&KEY_START) break;
        gspWaitForVBlank();
    }
#endif
#endif
    gfxExit();
#ifdef FEZ_PORT_SYNC
    return testResult;
#else
    return 0;
#endif
}
