#pragma once
#include <stdint.h>

namespace fez::brand {
// The same six hand-drawn glyphs drive the launcher icon, README and setup view.
// First three use a seven-column grid. Each cube face uses a five-column grid.
inline constexpr uint8_t marks[][9]={
    {127,127,96,96,126,126,96,96,96},    // F
    {127,127,96,96,126,96,96,127,127},   // E
    {127,127,7,14,28,56,112,127,127},    // Z
    {30,31,3,14,3,31,30},                // 3
    {28,30,27,27,27,30,28},              // D
    {15,31,24,14,3,31,30},               // S
};
inline constexpr unsigned gold=0xffce45, mint=0x44e5d0, ivory=0xf5f2ff;

template<class Fill>
inline void glyph(Fill fill,unsigned id,int x,int y,int scale,unsigned ink) {
    int w=id<3 ? 7 : 5, h=id<3 ? 9 : 7;
    for (int j=0;j<h;++j)
        for (int i=0;i<w;++i)
            if (marks[id][j] & (1<<(w-i-1))) fill(x+i*scale,y+j*scale,scale,scale,ink);
}

template<class Fill>
inline void cube(Fill fill,int cx,int cy,int radius) {
    // Black faces with white outlines on the setup screen.
    const int height=(radius*15+6)/13;
    for (int j=-height;j<height;++j) {
        for (int i=-radius;i<radius;++i) {
            unsigned samples=0,lines=0;
            for (int sy=0;sy<4;++sy) for (int sx=0;sx<4;++sx) {
                float x=(i+(sx+.5f)*.25f)/radius,y=(j+(sy+.5f)*.25f)/height;
                float edge=(x<0 ? -x : x)*.5f;
                if (y<-1+edge || y>=1-edge) continue;
                ++samples;
                int face=y<-edge ? 0 : (x<0 ? 1 : 2);
                float u=face ? (x<0 ? x+1 : x) : y+1+x*.5f;
                float v=face ? y+edge : y+1-x*.5f;
                auto mark=[&](float a,float b) {
                    if (a<0 || b<0 || a>=1 || b>=1) return false;
                    return (marks[3+face][int(b*7)] & (16>>int(a*5)))!=0;
                };
                float w=1.f/(6*radius);
                if (u<w || v<w || u>1-w || v>1-w ||
                    mark(u-w,v)!=mark(u+w,v) || mark(u,v-w)!=mark(u,v+w)) ++lines;
            }
            if (samples) fill(cx+i,cy+j,1,1,((255*lines+8)/16)*0x010101);
        }
    }
}
} // namespace fez::brand
