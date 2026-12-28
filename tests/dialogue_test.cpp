#include "room.hpp"
#include "panel.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <string>

using namespace fez;
namespace {
Game game;
Panel panel;
uint32_t bubble[512*256];
uint8_t bottom[320*240*3], actual[400*240*3], rightEye[400*240*3];

uint32_t texel(int x,int y) {
    auto zig=[](int n) { return (n & 1)+((n & 2)<<1)+((n & 4)<<2); };
    return bubble[(y/8*64+x/8)*64 + zig(x) + 2*zig(y)];
}

unsigned pixel(const uint8_t* fb,int x,int y) {
    const auto* p=fb+3*(240*x+239-y);
    return p[0]+(p[1]<<8)+(p[2]<<16);
}

int measure(const char16_t* line, bool zu) {
    int w=0;
    for (; *line; ++line) {
        const auto* g=panel.find(*line,zu);
        assert(g);
        w+=g->advance;
    }
    return w;
}

bool load(const char* root,const char* pattern,unsigned page,uint8_t* data,int w) {
    char name[64];
    std::snprintf(name,sizeof(name),pattern,page);
    FILE* f=std::fopen((std::string(root)+"/fez-"+name+".raw").c_str(),"rb");
    if (!f) return false;
    assert(std::fread(data,720,w,f)==size_t(w) && std::fgetc(f)==EOF);
    std::fclose(f);
    return true;
}

bool overlayAt(int x,int y,Bubble b,bool prompt) {
    int sx=b.w-6,sy=b.h-(game.speech()->below() ? 4 : 8);
    for (int j=0; j<b.h; ++j) {
        for (int i=0; i<b.w; ++i) {
            if (prompt && j>=sy && i>=sx && (texel(448+i-sx,j-sy)&255)) continue;
            unsigned rgba=texel(i,j);
            if ((rgba&255)!=255) continue;
            if (pixel(actual,x+i,y+j)!=rgba>>8 || pixel(rightEye,x+i,y+j)!=rgba>>8) return false;
        }
    }
    if (prompt && (x+sx+8>400 || y+sy+8>240)) return false;
    unsigned matched=0,samples=0;
    for (int j=0;j<8;++j) for (int i=0;i<8;++i) {
        unsigned rgba=texel(448+i,j);
        const int alpha=rgba&255;
        if (!alpha || x+sx+i>=400 || y+sy+j>=240) continue;
        // The source prompt has alpha 246. Each eye has a different
        // background, so compare against the full possible blend range.
        auto visible=[&](unsigned value) {
            for (int n=0;n<3;++n) {
                int ink=((rgba>>(8*n+8))&255)*alpha/255;
                int channel=(value>>(8*n))&255;
                if (channel<ink-1 || channel>ink+256-alpha) return false;
            }
            return true;
        };
        if (visible(pixel(actual,x+sx+i,y+sy+j)) &&
            visible(pixel(rightEye,x+sx+i,y+sy+j))) ++matched;
        ++samples;
    }
    if (!samples || (prompt ? matched!=samples : matched==samples)) return false;
    return true;
}

void compare(const char* directory,Bubble b,unsigned stop=0,bool prompt=false) {
    const unsigned i=stop ? stop : game.page;
    assert(load(directory,stop?"bottom-stop-%03u":"bottom-text-%02u",i,actual,320));
    assert(!std::memcmp(bottom,actual,sizeof(bottom)));
    assert(load(directory,stop?"stop-%03u":"text-%02u",i,actual,400));
    assert(load(directory,stop?"stop-%03u-right":"text-%02u-right",i,rightEye,400));
    // The top edge includes the tail on upside-down speech boxes. Use the
    // middle of its first opaque row as a cheap way to locate both on LCD.
    int sx=b.w/2, sy=0;
    while (sy<b.h && !(texel(sx,sy)&255)) ++sy;
    assert(sy<b.h);
    for (int y=3; y+b.h<=237; ++y)
        for (int x=4; x+b.w<=396; ++x)
            if (pixel(actual,x+sx,y+sy)==texel(sx,sy)>>8 && overlayAt(x,y,b,prompt)) return;
    std::fprintf(stderr,"page %d, stop %u: overlay missing, shifted, clipped or distorted\n",game.page,stop);
    assert(false);
}
} // namespace

