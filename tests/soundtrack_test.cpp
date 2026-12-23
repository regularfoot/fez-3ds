// Replay the uncompressed game clock entirely on the host. A compressed
// video probe cannot measure simultaneous sound levels between its stops.
#include "world_fixture.hpp"
#include "audio.hpp"
#include "input_tape.hpp"
#include "pad.hpp"

namespace {
using namespace fez;
using namespace fez::audio;
Mixer mixer;
Listener listener;
probe::InputTape tape;
int16_t samples[2*BufferFrames];
}

int main(int argc,char** argv) {
    assert(argc==3);
    std::setbuf(stdout,nullptr);
    load(argv[1]);
    assert(tape.open(argv[2]));
    assert(mixer.open((std::string(argv[1])+"/audio.bin").c_str()));
    g.replayEpoch=604800;
    g.reset();
    g.flow.boot(nullptr);
    Mix pending{};
    unsigned previous=0,clock=0,dropped=0,blocks=0,voices=0,limits=0;
    static_assert(Rate%60==0);
    for (unsigned frame=0;frame<tape.total;++frame) {
        auto step=tape[frame];
        assert(!tape.failed);
        g.replayEpoch+=step.slept();
        unsigned held=step.buttons();
        g.tick(testpad::decode(held,previous));
        previous=held;
        Mix msg{};
        listener.update(msg,g,mixer,0,Tick);
        msg.volumes(g.flow.store.sound*.1f,g.flow.store.music*.1f);
        dropped+=pending.enqueue(msg);
        voices+=msg.count;
        clock+=Rate/60;
        unsigned earlier=mixer.clipped,peak=mixer.peak;
        while (clock>=BufferFrames) {
            mixer.render(pending,samples,BufferFrames);
            clock-=BufferFrames;
            pending.count=0;
            pending.quietVoice=false;
            ++blocks;
        }
        if (mixer.clipped!=earlier) {
            ++limits;
            if (peak!=mixer.peak || limits<=10)
                std::printf("limiter: tick %u in %s, peak %u, %u samples\n",frame,
                            sceneFiles[g.location],mixer.peak,mixer.clipped-earlier);
        }
    }
    if (clock) mixer.render(pending,samples,clock);
    std::printf("%u ticks, %u buffers, %u cues, %u dropped, %u read errors, peak %u, "
                "%u samples above full scale in %u ticks, %u cubes, %u gold\n",
                tape.total,blocks,voices,dropped,mixer.errors,mixer.peak,mixer.clipped,limits,
                g.inventory.cubes(),g.completedNodes());
    assert(tape.total>600000 && g.location==AreaTempleOfLove && g.inventory.cubes()==64);
    assert(g.completedNodes()==138 && !g.falls);
    assert(!dropped && !mixer.errors && !mixer.clipped && mixer.peak>16000);
    tape.close();
    mixer.close();
    std::puts("OK: full campaign audio mixed at 24 kHz with the 3DS buffer size");
}
