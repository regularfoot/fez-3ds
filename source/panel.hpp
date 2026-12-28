#pragma once
#include "room.hpp"
#include "interface.hpp"

namespace fez {
struct Panel;
struct Bubble {
    int w,h;
    // Width and height are final LCD pixels in both modes.
    bool large=false;
    int assistWidth=150;
};
struct LowerScreen {
    enum Page { Blank, Counters, Region, Legend, Paper } page=Blank;
    unsigned parts=0,cubes=0,keys=0,anti=0,focus=0,revision=0;
    // Both physical pages are updated only via complete BGR transfers.
    bool update(const Game& game);
    void draw(uint8_t* pixels,const Panel& font,const Game& game,const uint16_t* atlas) const;
};
struct Glyph {
    uint16_t code;
    int8_t left, top;
    uint8_t width, height, advance, reserved;
    uint32_t rows[18];
};
static_assert(sizeof(Glyph)==80,"panel.bin glyph");

struct Picture {
    uint16_t w=0,h=0;
    Table<uint8_t,512*256*4> pixels;
    unsigned color(unsigned x,unsigned y) const {
        auto* p=pixels.data+(y*w+x)*4;
        return (uint32_t(p[0])<<24)|(p[1]<<16)|(p[2]<<8)|p[3];
    }
};

struct Panel {
    struct Credit { uint32_t heading; char16_t line[80]; };
    Table<Credit,256> credits;
    unsigned creditCount=0;
    unsigned count=0;
    Glyph glyphs[1024];
    // Compact CJK glyphs are allocated only if one of those fonts is selected.
    Table<Glyph,1024> smallGlyphs;
    unsigned smallCount=0, language=LanguageCount;
    char16_t settings[unsigned(Setting::Count)][48]{};
    uint16_t eventIds[384]{};
    bool changeLanguage(Game& game,const char* path);
    const Glyph* compactGlyph(char16_t ch) const;
    const char16_t* setting(Setting key) const;
    unsigned zuCount=0;
    Glyph zuGlyphs[128];
    char16_t strings[unsigned(Label::None)][160];
    Picture pictures[unsigned(Art::Count)];
    // The lower screen uses the same star field on every nonblank page.
    // Keep its visible crop in the LCD's native column order.
    alignas(4) uint8_t lowerStars[320*240*3];

    bool read(FILE* file);
    Bubble bubble(uint32_t* tiled,const Page& page,unsigned characters=159,bool large=false) const;
    Bubble scroll(uint32_t* tiled,Label id,bool large=false) const;
    void menu(uint32_t* tiled,const Game& g,MenuBox* selector=nullptr) const;
    void splash(uint32_t* tiled,const Flow& flow) const;
    void emblem(uint32_t* tiled,const Flow& flow) const;
    void inventory(uint32_t* tiled,const Game& g) const;
    const Glyph* find(char32_t ch,bool zu=false) const;
    const char16_t* text(Label id) const { return id==Label::None ? u"" : strings[unsigned(id)]; }
    const Picture& picture(Art id) const { return pictures[unsigned(id)]; }
};

// The top overlay is a tiled texture shared by both eyes. Draw bottom
// pages directly into the inactive LCD buffer, with the same clipping
// and alpha test as the overlay.
struct Canvas {
    const Panel& font;
    uint32_t* tile;
    bool zu=false;
    uint8_t* lcd=nullptr;
    static Canvas lower(const Panel& font,uint8_t* pixels) { return {font,nullptr,false,pixels}; }
    void clear(int height=240);
    static unsigned offset(unsigned x,unsigned y) {
        auto morton=[](unsigned a){ return (a&1) | ((a&2)<<1) | ((a&4)<<2); };
        return (y/8*64+x/8)*64 + morton(x) + 2*morton(y);
    }
    void put(int x,int y,unsigned rgba) {
        if (lcd) {
            if (unsigned(x)>=320 || unsigned(y)>=240) return;
            auto* p=lcd+3*(x*240+239-y);
            p[0]=uint8_t(rgba>>8);
            p[1]=uint8_t(rgba>>16);
            p[2]=uint8_t(rgba>>24);
        } else if (unsigned(x)<512 && unsigned(y)<256) tile[offset(x,y)]=rgba;
    }
    void pixel(int x,int y,unsigned rgb) {
        put(x,y,(rgb<<8)|255);
    }
    void rect(int x,int y,int w,int h,unsigned rgb);
    void image(Art art,int x,int y,int w=0,int h=0,bool flip=false);
    int width(const char16_t* text) const;
    void label(int x,int y,const char16_t* text,unsigned rgb,int scale=1);
    void smallLabel(int x,int y,const char16_t* text,unsigned rgb);
    void centered(int x,int y,const char16_t* text,unsigned rgb=0xffffff,int scale=1,int step=18);
};

} // namespace fez
