#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

namespace fez {
// Same order as tools/portals.py. An entire cloud texture may use only
// seven different tiles, despite covering hundreds of thousands of texels.
enum GateImage : unsigned {
    NatureSky, WaterfrontC, WaterfrontB, WaterfrontA,
    GraveSky, GraveC, GraveB, GraveA, GraveRain,
    IndustrySky, IndustryB, IndustryF,
    SewerBricks, Sewage,
    ZuSky, AboveC, AboveB, AboveA, GateImageCount
};
struct GateAtlas {
    struct Layer {
        uint16_t w,h;
        uint32_t first,checksum;
        unsigned columns() const { return (w+15)/16; }
    };
    static_assert(sizeof(Layer)==12);
    static constexpr unsigned Limit=12288;
    Layer layers[GateImageCount]{};
    uint16_t tiles[Limit]{};
    unsigned total=0,unique=0;
    bool read(FILE* file,void* pixels) {
        char magic[4];
        uint32_t count=0;
        if (!file || !pixels || fread(magic,4,1,file)!=1 || memcmp(magic,"FGT1",4) ||
            fread(&count,4,1,file)!=1 || count!=GateImageCount ||
            fread(&unique,4,1,file)!=1 || unique>1024 || !unique ||
            fread(&total,4,1,file)!=1 || total>Limit || !total ||
            fread(layers,sizeof(Layer),count,file)!=count) return false;
        unsigned first=0;
        for (auto& image:layers) {
            if (image.first!=first || !image.w || image.w>512 || !image.h || image.h>512 ||
                (image.w!=4 && image.w%16) || image.h%16) return false;
            first+=image.columns()*(image.h/16);
        }
        if (first!=total || fread(tiles,sizeof(uint16_t),total,file)!=total) return false;
        for (unsigned j=0;j<total;++j) if (tiles[j]>=unique) return false;
        return fread(pixels,512*512*4,1,file)==1 && fgetc(file)==EOF;
    }
    unsigned lookup(const Layer& image,unsigned x,unsigned y) const {
        return tiles[image.first+(y>>4)*image.columns()+(x>>4)];
    }

    // Clip a window in source texels against tile edges. Fractional
    // positions are retained throughout camera turns and cloud motion.
    template<class Draw> void draw(unsigned image,float x0,float y0,float x1,float y1,
                                    bool wrap,Draw emit) const {
        const auto& layer=layers[image];
        if (!wrap) {
            x0=fmaxf(0,x0); y0=fmaxf(0,y0);
            x1=fminf(layer.w,x1); y1=fminf(layer.h,y1);
        }
        for (float y=y0;y<y1;) {
            int v=int(floorf(y));
            int iy=(v%layer.h+layer.h)%layer.h;
            float top=iy%16+(y-v);
            float nextY=fminf(y1,float(v+16-iy%16));
            for (float x=x0;x<x1;) {
                int u=int(floorf(x));
                int ix=(u%layer.w+layer.w)%layer.w;
                float left=ix%16+(x-u);
                float nextX=fminf(x1,float(u+(layer.w<16 ? layer.w : 16)-ix%16));
                unsigned tile=lookup(layer,ix,iy);
                emit(x,y,nextX,nextY,16*(tile%32)+left,16*(tile/32)+top);
                x=nextX;
            }
            y=nextY;
        }
    }
};
}
