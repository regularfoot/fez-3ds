#pragma once
#include "branding.hpp"
#include <stdio.h>
#include <string.h>

namespace fez::boot {
// Setup has to work with a completely empty SD card, including no game fonts.
constexpr uint8_t alphabet[][7]={
    {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{15,16,16,16,16,16,15},
    {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
    {15,16,16,23,17,17,15},{17,17,17,31,17,17,17},{31,4,4,4,4,4,31},
    {7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17},{17,25,25,21,19,19,17},{14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
    {17,17,17,17,10,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
    {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14},{31,1,2,4,4,4,4},{14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14},{0,0,0,0,0,6,6},{1,1,2,4,8,16,16},
    {0,0,0,31,0,0,0},{0,0,0,0,0,0,31},{0,6,6,0,6,6,0},{25,26,2,4,8,11,19}
};
constexpr unsigned night=0x14132b, violet=0x241e44, lavender=0xbeb9eb;
struct Display {
    uint8_t* pixels;
    int width;
    void box(int x,int y,int w,int h,unsigned rgb) const {
        for (int i=x;i<x+w;++i) for (int j=y;j<y+h;++j) {
            if (unsigned(i)>=unsigned(width) || unsigned(j)>=240) continue;
            uint8_t* p=pixels+3*(240*i+239-j);
            p[0]=rgb;
            p[1]=rgb>>8;
            p[2]=rgb>>16;
        }
    }
    void text(int center,int y,const char* s,unsigned ink,int scale=2) const {
        const char* keys="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789./-_:%";
        int x=center-(int(strlen(s))*6-1)*scale/2;
        for (;*s;++s,x+=6*scale) {
            char ch=(*s>='a' && *s<='z') ? *s-32 : *s;
            if (auto key=strchr(keys,ch)) {
                const auto& glyph=alphabet[key-keys];
                for (int j=0;j<7;++j) for (int i=0;i<5;++i)
                    if (glyph[j] & (16>>i)) box(x+i*scale,y+j*scale,scale,scale,ink);
            }
        }
    }
};

inline void backdrop(Display top) {
    using namespace brand;
    top.box(0,0,400,240,night);
    unsigned seed=3345;
    for (int i=0;i<82;++i) {
        seed=1664525*seed+1013904223;
        int x=(seed>>16)%400,y=seed%240;
        if (x>49 && x<351 && y>30 && y<212) continue;
        int s=1+(i%7==0);
        top.box(x,y,s,s,i%5 ? 0x554b89 : lavender);
    }
    auto fill=[&](int x,int y,int w,int h,unsigned color){ top.box(x,y,w,h,color); };
    for (int i=0;i<3;++i) {
        for (int d=7;d>0;--d) glyph(fill,i,77+64*i-d,64+d,8,0x6459aa);
        glyph(fill,i,77+64*i,64,8,ivory);
    }
    cube(fill,291,80,27);
}

// Native BGR8, column-major, bottom row first. No SD reads or decoder.
inline void illustration(Display top,const uint8_t* bgr) {
    memcpy(top.pixels,bgr,400*240*3);
}

// The illustrated cover has a strip of sky between the logo and the roof.
#ifdef FEZ_PRIVATE_COVER
constexpr int meterCenter=240;
#else
constexpr int meterCenter=200;
#endif
inline void meter(Display top,unsigned percent,const uint8_t* bgr) {
    if (percent>100) percent=100;
    // Keep the entire cover visible, including the bottom tip of the F.
    for (int x=meterCenter-26;x<meterCenter+26;++x) {
        const int offset=3*(240*x+239-229);
        memcpy(top.pixels+offset,bgr+offset,3*20);
    }
    top.box(0,235,400,5,0x189fc8);
    top.box(0,235,400,1,0x9aeaf9);
    int end=4*int(percent);
    top.box(0,235,end,5,0xfffdf1);
    if (percent) top.box(end-2,235,2,5,0xffbb39);
    char text[8];
    snprintf(text,sizeof(text),"%u%%",percent);
    top.text(meterCenter,214,text,0x14769f);
    top.text(meterCenter,212,text,0xfffdf1);
}
} // namespace fez::boot
