#pragma once
#include <math.h>
#include <stdint.h>

namespace fez {
// A pulse survives the Start transition. Keep it on the simulation clock
// so both eyes, the wireframe and the sound driver see the same event.
struct TitleAnimation {
    struct Layer {
        float tilt=1,opacity=1,x=1,y=1,z=1;
    } layers[3]{};
    uint32_t seed=0x5ae3718b,sequence=0;
    float wait=0;
    unsigned frames=0,sounds=0;

    static float zoom(float seconds) {
        return fminf(.999f,1-cosf(fminf(1,seconds/5)*float(M_PI/2)));
    }
    float random() {
        seed^=seed<<13;
        seed^=seed>>17;
        seed^=seed<<5;
        return (seed>>8)*(1.f/16777216);
    }
    void start() {
        frames=sounds=0;
        wait=(1+2*random())/3;
    }
    void tick(float dt,float seconds,bool enabled) {
        if (frames) --frames;
        if (!enabled) { frames=0; return; }
        if (zoom(seconds)>.75f || (wait-=dt)>0) return;
        wait=(1+5*random())/3;
        for (auto& layer:layers) {
            layer.tilt=random();
            layer.opacity=.25f+.75f*random();
            layer.x=.75f+.75f*random();
            layer.y=.75f+.75f*random();
            layer.z=.75f+.75f*random();
        }
        frames=1+unsigned(6*random());
        sounds=(random()<1.f/3 ? 1u : 0u)|(random()<.5f ? 2u : 4u);
        ++sequence;
    }
};
}
