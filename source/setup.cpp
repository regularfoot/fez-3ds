#include <3ds.h>
#include <string.h>
#include "branding.hpp"
#include "storage.hpp"

namespace fez::storage {
namespace {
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
    {0,0,0,31,0,0,0},{0,0,0,0,0,0,31},{0,6,6,0,6,6,0}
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
        const char* keys="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789./-_:";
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
} // namespace

void instructions(const Result& result) {
    using namespace brand;
    Display top{gfxGetFramebuffer(GFX_TOP,GFX_LEFT,nullptr,nullptr),400};
    Display pad{gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,nullptr,nullptr),320};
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
    const char* heading=result.status==Status::Missing ? "GAME DATA REQUIRED" :
                        result.status==Status::Incompatible ? "DATA VERSION MISMATCH" :
                        result.status==Status::Incomplete ? "INCOMPLETE GAME DATA" : "COULD NOT LOAD";
    top.text(200,165,heading,gold);
    top.text(200,190,*result.name ? result.name : "FEZ 1.12 / PC",lavender,
             strlen(result.name)>26 ? 1 : 2);
    pad.box(0,0,320,240,night);
    pad.text(160,20,"ON YOUR COMPUTER",mint);
    pad.text(160,54,"RUN IMPORT.PYZ",ivory);
    pad.text(160,79,"CHOOSE YOUR FEZ FOLDER",ivory);
    pad.text(160,104,"THEN THE SD CARD ROOT",ivory);
    pad.box(20,136,280,37,violet);
    pad.text(160,147,"/3DS/FEZ/DATA",mint);
    if (result.status!=Status::LoadError)
        pad.text(82,202,"A  RECHECK",gold);
    pad.text(result.status==Status::LoadError ? 160 : 233,202,"START  EXIT",ivory);
    gfxFlushBuffers();
    gfxSwapBuffers();
    gspWaitForVBlank();
}
} // namespace fez::storage
