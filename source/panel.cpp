#include "panel.hpp"
#include "room.hpp"
#include <string.h>

namespace fez {

static bool readFont(FILE* f, unsigned& count, Glyph* glyphs, unsigned limit) {
    if (!f || fread(&count,4,1,f)!=1 || !count || count>limit ||
        fread(glyphs,sizeof(Glyph),count,f)!=count) return false;
    for (unsigned i=0; i<count; ++i) {
        const auto& g=glyphs[i];
        if (g.width>32 || g.height>18 || (i && g.code<=glyphs[i-1].code)) return false;
    }
    return true;
}

bool Panel::read(FILE* f) {
    char magic[4];
    if (!f || fread(magic,1,4,f)!=4 || memcmp(magic,"FUI5",4) ||
        !readFont(f,count,glyphs,256) || !readFont(f,zuCount,zuGlyphs,128) ||
        fread(strings,1,sizeof(strings),f)!=sizeof(strings)) return false;
    for (auto& s:strings) if (!s[0] || s[159]) return false;
    // Older FUI5 imports spell out TOUCH in this tutorial. Keep the
    // translation and line breaks while substituting the B button glyph.
    auto& hint=strings[unsigned(Label::FPVIEW_INSTRUCTIONS)];
    for (unsigned i=0;i+5<160 && hint[i];++i) {
        if (memcmp(hint+i,u"TOUCH",5*sizeof(char16_t))) continue;
        hint[i]=0xe001;
        memmove(hint+i+1,hint+i+5,(160-i-5)*sizeof(char16_t));
        break;
    }
    for (auto& pic:pictures) {
        if (fread(&pic.w,2,1,f)!=1 || fread(&pic.h,2,1,f)!=1 ||
            !pic.w || pic.w>512 || !pic.h || pic.h>256 ||
            !pic.pixels.read(f,pic.w*pic.h*4)) return false;
    }
    if (fread(&creditCount,4,1,f)!=1 || !creditCount || !credits.read(f,creditCount)) return false;
    for (unsigned i=0;i<creditCount;++i) if (credits[i].line[79]) return false;
    return fgetc(f)==EOF;
}

const Glyph* Panel::find(char32_t ch, bool zu) const {
    auto* table=zu ? zuGlyphs : glyphs;
    unsigned low=0, size=zu ? zuCount : count, high=size;
    while (low<high) {
        unsigned mid=(low+high)/2;
        if (table[mid].code<ch) low=mid+1;
        else high=mid;
    }
    return low<size && table[low].code==ch ? table+low : nullptr;
}

void Canvas::clear(int height) {
    memset(tile,0,512*((height+7)&~7)*sizeof(*tile));
}
void Canvas::rect(int x,int y,int w,int h,unsigned rgb) {
    for (int i=0;i<h;++i)
        for (int j=0;j<w;++j) pixel(x+j,y+i,rgb);
}
void Canvas::image(Art art,int x,int y,int w,int h,bool flip) {
    const auto& a=font.picture(art);
    if (!w) w=a.w;
    if (!h) h=a.h;
    for (int j=0;j<h;++j) {
        int srcY=(flip ? h-1-j : j)*a.h/h;
        for (int i=0;i<w;++i) {
            unsigned rgba=a.color(i*a.w/w,srcY);
            if ((rgba&255) && unsigned(x+i)<512 && unsigned(y+j)<256)
                tile[offset(x+i,y+j)]=rgba;
        }
    }
}

static bool keyGlyph(char16_t ch) { return ch>=0xe000 && ch<=0xe009; }

int Canvas::width(const char16_t* text) const {
    int w=0;
    for (;*text && *text!='\n';++text) {
        if (keyGlyph(*text)) w+=17;
        else if (const auto* g=font.find(*text,zu)) w+=g->advance;
    }
    return w;
}

void Canvas::label(int x,int y,const char16_t* text,unsigned rgb,int scale) {
    for (;*text && *text!='\n';++text) {
        if (keyGlyph(*text)) {
            if (*text>=0xe004) {
                image(Art(unsigned(Art::A)+*text-0xe000),x,y-3*scale,16*scale,16*scale);
                x+=17*scale;
                continue;
            }
            const auto& pic=font.picture(Art(unsigned(Art::A)+*text-0xe000));
            for (int j=0;j<8;++j)
                for (int i=0;i<8;++i) {
                    unsigned rgba=pic.color(4+i,4+j);
                    if ((rgba&255)>=128)
                        rect(x+i*2*scale,y+(2*j-3)*scale,2*scale,2*scale,rgba>>8);
                }
            x+=17*scale;
            continue;
        }
        const auto* g=font.find(*text,zu);
        if (!g) continue;
        for (int j=0;j<g->height;++j)
            for (int i=0;i<g->width;++i)
                if (g->rows[j]&(1u<<i))
                    rect(x+(g->left+i)*scale,y+(g->top-(zu ? 1 : 8)+j)*scale,scale,scale,rgb);
        x+=g->advance*scale;
    }
}

void Canvas::smallLabel(int x,int y,const char16_t* text,unsigned rgb) {
    // Cyrillic and Latin strokes come in 2x2 blocks. Sample one point
    // per block, accumulating the odd character advances in half pixels.
    int pen=0;
    for (;*text && *text!='\n';++text) {
        if (keyGlyph(*text)) {
            Art art=Art(unsigned(Art::A)+*text-0xe000);
            if (*text>=0xe004) image(art,x+pen/2,y-2,8,8);
            else image(art,x+pen/2-4,y-6,16,16);
            pen+=17;
            continue;
        }
        auto* g=font.find(*text,zu);
        if (!g) continue;
        for (int j=0;j<g->height;j+=2)
            for (int i=0;i<g->width;i+=2)
                if (g->rows[j]&(1u<<i))
                    pixel(x+(pen+g->left+i)/2,y+(g->top-(zu ? 1 : 8)+j)/2,rgb);
        pen+=g->advance;
    }
}

void Canvas::centered(int x,int y,const char16_t* text,unsigned rgb,int scale,int step) {
    while (*text) {
        label(x-width(text)*scale/2,y,text,rgb,scale);
        while (*text && *text!='\n') ++text;
        if (*text) ++text;
        y+=step*scale;
    }
}

Bubble Panel::bubble(uint32_t* tiled,const Page& p,unsigned characters) const {
    Canvas c{*this,tiled,p.zu()};
    constexpr int dialogueStep=9;
    if (p.group==Letter) {
        c.clear(136);
        c.image(Art::Mail,-34,-20,160,160);
        char16_t visible[160]{};
        auto* letter=text(Label::GEEZER_LETTER);
        // The dialogue is authored in capitals, the letter in mixed case.
        // Keep one glyph per reveal tick, including on existing imports.
        for (unsigned i=0;i<characters && i<159 && letter[i];++i) {
            char16_t ch=letter[i];
            if (ch>=u'a' && ch<=u'z') ch-=u'a'-u'A';
            else if (ch>=u'а' && ch<=u'я') ch-=u'а'-u'А';
            else if (ch==u'ё') ch=u'Ё';
            visible[i]=ch;
        }
        constexpr int leftMargin=10;
        int y=9;
        const char16_t* row=visible;
        while (*row) {
            while (*row==u' ' || *row==u'\t') ++row;
            c.smallLabel(leftMargin,y,row,0x362f25);
            y+=*row==u'\n' ? 6 : dialogueStep;
            while (*row && *row!='\n') ++row;
            if (*row) ++row;
        }
        auto* assist=text(Label::AchievementInTrialResume);
        c.smallLabel(194,5,assist,0x101010);
        c.smallLabel(193,4,assist,0x80ff80);
        return {108,128};
    }
    if (p.below()) {
        // The hexahedron speaks in vertical Zu columns. Keep one authored
        // line per column, rotating the two-pixel strokes with the text.
        c.clear(192);
        int w=16+8*int(p.topLines),h=40;
        for (unsigned i=0;i<p.topLines;++i) {
            int height=16+(c.width(p.upper[i])+1)/2;
            if (height>h) h=height;
        }
        c.rect(3,0,w-6,h,0);
        c.rect(1,1,w-2,h-2,0);
        c.rect(0,3,w,h-6,0);
        for (unsigned i=0;i<p.topLines;++i) {
            int pen=0;
            int x=w-9-8*int(i);
            for (const auto* ch=p.upper[i];*ch;++ch) {
                const auto* g=find(*ch,true);
                if (!g) continue;
                for (int j=0;j<g->height;j+=2)
                    for (int k=0;k<g->width;k+=2)
                        if (g->rows[j]&(1u<<k))
                            c.pixel(x-(g->top-1+j)/2,8+(pen+g->left+k)/2,0xffffff);
                pen+=g->advance;
            }
        }
        c.image(Art::Prompt,448,0,8,8);
        // These columns are already drawn at one pixel per stroke.
        return {w,h};
    }
    c.clear(128);
    constexpr int pad=6;
    int step=p.zu() ? 7 : dialogueStep;
    int w=41,h=int(p.topLines)*step+7;
    for (unsigned i=0;i<p.topLines;++i) {
        int width=(c.width(p.upper[i])+1)/2+pad*2;
        if (width>w) w=width;
    }
    if (h<16) h=16;
    constexpr int top=0;
    c.rect(8,top,w-16,h,0);
    c.rect(0,top+8,w,h-16,0);
    c.image(Art::NW,0,top,8,8);
    c.image(Art::NE,w-8,top,8,8);
    c.image(Art::SW,0,top+h-8,8,8);
    c.image(Art::SE,w-8,top+h-8,8,8);
    c.image(Art::Tail,w/2-3,h,4,4);
    for (unsigned i=0;i<p.topLines;++i) {
        const auto* line=p.upper[i];
        c.smallLabel((w-(c.width(line)+1)/2)/2,top+(p.zu() ? 4 : 5)+step*i,line,0xffffff);
    }
    // The button is an independent sprite sharing the page's texture.
    c.image(Art::Prompt,448,0,8,8);
    return {w,h+4};
}

Bubble Panel::scroll(uint32_t* tiled,Label id) const {
    Canvas c{*this,tiled};
    c.clear(224);
    const auto* s=text(id);
    int w=c.width(s),rows=1;
    for (const auto* p=s;*p;++p) {
        if (*p!='\n') continue;
        ++rows;
        int n=c.width(p+1);
        if (w<n) w=n;
    }
    // A and C are 32x32 faces with opposite half-trile offsets. Their
    // painted regions are 20x20 and 16x20, including four-pixel curls.
    // Keep the curls at native resolution even on a multi-line translation.
    w=w<32 ? 36 : 20+2*((w+3)/4);
    int body=rows==1 ? 16 : rows*9+2;
    const auto& a=picture(Art::ScrollA);
    const auto& b=picture(Art::ScrollB);
    const auto& d=picture(Art::ScrollC);
    auto copy=[&](const Picture& pic,int x,int y,int u,int v) {
        unsigned rgba=pic.color(u,v);
        if (rgba&255) tiled[Canvas::offset(x,y)]=rgba;
    };
    for (int j=0;j<body+4;++j) {
        int u=j<4 ? j : 4+(j-4)*16/body;
        for (int i=0;i<20;++i) copy(a,i,j,i+12,u+12);
        int v=j>=body ? 16+j-body : j*16/body;
        for (int i=0;i<16;++i) copy(d,w-16+i,j+4,i,v);
    }
    for (int y=0;y<body;++y)
        for (int x=20;x<w-16;++x)
            copy(b,x,y+4,((x-20)/2)%16,y*16/body);
    // Ink and paper fade at different times in TextScroll.OpenOrClose.
    int y=128+(body-9*rows)/2+2;
    while (*s) {
        c.smallLabel((w-(c.width(s)+1)/2)/2,y,s,0);
        while (*s && *s!='\n') ++s;
        if (*s) ++s;
        y+=9;
    }
    return {w,body+8};
}

} // namespace fez
