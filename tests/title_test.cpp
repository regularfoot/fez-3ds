#include "title_mesh.hpp"
#include <cassert>
#include <initializer_list>
#include <cstdio>

int main() {
    using namespace fez;
    static Vertex vertices[StarField::MaxQuads*4];
    TitleMesh title{};
    TitleAnimation pulse{};
    pulse.start();
    assert(pulse.wait>=1.f/3 && pulse.wait<=1);
    unsigned events=0;
    for (unsigned i=0;i<600;++i) {
        float t=Tick*i;
        unsigned prev=pulse.frames;
        pulse.tick(Tick,t,true);
        title.prepare(vertices,t,&pulse);
        assert(title.count>title.wireEnd && title.wireEnd>=title.fill && title.fill==36);
        assert(!title.dropped);
        assert((title.layers==3)==(pulse.frames>0));
        if (pulse.sequence!=events) {
            assert(!prev && pulse.sequence==events+1 && pulse.frames && pulse.frames<=6);
            assert(pulse.wait>=1.f/3 && pulse.wait<=2 && TitleAnimation::zoom(t)<=.75f);
            assert((pulse.sounds&6)==2 || (pulse.sounds&6)==4);
            for (auto& p:pulse.layers) {
                assert(p.opacity>=.25f && p.opacity<=1 && p.tilt>=0 && p.tilt<=1);
                for (auto s:{p.x,p.y,p.z}) assert(s>=.75f && s<=1.5f);
            }
            events=pulse.sequence;
        } else if (prev) assert(pulse.frames+1==prev);
        if (t>5) assert(title.wireEnd==title.fill);
    }
    assert(events>0);
    pulse.start();
    for (unsigned i=0;i<600;++i) {
        pulse.tick(Tick,0,false);
        assert(!pulse.frames && pulse.sequence==events);
        float t=i*Tick/3;
        title.prepare(vertices,0,nullptr,t*t*t*t);
        assert(!title.dropped && !title.fill && title.flight);
    }
    puts("OK: logo projection, subpixel outline, RGB pulses, duration and star flight");
}
