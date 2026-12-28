#pragma once
#include <math.h>

namespace fez {
// One rectangle per visible volume. Merge overlapping rectangles before
// the additive star pass so neither eye ever adds the same texel twice.
struct RiftBounds {
    struct Rect {
        float l,b,r,t;
        void include(Rect x) {
            if (x.l<l) l=x.l;
            if (x.b<b) b=x.b;
            if (x.r>r) r=x.r;
            if (x.t>t) t=x.t;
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
            if (a.l>a.r || a.b>a.t) continue;
            a={a.l-pad,a.b-pad,a.r+pad,a.t+pad};
            if (a.l < -w) a.l=-w;
            if (a.b < -h) a.b=-h;
            if (a.r>w) a.r=w;
            if (a.t>h) a.t=h;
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
