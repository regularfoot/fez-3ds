#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace fez::probe {
// Compact captures for the lab. Read every top LCD pixel after transfer,
// retain the mean colour of each 10x10 tile and (only for the light test)
// the full 400x240 coverage bitmap. No render work on normal game builds.
struct LcdSample {
    static constexpr unsigned Width=400,Height=240,Tile=10;
    static constexpr unsigned Bytes=3*(Width/Tile)*(Height/Tile);
    static constexpr unsigned Mask=Width*Height/8;
    char magic[4];
    uint16_t level,value,frame;
    uint8_t eye,flags;
    uint32_t length;
    uint8_t rgb[Bytes],light[Mask];

    size_t measure(const volatile uint8_t* src,unsigned scene,unsigned param,unsigned tick,
                   unsigned which,bool masked,bool cyan) {
        memcpy(magic,"F3L1",4);
        level=scene; value=param; frame=tick; eye=which;
        flags=masked ? 1 : 0;
        length=Bytes+(masked ? Mask : 0);
        if (masked) memset(light,0,Mask);
        const int rb=cyan ? 240 : 64,rg=cyan ? 174 : 196,rr=cyan ? 0 : 174;
        // The LCD is BGR, bottom to top within each column. Traverse
        // linear memory once. Reverse the tile rows only when storing.
        for (unsigned tx=0;tx<Width/Tile;++tx) {
            uint16_t sums[Height/Tile][3]={};
            for (unsigned x=tx*Tile;x<(tx+1)*Tile;++x) {
                for (unsigned y=0;y<Height;++y) {
                    unsigned pos=x*Height+y;
                    int b=src[3*pos],g=src[3*pos+1],r=src[3*pos+2];
                    auto& s=sums[y/Tile];
                    s[0]+=r; s[1]+=g; s[2]+=b;
                    // One or two codes can differ between PICA and Azahar.
                    if (masked && unsigned(b-rb+2)<=4 && unsigned(g-rg+2)<=4 && unsigned(r-rr+2)<=4)
                        light[pos/8]|=uint8_t(1u<<(pos%8));
                }
            }
            for (unsigned ty=0;ty<Height/Tile;++ty) {
                unsigned i=((Height/Tile-ty-1)*(Width/Tile)+tx)*3;
                for (unsigned c=0;c<3;++c) rgb[i+c]=uint8_t((sums[ty][c]+50)/100);
            }
        }
        return offsetof(LcdSample,rgb)+length;
    }
};
static_assert(offsetof(LcdSample,rgb)==16 && sizeof(LcdSample)==16+2880+12000,"F3L1 layout");
}

