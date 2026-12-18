#include <3ds.h>
#include <citro3d.h>
#include <sys/stat.h>
#include <string.h>
#include "render.hpp"
#include "panel.hpp"
#include "probe.hpp"
#include "storage.hpp"
#include "audio.hpp"
#include "watch.hpp"

using namespace fez;
namespace {
Game game;
Panel panel;

const char* start() {
    if (!gomez.load(FEZ_DATA_DIRECTORY)) return "gomez.bin";
    FILE* f=fopen(FEZ_DATA_DIRECTORY "/panel.bin","rb");
    if (!f) return "panel.bin";
    bool ok=panel.read(f);
    fclose(f);
    if (!ok) return "panel.bin";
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
    const auto test=probe::requested();
    auto data=storage::inspect(FEZ_DATA_DIRECTORY);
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
        data=storage::inspect(FEZ_DATA_DIRECTORY);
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
        if (FILE* f=fopen("sdmc:/fez-render.log","w")) { rendererStats(f); fclose(f); }
    } else {
        mkdir("sdmc:/3ds",0777);
        game.flow.boot(FEZ_SAVE_DIRECTORY);
    }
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
    watch::start(test!=probe::Off);
    u64 last=osGetTime();
    float accumulator=0, angle=0, target=0;
    bool inspecting=false;
    Input input{};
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
        // The New 3DS C-stick lacks a click. ZR maps to ClampLook.
        if (game.overlay==Overlay::Map) {
            if (down&KEY_ZL) input.zoom=-1;
            if (down&KEY_ZR) input.zoom=1;
        } else input.clampLook|=bool(down&KEY_ZR);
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
        u64 now=osGetTime();
        float dt=test==probe::Expedition || test==probe::Intro || test==probe::LightCheck || test==probe::Startup
            ? Tick : test ? 1.f/60 : fminf(.1f,float(now-last)/1000);
        last=now;
        float step=dt*2.7f;
        angle+=fminf(step,fmaxf(-step,target-angle));
        if (angle==target && fabsf(angle)>=4) angle=target=fmodf(angle,4.f);
        inspecting=angle!=0 || target!=0;
        accumulator+=dt;
        bool advanced=false;
        watch::mark(watch::Update,game);
        while (accumulator>=Tick) {
            if (!inspecting) game.tick(input);
            input.jump=input.drop=false;
            input.interact=input.back=input.start=false;
            input.map=input.inventory=input.clampLook=false;
            input.code=0;
            input.turn=0;
            input.zoom=0;
            input.climb=climb;
            advanced=true;
            accumulator-=Tick;
        }
        if (advanced) input.climb=0;
        if (test==probe::Expedition && probe::skipDraw(frame)) continue;
        watch::mark(watch::Sound,game);
        audio::update(game,angle,dt);
        if (test==probe::Pages) game.page=int(frame%(game.story.count+1))-1;
        if (test==probe::LightCheck && frame<240) game.sun.hour=frame*.1;
        if ((!test || test==probe::Startup || probe::journal()) && game.flow.screen==Screen::Play) {
            watch::mark(watch::Save,game);
            game.flow.checkpoint(game);
        }
        if (game.flow.screen==Screen::Exit && game.flow.time>=.35f) break;
        watch::mark(watch::Lower,game);
        refreshLowerScreen();
        watch::mark(watch::WaitGPU,game);
        if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW)) continue;
        if (test) probe::record(frame,test,game);
        watch::mark(watch::Scene,game);
        float slider=test ? probe::depth(frame,test) : bounded(osGet3DSliderState());
        if (!game.flow.store.stereo) slider=0;
        bool ok=render(game,panel,angle,slider>.01f ? slider : 0.f,probe::reference());
        if (test) probe::trackBuffer(game);
        watch::mark(watch::Submit,game);
        submitFrame();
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
        if (test && probe::done(frame,test)) break;
    }
    watch::stop();
    if (test) {
        if (FILE* f=fopen("sdmc:/fez-render.log","w")) { rendererStats(f); fclose(f); }
        probe::finish(game);
    } else if (game.flow.screen==Screen::Play) game.flow.checkpoint(game,true);
    audio::stop();
    stopRenderer();
    gfxExit();
    return 0;
}
