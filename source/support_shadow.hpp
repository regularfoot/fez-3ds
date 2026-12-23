#pragma once
#include "room.hpp"

namespace fez::shadow {
// Resolve the contact shadow once at the player's actual depth. The last
// step of the old scan was the highest exposed top within four units.
// Check the highest candidates first. A hidden tile must not mask a lower
// landing and a rear player can stand on a physically adjacent tile.
inline float floor(const Supports& plane,float x,float feet,float depth) {
    constexpr float margin=.06f;
    const auto columns=plane.contacts(x-margin,x+margin);
    const float minimum=feet-4;
    float ceiling=feet+.01f;
    auto candidate=[&](const Platform& p) {
        return p.solid() && x>=p.lo-margin && x<=p.hi+margin;
    };
    float best=minimum;
    for (const auto& p:columns)
        if (p.y>best && p.y<=ceiling && candidate(p)) best=p.y;
    while (best>minimum) {
        // Several blocks at the same height and screen position share
        // a single exposure ray, irrespective of how deep the row is.
        float next=minimum,last=0;
        bool have=false;
        const Platform* front=nullptr;
        for (const auto& p:columns) {
            if (p.y>best || p.y<=next || !candidate(p)) continue;
            if (p.y<best) { next=p.y; continue; }
            if (plane.rear && fabsf(p.depth-depth)<=p.halfDepth()) return best;
            const float u=fminf(p.hi-.001f,fmaxf(p.lo+.001f,x));
            if (!have || u!=last) {
                last=u; have=true;
                front=plane.nearest(u,best-.001f);
            }
            if (front && front->solid() && fabsf(front->y-best)<.0001f &&
                front->motion==p.motion) return best;
        }
        best=next;
    }
    return minimum;
}

#if defined(FEZ_DIAGNOSTICS) || !defined(__3DS__)
inline float brute(const Supports& plane,float x,float feet,float depth) {
    float y=feet-4;
    for (const auto& p:plane.contacts(x-.06f,x+.06f)) {
        if (!p.solid() || p.y>feet+.01f || p.y<y || x<p.lo-.06f || x>p.hi+.06f) continue;
        if (plane.supportsFeet(p,x,depth)) y=p.y;
    }
    return y;
}
#endif
} // namespace fez::shadow
