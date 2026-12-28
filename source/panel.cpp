#include "panel.hpp"
#include "reading_font.hpp"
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
    if (fread(&creditCount,4,1,f)!=1 || !creditCount || creditCount>256 ||
        !credits.allocate(256) || fread(credits.data,sizeof(Credit),creditCount,f)!=creditCount) return false;
    for (unsigned i=0;i<creditCount;++i) if (credits[i].line[79]) return false;
    if (fgetc(f)!=EOF) return false;
    language=LanguageCount;
    smallCount=0;
    memset(lowerStars,0,sizeof lowerStars);
    Canvas::lower(*this,lowerStars).image(Art::Stars,0,0);
    return true;
}

static const Glyph* lookup(const Glyph* table,unsigned size,char32_t ch) {
    unsigned low=0, high=size;
    while (low<high) {
        unsigned mid=(low+high)/2;
        if (table[mid].code<ch) low=mid+1;
        else high=mid;
    }
    return low<size && table[low].code==ch ? table+low : nullptr;
}

const Glyph* Panel::find(char32_t ch,bool zu) const {
    return zu ? lookup(zuGlyphs,zuCount,ch) : lookup(glyphs,count,ch);
}

const Glyph* Panel::compactGlyph(char16_t ch) const {
    return lookup(smallGlyphs.data,smallCount,ch);
}