int main(int argc,char** argv) {
    bool rapid=argc==3 && !std::strcmp(argv[1],"--pages");
    bool replay=argc==3 && !std::strcmp(argv[1],"--lcd");
    assert(argc==1 || argc==2 || rapid || replay);
    FILE* f=std::fopen("build/data/story.bin","rb");
    assert(f && game.story.read(f));
    std::fclose(f);
    f=std::fopen("build/data/panel.bin","rb");
    assert(f && panel.read(f));
    std::fclose(f);
    // A partially typed line must start at the same margin as the
    // finished one, with the same glyphs as ordinary speech.
    {
        auto* body=panel.strings[unsigned(Label::GEEZER_LETTER)];
        char16_t saved[160];
        std::memcpy(saved,body,sizeof(saved));
        const bool russian=panel.find(u'ё') && panel.find(u'Ё');
        const auto* sample=russian ? u"дом\n  ёж" : u"abc\n  hi";
        const auto* shape=russian ? u"ДОМ\nЁЖ" : u"ABC\nHI";
        std::copy_n(sample,9,body);
        Page page{};
        page.group=Letter;
        static uint32_t reference[512*256];
        Canvas c{panel,reference};
        for (unsigned n : {3u,7u,8u}) {
            panel.bubble(bubble,page,n);
            c.clear(128);
            c.smallLabel(10,9,shape,0x362f25);
            char16_t last[]={shape[4],n==8 ? shape[5] : char16_t(0),0};
            if (n>6) c.smallLabel(10,18,last,0x362f25);
            for (int y=0;y<128;++y)
                for (int x=0;x<108;++x)
                    assert((texel(x,y)==0x362f25ff)==(reference[Canvas::offset(x,y)]==0x362f25ff));

            // Compare the large letter to an ordinary line of large dialogue.
            // The first glyph must stay at the same margin during reveal.
            panel.bubble(bubble,page,n,true);
            std::copy_n(bubble,512*256,reference);
            for (int row=0;row<2;++row) {
                Page line{};
                line.group=Elder;
                line.topLines=1;
                if (!row) std::copy_n(shape,3,line.upper[0]);
                else if (n>6) std::copy_n(last,2,line.upper[0]);
                Bubble big=panel.bubble(bubble,line,159,true);
                int left=162;
                for (int j=0;j<10;++j)
                    for (int x=0;x<162;++x)
                        if (reference[Canvas::offset(x,12+13*row+j)]==0x362f25ff)
                            left=std::min(left,x);
                if (row && n<=6) { assert(left==162); continue; }
                assert(left==16);
                int start=big.w;
                for (int j=0;j<10;++j)
                    for (int x=0;x<big.w;++x)
                        if (texel(x,4+j)==0xffffffffu) start=std::min(start,x);
                assert(start<big.w);
                for (int j=0;j<10;++j)
                    for (int x=0;x<big.w-start;++x)
                        assert((reference[Canvas::offset(left+x,12+13*row+j)]==0x362f25ff)
                               ==(texel(start+x,4+j)==0xffffffffu));
            }
        }
        std::memcpy(body,saved,sizeof(saved));
    }
    if (replay) {
        unsigned index,page,button,count=0;
        while (std::scanf("%u %u %u",&index,&page,&button)==3) {
            assert(index && page<game.story.count && button<=1);
            game.page=int(page);
            auto& p=*game.speech();
            assert(p.group!=Letter);
            compare(argv[2],panel.bubble(bubble,p),index,button!=0);
            ++count;
        }
        assert(count && std::feof(stdin));
        std::printf("OK: %u exact stereo speech captures, prompt timing and lower LCD\n",count);
        return 0;
    }
    if (rapid) {
        f=std::fopen(argv[2],"rb");
        assert(f);
        for (unsigned frame=0; frame<512; ++frame) {
            game.page=int(frame%(game.story.count+1))-1;
            unsigned index,hash,repeated,expected=2166136261u;
            for (auto pixel:bottom) expected=(expected^pixel)*16777619u;
            assert(std::fscanf(f,"%u,%x,%u\n",&index,&hash,&repeated)==3);
            assert(index==frame+1 && !repeated && hash==expected);
        }
        assert(std::fgetc(f)==EOF);
        std::fclose(f);
        std::puts("OK: lower LCD pages stayed black during 512 consecutive text changes");
    }
    // Both scripts should have one-pixel stems and a single crossbar at
    // the final LCD resolution, with seven rows of ink at the larger size.
    for (char16_t ch : {u'H',u'Н'}) {
        Page page{};
        page.group=Elder;
        page.topLines=1;
        page.upper[0][0]=ch;
        Bubble big=panel.bubble(bubble,page,159,true);
        const int x=(big.w-8)/2+1;
        for (int j=-1;j<=7;++j)
            for (int i=-1;i<=6;++i) {
                bool ink=j>=0 && j<7 && (i==0 || i==5 || (j==3 && i>0 && i<5));
                assert((texel(x+i,5+j)==0xffffffffu)==ink);
            }
    }
    for (unsigned i=unsigned(Label::ROTATE_INSTRUCTIONS);i<unsigned(Label::None);++i) {
        Bubble size=panel.scroll(bubble,Label(i),true);
        assert(size.large && size.w<=388 && size.h<=86);
        unsigned ink=0;
        for (int y=0;y<96;++y) for (int x=0;x<512;++x) {
            if (!(texel(x,128+y)&255)) continue;
            ++ink;
            assert(x>=4 && x<size.w-4 && y<size.h-8);
            assert((texel(x,y+4)&255)==255);
        }
        assert(ink);
    }
    unsigned captured=0;
    int maxWidth=0;
    for (unsigned i=0; i<game.story.count; ++i) {
        game.page=int(i);
        auto& p=*game.speech();
        Bubble big=panel.bubble(bubble,p,159,true);
        assert(big.large && big.w<=388 && big.h<=216);
        if (p.group==Letter) {
            assert(big.w==162 && big.h==192 && big.assistWidth>4 && big.assistWidth<=304);
            unsigned ink=0;
            for (int y=0;y<216;++y)
                for (int x=0;x<192;++x)
                    if (texel(x,y)==0x362f25ff) {
                        ++ink;
                        assert(x>0 && x<big.w-1 && y>0 && y<big.h-1);
                    }
            assert(ink>0);
        }
        Bubble b=panel.bubble(bubble,p);
        assert(!b.large);
        if (!p.below()) assert(big.h>b.h && big.w>=b.w);
        else {
            assert((big.w-16)%14==0 && big.w>=16+14*int(p.topLines));
            if (b.h>116) assert(big.w>16+14*int(p.topLines));
        }
        assert(b.w<=388 && b.h<=208);
        if (p.below()) assert(b.w==16+8*int(p.topLines) && b.h<=177);
        else if (p.zu()) assert(b.h<=80);
        maxWidth=std::max(maxWidth,b.w);
        if (p.group==Letter) {
            assert(b.w==108 && b.h==128);
            unsigned ink=0;
            for (int y=0;y<136;++y)
                for (int x=0;x<160;++x)
                    if (texel(x,y)==0x362f25ff) {
                        ++ink;
                        assert(x>0 && x<b.w-1 && y>0 && y<b.h-1);
                    }
            assert(ink>0);
        } else {
            if (!p.below()) assert(b.h<=48 && b.w<=194);
            for (unsigned row=0; row<p.topLines; ++row) {
                int w=measure(p.upper[row],p.zu());
                assert(w>0 && (p.below() ? (w+1)/2<=b.h-16 : (w+1)/2<=b.w-12));
            }
            unsigned ink=0,letters=0;
            for (int y=0;y<b.h;++y)
                for (int x=0;x<b.w;++x) {
                    unsigned c=texel(x,y);
                    ink+=c==255;
                    letters+=c==0xffffffffu;
                }
            assert(ink>unsigned(b.w*b.h/2) && letters>0);
        }
        // Every scripted line, plus one optional village conversation.
        if (argc==2 && (p.group==Letter || (p.group>=Elder && p.group<=HexEnd)
                       || int(i)==game.story.find(114))) {
            compare(argv[1],b);
            ++captured;
        }
    }
    std::printf("OK: %u pages, top width <= %d px, white type on black, Zu alphabet\n",
                game.story.count,maxWidth);
    if (argc==2) std::printf("OK: %u stereo overlays exact, lower LCD black\n",captured);
}
