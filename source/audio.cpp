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
unsigned playingPlan,playingMs,destination;
struct Delivery {
    unsigned buffers,underruns,reads,errors,worstTicks;
    unsigned background,failed,worstRead;
} deliveries[LocationCount]{};

void wake(void*) { LightEvent_Signal(&ready); }

bool writable(const ndspWaveBuf& b) {
    return b.status==NDSP_WBUF_DONE || b.status==NDSP_WBUF_FREE;
}

// One request at a time. The reader owns a separate file cursor and
// writes only the bytes of a reserved page. The mixer alone updates the
// cache map, including when a slow read misses its deadline.
struct Reader {
    FILE* file=nullptr;
    Thread thread=nullptr;
    LightEvent request{},done{};
    Stream* page=nullptr;
    bool ok=true;
    unsigned readTicks=0;

    static void run(void* data) {
        auto& self=*static_cast<Reader*>(data);
        for (;;) {
            LightEvent_Wait(&self.request);
            if (!self.page) return;
            u64 start=svcGetSystemTick();
            self.ok=self.page->read(self.file);
            self.readTicks=unsigned(svcGetSystemTick()-start);
            LightEvent_Signal(&self.done);
        }
    }

    void start() {
        file=fopen(FEZ_DATA_DIRECTORY "/audio.bin","rb");
        if (!file) return;
        LightEvent_Init(&request,RESET_ONESHOT);
        LightEvent_Init(&done,RESET_ONESHOT);
        thread=threadCreate(run,this,16384,0x2b,-2,false);
        if (!thread) {
            fclose(file);
            file=nullptr;
        }
    }

    void collect() {
        if (page && LightEvent_TryWait(&done)) {
            mixer.publish(page,ok);
            page=nullptr;
            if (mixer.currentPlan && mixer.currentPlan<=RoomPlans) {
                LightLock_Lock(&lock);
                auto& row=deliveries[(mixer.currentPlan-1)/2];
                ++row.background;
                row.failed+=!ok;
                if (row.worstRead<readTicks) row.worstRead=readTicks;
                LightLock_Unlock(&lock);
            }
        }
    }

    void submit(unsigned upcoming) {
        if (page) return;
        // A missing second handle, a tight heap or an I/O failure should
        // leave us with the original handle and a working read-ahead path.
        if (!thread || !ok) { mixer.prefetch(upcoming); return; }
        page=mixer.nextPage(upcoming);
        if (page) LightEvent_Signal(&request);
    }

    void stop() {
        if (thread) {
            if (page) {
                LightEvent_Wait(&done);
                mixer.publish(page,ok);
                page=nullptr;
            }
            LightEvent_Signal(&request);
            threadJoin(thread,U64_MAX);
            threadFree(thread);
        }
        if (file) fclose(file);
    }
};

void service(void*) {
    Reader reader;
    reader.start();
    unsigned next=0;
    while (true) {
        LightEvent_WaitTimeout(&ready,12000000);
        LightLock_Lock(&lock);
        bool exit=stopping;
        LightLock_Unlock(&lock);
        if (exit) break;
        reader.collect();
        unsigned available=0,upcoming=0;
        for (const auto& b:buffers) available+=writable(b);
        for (unsigned i=0;i<available;++i) {
            auto& b=buffers[next];
            if (!writable(b)) break;
            LightLock_Lock(&lock);
            Mix msg=pending;
            upcoming=destination;
            pending.count=0;
            pending.quietVoice=false;
            LightLock_Unlock(&lock);
            unsigned before=mixer.pageReads,errors=mixer.errors;
            u64 started=svcGetSystemTick();
            mixer.render(msg,b.data_pcm16,Frames);
            DSP_FlushDataCache(b.data_pcm16,StereoBytes);
            b.nsamples=Frames;
            // The last queued buffer can finish *during* a slow read.
            // Check it here, before submitting the replacement.
            bool empty=rendered && buffers[(next+NumBuffers-1)%NumBuffers].status==NDSP_WBUF_DONE;
            if (empty) ++underruns;
            ndspChnWaveBufAdd(0,&b);
            unsigned ticks=unsigned(svcGetSystemTick()-started);
            LightLock_Lock(&lock);
            playingPlan=mixer.currentPlan;
            // Publish the beginning of the currently audible buffer.
            unsigned queued=(NumBuffers-available+i+1)*Frames;
            playingMs=mixer.scoreTime>queued ? unsigned((mixer.scoreTime-queued)*1000/Rate) : 0;
            if (playingPlan && playingPlan<=RoomPlans) {
                auto& row=deliveries[(playingPlan-1)/2];
                ++row.buffers;
                row.underruns+=empty;
                row.reads+=mixer.pageReads-before;
                row.errors+=mixer.errors-errors;
                if (row.worstTicks<ticks) row.worstTicks=ticks;
            }
            LightLock_Unlock(&lock);
            ++rendered;
            next=(next+1)%NumBuffers;
        }
        if (available && !writable(buffers[next])) reader.submit(upcoming);
    }
    reader.stop();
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

void update(const Game& g,float inspect,float dt,bool intermediate) {
    if (!worker) return;
    // Only the game thread touches staged. Publish one packet per display
    // frame, keeping short cues even if the pose already changed again.
    static Mix staged;
    Mix msg{};
    listener.update(msg,g,mixer,inspect,dt,intermediate);
    if (intermediate || staged.count || staged.quietVoice) {
        discarded+=staged.enqueue(msg);
        if (intermediate) return;
        msg=staged;
        staged.count=0;
        staged.quietVoice=false;
    }
    msg.volumes(g.flow.store.sound*.1f,g.flow.store.music*.1f);
    probe::trackSound(msg);
    unsigned upcoming=transitionPlan(g);
    LightLock_Lock(&lock);
    destination=upcoming;
    discarded+=pending.enqueue(msg);
    LightLock_Unlock(&lock);
}

void report(FILE* out) {
    if (!worker) return;
    // The game thread writes its own snapshot at pause. Never hold the
    // sound lock during file I/O or access the live cache from this thread.
    Delivery snapshot[LocationCount];
    LightLock_Lock(&lock);
    memcpy(snapshot,deliveries,sizeof snapshot);
    LightLock_Unlock(&lock);
    for (unsigned i=0;i<LocationCount;++i) {
        const auto& row=snapshot[i];
        if (row.buffers)
            fprintf(out,"audio=%s buffers=%u underruns=%u demandReads=%u readErrors=%u worstFillUs=%u"
                        " backgroundReads=%u backgroundErrors=%u worstReadUs=%u\n",
                    sceneFiles[i],row.buffers,row.underruns,row.reads,row.errors,
                    unsigned(u64(row.worstTicks)*1000000/SYSCLOCK_ARM11),
                    row.background,row.failed,unsigned(u64(row.worstRead)*1000000/SYSCLOCK_ARM11));
    }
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
