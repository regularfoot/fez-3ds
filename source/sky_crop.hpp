#pragma once
#include "panel.hpp"

namespace fez {
// Nearest sampling, clamp-to-edge RGBA8. Keep the final two empty rows
// and inspect one extra texel on all three edges for atlas seam samples.
inline unsigned skyRows(const uint32_t* tex,unsigned size,const Frame& f) {
    if (!tex || !f.w || f.h<4 || f.x+f.w>size || f.y+f.h>size) return f.h;
    unsigned right=f.x+f.w<size ? f.x+f.w : size-1;
    unsigned left=f.x ? f.x-1 : 0;
    for (unsigned j=f.h;;--j) {
        unsigned y=f.y+j<size ? f.y+j : size-1;
        const auto* row=tex+(y/8)*size*8+Canvas::offset(0,y&7);
        // Scan one 8-pixel tile row at a time in the swizzled atlas.
        for (unsigned x=left;x<=right;) {
            const auto* tile=row+(x/8)*64;
            unsigned stop=(x|7u)<right ? (x|7u) : right;
            for (;x<=stop;++x) {
                if (tile[Canvas::offset(x&7,0)]&255) return j+3<f.h ? j+3 : f.h;
            }
        }
        if (!j) return 2;
    }
}

// Stereo shifts only the other framebuffer axis. Keep the same vertex
// positions, UVs and stencil writes on both eyes, with three extra samples
// for raster rounding, pixel snapping and the half-texel seam.
struct SkyCrop {
    int left,right;
    static SkyCrop project(float bottom,float scale,float bias,int width) {
        if (scale==0) return {0,width};
        float edge=(1.f+scale*bottom+bias)*(.5f*width);
        if (scale>0) {
            int x=int(floorf(edge))-3;
            return {x>0 ? x : 0,width};
        }
        int x=int(ceilf(edge))+3;
        return {0,x<width ? x : width};
    }
};
}
