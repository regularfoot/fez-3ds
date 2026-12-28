#include "sky_crop.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace fez;

static void checkRows() {
    // Deliberately straddle tile boundaries. Encode the coordinates
    // independently of the helper used by the renderer.
    constexpr unsigned size=64;
    uint32_t pixels[size*size]{};
    auto index=[](unsigned x,unsigned y) {
        unsigned offset=((y/8)*(size/8)+x/8)*64;
        for (unsigned bit=0;bit<3;++bit)
            offset|=(((x>>bit)&1)+2*((y>>bit)&1))<<(2*bit);
        return offset;
    };
    for (unsigned shift=0;shift<8;++shift) {
        Frame f{uint16_t(9+shift),uint16_t(16-shift),23,32,0};
        assert(skyRows(pixels,size,f)==2);
        for (unsigned y=0;y<=f.h;++y) for (int x=-1;x<=f.w;++x) {
            auto& sample=pixels[index(f.x+x,f.y+y)];
            sample=0xabcdef00;
            assert(skyRows(pixels,size,f)==2);
            sample|=1;
            assert(skyRows(pixels,size,f)==(y+3<f.h ? y+3 : f.h));
            sample=0;
        }
    }
    Frame full{0,0,size,size,0};
    pixels[index(size-1,33)]=255;
    assert(skyRows(pixels,size,full)==36);
    assert(skyRows(nullptr,size,full)==size);
    full.x=1;
    assert(skyRows(pixels,size,full)==size);
}

static void checkProjection() {
    for (int width:{240,480}) for (int direction:{-1,1}) {
        for (int i=-1000;i<=1000;++i) {
            float base=23.75f,h=8.f;
            float scale=direction/h;
            float bias=-base*scale+.125f/120.f;
            float bottom=base+i/80.f;
            auto cut=SkyCrop::project(bottom,scale,bias,width);
            // Every covered sample down to the last row, including a
            // two-sample rounding allowance, must still be drawable.
            for (int x=0;x<width;++x) {
                float y=(((x+.5f+direction*2)*2.f/width-1)-bias)/scale;
                if (y>=bottom) assert(x>=cut.left && x<cut.right);
            }
            if (!i) assert(cut.right-cut.left<width*3/4);
        }
    }
    auto full=SkyCrop::project(10,0,1,240);
    assert(full.left==0 && full.right==240);
}

int main() {
    checkRows();
    checkProjection();
    std::puts("OK: sky alpha, tile seams, clamped edges and tilted scissor bounds");
}
