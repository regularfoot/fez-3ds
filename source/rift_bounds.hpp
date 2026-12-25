#pragma once
#include <math.h>

namespace fez {
// One rectangle per visible volume. Merge overlapping rectangles before
// the additive star pass so neither eye ever adds the same texel twice.
struct RiftBounds {
    struct Rect {
        float l,b,r,t;
        void include(Rect x) {
            l=fminf(l,x.l); b=fminf(b,x.b);
            r=fmaxf(r,x.r); t=fmaxf(t,x.t);
        }
    };
    Rect box[16]{};
    unsigned count=0;
    void reset() {
        count=0;
        for (auto& a:box) a={1e6f,1e6f,-1e6f,-1e6f};
    }
    void pack(float w,float h,float pad) {
        for (auto a:box) {
            a={fmaxf(-w,a.l-pad),fmaxf(-h,a.b-pad),fminf(w,a.r+pad),fminf(h,a.t+pad)};
            if (a.l>=a.r || a.b>=a.t) continue;
            for (unsigned i=0;i<count;) {
                auto p=box[i];
                if (a.l>p.r || p.l>a.r || a.b>p.t || p.b>a.t) { ++i; continue; }
                a.include(p);
                box[i]=box[--count];
                i=0;
            }
            box[count++]=a;
        }
    }
};
}
