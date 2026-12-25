#include "storage.hpp"
#include <3ds.h>
#include "audio.hpp"
#include "room.hpp"
#include "probe.hpp"
#include <string.h>

namespace fez::audio {
namespace {
constexpr unsigned NumBuffers=5, Frames=BufferFrames;
constexpr unsigned StereoBytes=Frames*2*sizeof(int16_t);
Mixer mixer;
Listener listener;
Mix pending;
LightLock lock;
LightEvent ready;
ndspWaveBuf buffers[NumBuffers];
Thread worker;
int16_t* pool;
bool online, stopping, test;
int setup=-1;
unsigned rendered, underruns, drops, discarded;
unsigned playingPlan,playingMs;

void wake(void*) { LightEvent_Signal(&ready); }

void service(void*) {
    unsigned next=0;
    while (true) {
        LightEvent_WaitTimeout(&ready,12000000);
        LightLock_Lock(&lock);
        bool exit=stopping;
        LightLock_Unlock(&lock);
        if (exit) break;
        unsigned available=0;
        for (auto& b:buffers)
            if (b.status==NDSP_WBUF_DONE || b.status==NDSP_WBUF_FREE) ++available;
        if (rendered && available==NumBuffers) ++underruns;
        for (unsigned i=0;i<available;++i) {
            auto& b=buffers[next];
            if (b.status!=NDSP_WBUF_DONE && b.status!=NDSP_WBUF_FREE) break;
            LightLock_Lock(&lock);
            Mix msg=pending;
            pending.count=0;
            pending.quietVoice=false;
            LightLock_Unlock(&lock);
            mixer.render(msg,b.data_pcm16,Frames);
            LightLock_Lock(&lock);
            playingPlan=mixer.currentPlan;
            // Publish the beginning of the currently audible buffer.
            unsigned queued=(NumBuffers-available+i+1)*Frames;
            playingMs=mixer.scoreTime>queued ? unsigned((mixer.scoreTime-queued)*1000/Rate) : 0;
            LightLock_Unlock(&lock);
            DSP_FlushDataCache(b.data_pcm16,StereoBytes);
            b.nsamples=Frames;
            ndspChnWaveBufAdd(0,&b);
            ++rendered;
            next=(next+1)%NumBuffers;
        }
    }
}
} // namespace

bool start(bool probe) {
    test=probe;
    if (!mixer.open(FEZ_DATA_DIRECTORY "/audio.bin",effectBudget(envGetHeapSize()))) {
        setup=-4;
        return false;
    }
    setup=ndspInit();
    if (R_FAILED(setup)) return false;
    online=true;
    pool=(int16_t*)linearAlloc(StereoBytes*NumBuffers);
    if (!pool) { setup=-2; return false; }
    LightLock_Init(&lock);
    LightEvent_Init(&ready,RESET_ONESHOT);
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspSetMasterVol(probe ? .12f : 1.f);
    ndspChnReset(0);
    ndspChnSetFormat(0,NDSP_FORMAT_STEREO_PCM16);
    ndspChnSetInterp(0,NDSP_INTERP_POLYPHASE);
    ndspChnSetRate(0,Rate);
    float gain[12]={1,1};
    ndspChnSetMix(0,gain);
    for (unsigned i=0;i<NumBuffers;++i) buffers[i].data_pcm16=pool+2*i*Frames;
    worker=threadCreate(service,nullptr,32768,0x2a,-2,false);
    if (!worker) { setup=-3; return false; }
    ndspSetCallback(wake,nullptr);
    LightEvent_Signal(&ready);
    return true;
}

void syncCrystals(Game& g) {
    // Diagnostic tapes and consoles without a DSP use the deterministic
    // fixed-step clock. During ordinary play, resync after SD loads or a
    // suspended frame using the same sample cursor as the tracked song.
    if (!worker || test || !g.room().cmy()) return;
    LightLock_Lock(&lock);
    unsigned plan=playingPlan,ms=playingMs;
    LightLock_Unlock(&lock);
    if (!plan || (plan-1)/2!=g.location) return;
    if (ms>g.crystalMs+40 || g.crystalMs>ms+40) g.crystalMs=ms;
}

void update(const Game& g,float inspect,float dt) {
    if (!worker) return;
    Mix msg{};
    listener.update(msg,g,mixer,inspect,dt);
    msg.volumes(g.flow.store.sound*.1f,g.flow.store.music*.1f);
    probe::trackSound(msg);
    LightLock_Lock(&lock);
    discarded+=pending.enqueue(msg);
    LightLock_Unlock(&lock);
}

void stop() {
    if (worker) {
        ndspSetCallback(nullptr,nullptr);
        LightLock_Lock(&lock);
        stopping=true;
        LightLock_Unlock(&lock);
        LightEvent_Signal(&ready);
        threadJoin(worker,U64_MAX);
        threadFree(worker);
        worker=nullptr;
    }
    if (online) {
        drops=ndspGetDroppedFrames();
        ndspChnWaveBufClear(0);
        ndspExit();
    }
    if (pool) linearFree(pool);
    mixer.close();
#ifdef FEZ_DIAGNOSTICS
    if (test) {
        FILE* f=fopen("sdmc:/fez-audio.txt","wb");
        if (!f) return;
        fprintf(f,"setup=%d buffers=%u underruns=%u dropped=%u readErrors=%u discarded=%u peak=%u limited=%u heap=%lu cached=%u fxBytes=%u\n",
                setup,rendered,underruns,drops,mixer.errors,discarded,mixer.peak,mixer.clipped,
                (unsigned long)envGetHeapSize(),mixer.fxCount,mixer.fxBytes);
        for (unsigned i=0;i<Effects;++i)
            if (mixer.started[i]) fprintf(f,"%u %u\n",i,mixer.started[i]);
        fclose(f);
    }
#endif
}
} // namespace fez::audio
