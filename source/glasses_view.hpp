#pragma once
#include <math.h>

namespace fez::glasses_view {
// Per-eye disparity in LCD pixels. The projection interpolates the two
// endpoints in reciprocal depth. Give the near slider extra range since
// its contribution falls off as near / distance.
struct Disparity {
    float farPixels,nearPixels;
    static Disparity make(float signedSlider,float blend,float front,float back) {
        float gain=signedSlider*blend;
        return {6.f*back*gain,8.f*front*gain};
    }
};

struct Sky {
    float yaw,sp,cp,blend;
    Sky(float heading,float pitch,float weight)
        : yaw(heading),sp(sinf(pitch)),cp(cosf(pitch)),blend(weight) {}
    struct Sample { float u,v; };
    static constexpr float scale=512.f/float(M_PI);
    static float shift(float yaw,float blend) { return -scale*yaw*blend; }
    Sample sample(float x,float y) const {
        // Unproject the LCD ray. Positive screen Y points down. Two
        // repeats per turn keep the 512-wide star map continuous at +/-pi.
        constexpr float focal=120.f/0.767326988f; // tan(75 degrees / 2)
        float forward=focal*cp-y*sp;
        float down=y*cp+focal*sp;
        float u=scale*atan2f(x,forward);
        float v=scale*atan2f(down,sqrtf(x*x+forward*forward));
        return {x+blend*(u-x)+shift(yaw,blend),y+blend*(v-y)};
    }
};
}