void Canvas::clear(int height) {
    if (lcd) { memset(lcd,0,320*240*3); return; }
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
            unsigned rgba=a.color(w==a.w ? i : i*a.w/w,srcY);
            if (rgba&255) put(x+i,y+j,rgba);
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
        if (font.smallCount && !zu) {
            if (const auto* g=font.compactGlyph(*text)) {
                for (int j=0;j<g->height;++j)
                    for (int i=0;i<g->width;++i)
                        if (g->rows[j]&(1u<<i)) pixel(x+pen/2+g->left+i,y+g->top-8+j,rgb);
                pen+=2*g->advance;
                continue;
            }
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

// Keep measurements and rasterization on the same integer pen. The
// original compact face keeps its half-dot advances and its own rounding.
static int readingAdvance(const Canvas& c,char16_t ch) {
    if (keyGlyph(ch)) return 11;
    if (!c.zu) {
        auto letter=reading::letter(ch);
        if (letter.width) return letter.advance();
    }
    const Glyph* g=c.font.find(ch,c.zu);
    return g ? g->advance : 0;
}

static int lineWidth(const Canvas& c,const char16_t* text,bool large) {
    if (!large) {
        if (!c.font.smallCount || c.zu) return (c.width(text)+1)/2;
        int pen=0;
        for (;*text && *text!=u'\n';++text) {
            if (keyGlyph(*text)) pen+=17;
            else if (auto* small=c.font.compactGlyph(*text)) pen+=2*small->advance;
            else if (auto* g=c.font.find(*text)) pen+=g->advance;
        }
        return (pen+1)/2;
    }
    int width=0;
    for (;*text && *text!=u'\n';++text) width+=readingAdvance(c,*text);
    return width;
}

static void readingLine(Canvas& c,int x,int y,const char16_t* text,unsigned color,bool large) {
    if (!large) {
        c.smallLabel(x,y,text,color);
        return;
    }
    for (;*text && *text!=u'\n';++text) {
        char16_t one[]={*text,0};
        auto g=c.zu ? reading::Letter{} : reading::letter(*text);
        if (keyGlyph(*text)) {
            c.smallLabel(x,y+1,one,color);
        } else if (g.width) {
            for (int j=0;j<9;++j) {
                unsigned row=g.row[j];
                if (!row) continue;
                for (int i=0;i<g.width;++i)
                    if (row & (1u<<(g.width-1-i))) c.pixel(x+i+1,y+g.top+j,color);
            }
        } else {
            // Zu and any additional symbols remain on the imported sheet.
            c.label(x,y,one,color);
        }
        x+=readingAdvance(c,*text);
    }
}

// Wrap the large face at word boundaries or between Zu glyphs. The buffer has
// room for two code units per input character including the terminator.
static char16_t* wrapText(const Canvas& c,const char16_t* src,char16_t* dst,int limit) {
    while (*src) {
        const auto* end=src;
        const char16_t* space=nullptr;
        int width=0;
        while (*end && *end!=u'\n') {
            if (*end==u' ') space=end;
            width+=readingAdvance(c,*end);
            if (width>limit && end>src) {
                if (space && space>src) end=space;
                break;
            }
            ++end;
        }
        while (src<end) *dst++=*src++;
        if (*src) {
            *dst++=u'\n';
            if (*src==u' ' || *src==u'\n') ++src;
        }
    }
    *dst=0;
    return dst;
}

Bubble Panel::bubble(uint32_t* tiled,const Page& p,unsigned characters,bool large) const {
    Canvas c{*this,tiled,p.zu()};
    int dialogueStep=smallCount ? 12 : 9;
    if (p.group==Letter) {
        c.clear(large ? 216 : 136);
        if (large) c.image(Art::Mail,-51,-30,240,240);
        else c.image(Art::Mail,-34,-20,160,160);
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
        int leftMargin=large ? 15 : 10;
        int y=large ? 13 : 9;
        const char16_t* row=visible;
        while (*row) {
            while (*row==u' ' || *row==u'\t') ++row;
            readingLine(c,leftMargin,y,row,0x362f25,large);
            y+=*row==u'\n' ? (large ? 9 : 6) : (large ? (smallCount ? 17 : 13) : dialogueStep);
            while (*row && *row!='\n') ++row;
            if (*row) ++row;
        }
        auto* assist=text(Label::AchievementInTrialResume);
        readingLine(c,194,5,assist,0x101010,large);
        readingLine(c,193,4,assist,0x80ff80,large);
        if (large) return {162,192,true,lineWidth(c,assist,true)+4};
        return {108,128,false,lineWidth(c,assist,false)+4};
    }
    if (p.below()) {
        // The hexahedron speaks in vertical Zu columns. Keep one authored
        // line per column, rotating the two-pixel strokes with the text.
        c.clear(large ? 216 : 192);
        const int stride=large ? 14 : 8, unit=large ? 1 : 2;
        char16_t lines[4*48*2];
        auto* next=lines;
        int w=16,h=40;
        for (unsigned i=0;i<p.topLines;++i) {
            if (i) *next++=u'\n';
            next=wrapText(c,p.upper[i],next,large ? 200 : 4096);
        }
        for (auto* line=lines;line<next;) {
            w+=stride;
            int height=16+lineWidth(c,line,large);
            if (height>h) h=height;
            while (line<next && *line++!=u'\n') {}
        }
        c.rect(3,0,w-6,h,0);
        c.rect(1,1,w-2,h-2,0);
        c.rect(0,3,w,h-6,0);
        auto* ch=lines;
        for (int x=w-9;ch<next;x-=stride) {
            int pen=0;
            for (;ch<next && *ch!=u'\n';++ch) {
                const auto* g=find(*ch,true);
                if (!g) continue;
                for (int j=0;j<g->height;j+=unit)
                    for (int k=0;k<g->width;k+=unit)
                        if (g->rows[j]&(1u<<k))
                            c.pixel(x-(g->top-1+j)/unit,8+(pen+g->left+k)/unit,0xffffff);
                pen+=g->advance;
            }
            if (ch<next) ++ch;
        }
        c.image(Art::Prompt,448,0,8,8);
        return {w,h,large};
    }
    c.clear(128);
    int pad=large ? 9 : 6;
    int step=p.zu() ? (large ? 14 : 7) : (large ? (smallCount ? 17 : 12) : dialogueStep);
    int w=41,h=int(p.topLines)*step+7;
    for (unsigned i=0;i<p.topLines;++i) {
        int width=lineWidth(c,p.upper[i],large)+pad*2;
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
        readingLine(c,(w-lineWidth(c,line,large))/2,top+(p.zu() ? 4 : 5)+step*i,line,0xffffff,large);
    }
    // The button is an independent sprite sharing the page's texture.
    c.image(Art::Prompt,448,0,8,8);
    return {w,h+4,large};
}

Bubble Panel::scroll(uint32_t* tiled,Label id,bool large) const {
    Canvas c{*this,tiled};
    c.clear(224);
    const auto* s=text(id);
    char16_t wrapped[320];
    if (large) {
        // Reserve both curls and a safe margin inside the top LCD.
        wrapText(c,s,wrapped,346);
        s=wrapped;
    }
    int w=lineWidth(c,s,large),rows=1;
    for (const auto* p=s;*p;++p) {
        if (*p!='\n') continue;
        ++rows;
        int n=lineWidth(c,p+1,large);
        if (w<n) w=n;
    }
    // A and C are 32x32 faces with opposite half-trile offsets. Their
    // painted regions are 20x20 and 16x20, including four-pixel curls.
    // Keep the curls at native resolution even on a multi-line translation.
    w=w<=16 ? 36 : 20+2*((w+1)/2);
    int step=smallCount ? (large ? 17 : 12) : (large ? 12 : 9);
    int body=rows==1 && !smallCount ? (large ? 20 : 16) : rows*step+(large || smallCount ? 4 : 2);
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
    int y=128+(body-step*rows)/2+2;
    while (*s) {
        readingLine(c,(w-lineWidth(c,s,large))/2,y,s,0,large);
        while (*s && *s!='\n') ++s;
        if (*s) ++s;
        y+=step;
    }
    return {w,body+8,large};
}

} // namespace fez
