#include "input_tape.hpp"
#include <cassert>
#include <initializer_list>
#include <cstdio>

using fez::probe::InputTape;

namespace {
void make(const char* name,unsigned count, int adjust=0, char version='3') {
    auto f=std::fopen(name,"wb");
    assert(f);
    std::fprintf(f,"FZK%c",version);
    assert(std::fwrite(&count,4,1,f)==1);
    for (int i=0;i<int(count)+adjust;++i) {
        InputTape::Step step{uint16_t(i&4095),uint16_t((i*33)&65535)};
        assert(std::fwrite(&step,4,1,f)==1);
    }
    assert(!std::fclose(f));
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    auto name=argv[1];
    InputTape tape;
    for (unsigned h=0;h<=65535;++h) {
        InputTape::Step step{uint16_t(h),0};
        unsigned minutes=h&0x7fff;
        if (h&InputTape::Suspend) {
            assert(!step.buttons());
            assert(step.slept()==(minutes>10080 ? 0 : minutes*60));
        } else {
            assert(step.buttons()==(h&0x4fff) && !step.slept());
        }
    }
    static_assert(sizeof(tape)<9*1024);
    for (unsigned count:{1u,2048u,2049u,110910u,InputTape::Limit}) {
        make(name,count);
        assert(tape.open(name) && tape.total==count && tape.version==3);
        for (unsigned f=0;f<=count;++f) {
            if (f<count) assert(tape[f].held==(f&4095));
            if (f) assert(tape[f-1].held==((f-1)&4095));
            if (f<count) assert(tape[f].capture==((f*33)&65535));
            if (f) assert(tape[f-1].capture==(((f-1)*33)&65535));
        }
        assert(!tape.failed);
        tape.close();
    }
    // Two markers straddle a page boundary. Neither eye may lose the
    // first sample even when all other draws are skipped.
    {
        const unsigned n=InputTape::Capacity*3;
        auto f=std::fopen(name,"wb");
        assert(f && std::fwrite("FZK3",4,1,f)==1 && std::fwrite(&n,4,1,f)==1);
        for (unsigned i=0;i<n;++i) {
            InputTape::Step step{uint16_t(i),uint16_t(i==InputTape::Capacity-1 ||
                                                      i==InputTape::Capacity || i==3000)};
            assert(std::fwrite(&step,4,1,f)==1);
        }
        assert(!std::fclose(f) && tape.open(name));
        unsigned drawn=0,stops=0;
        for (unsigned i=0;i<n;++i) {
            assert(tape[i].held==i);
            if (!tape.drawWindow(i)) continue;
            ++drawn;
            if (i>=1 && tape[i-1].capture) ++stops;
        }
        assert(drawn<100 && stops==3 && !tape.failed);
        tape.close();
    }
    make(name,0);
    assert(!tape.open(name));
    make(name,4000,-1);
    assert(!tape.open(name));
    make(name,4096,1);
    assert(!tape.open(name));
    make(name,21,0,'4');
    assert(!tape.open(name));
    make(name,InputTape::Limit+1,-int(InputTape::Limit));
    assert(!tape.open(name));
    make(name,2,0,'1');
    assert(tape.open(name) && tape.version==1);
    tape.close();
    assert(!std::remove(name));
    std::puts("OK: 1800000 input ticks, LCD lag across page boundaries, malformed tapes rejected");
}
