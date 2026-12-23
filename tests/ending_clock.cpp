#include "world_fixture.hpp"

// Each frame reported by the 3DS probe has 25 ticks of game time.
// Capture the actual elapsed time within each shot on the host. A phase
// can change inside a batch, and some clocks do not start at zero.
namespace {
#include "ending_probe.inc"
}

int main(int argc,char** argv) {
    assert(argc==3);
    load(argv[1]);
    g.replayEpoch=604800;
    auto* out=std::fopen(argv[2],"w");
    assert(out);
    std::fprintf(out,"frame,branch,level,stage,film,screen,seconds\n");
    unsigned frame=0;
    unsigned captures[2]{};
    for (;frame<2100 && !endDone;++frame) {
        endingFixture(g,frame);
        g.tick({});
        const auto& e=g.ending;
        assert(std::isfinite(e.time));
        if (e.stage==Finale::Capture) {
            assert(g.act==Act::DotSpiral && g.camera.y>171 && g.camera.y<181);
            assert(g.angle()==g.drawAngle());
            if (fabsf(e.time-1.683f)<.001f) {
                assert(fabsf(g.camera.y-180.074f)<.02f);
                assert(fabsf(sinf(float(M_PI/2)*g.drawAngle())-.98473f)<.002f);
                assert(fabsf(cosf(float(M_PI/2)*g.drawAngle())-.1741f)<.003f);
                ++captures[endBranch];
            }
        }
        std::fprintf(out,"%u,%u,%u,%u,%u,%u,%.6f\n",frame,32u<<endBranch,
                     unsigned(g.location),unsigned(e.stage),unsigned(e.film),
                     unsigned(g.flow.screen),e.time);
    }
    assert(std::fclose(out)==0);
    assert(endDone && frame && g.flow.screen==Screen::Credits);
    assert(captures[0]==1 && captures[1]==1);
    std::printf("OK: %u frames of ending timing, both branches reached credits\n",frame);
}
