#pragma once
#include <math.h>

namespace fez::glasses_view {
// Narrow the lens without moving the player, eye point or near plane
// in the settled view. Use the same lens for the sky and projected light.
constexpr float VerticalFov=float(72*M_PI/180);
inline float focalPixels() { return 120.f/tanf(VerticalFov*.5f); }

// Per-eye disparity in LCD pixels. The projection interpolates the two
// endpoints in reciprocal depth. Give the near slider extra range since
// its contribution falls off as near / distance.
struct Disparity {
    float farPixels,nearPixels;
    static Disparity make(float signedSlider,float blend,float front,float back) {
        float gain=signedSlider*blend;
        return {6.f*back*gain,8.f*front*gain};
    }
    // Both eyes reuse the first eye's selection. Inside the depth range
    // the matrix shift is bounded by the larger endpoint, with opposite
    // signs in the two eyes. The dolly shader adds one more clamped shift.
    float sharedWidth(float clipPerPixel,float dollyLimit) const {
        float delta=2.f*fmaxf(fabsf(farPixels),fabsf(nearPixels))+fabsf(dollyLimit);
        return 1.f+(delta+1.f)*fabsf(clipPerPixel);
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
        const float focal=focalPixels();
        float forward=focal*cp-y*sp;
        float down=y*cp+focal*sp;
        float u=scale*atan2f(x,forward);
        float v=scale*atan2f(down,sqrtf(x*x+forward*forward));
        return {x+blend*(u-x)+shift(yaw,blend),y+blend*(v-y)};
    }
};
}
