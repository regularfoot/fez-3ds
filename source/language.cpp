#include "panel.hpp"
#include "checksum.hpp"
#include <string.h>

namespace fez {
namespace {
// tools/languages.py writes each language contiguously. Equal offsets mean
// that this copy of the game does not supply that language.
struct Bank {
    char format[4];
    uint32_t primary, events, checksum, offset[LanguageCount+1];
};
struct LanguageHeader {
    uint32_t id, glyphs, small, credits, pages, checksum;
};
struct Entry { uint32_t event; Page page; };
static_assert(sizeof(Bank)==60 && sizeof(LanguageHeader)==24 && sizeof(Entry)==448);

bool validFont(const Glyph* font,unsigned count) {
    for (unsigned i=0;i<count;++i) {
        const auto& g=font[i];
        if (g.width>32 || g.height>18 || g.advance>32 ||
            (i && g.code<=font[i-1].code)) return false;
    }
    return true;
}

bool validPage(const Page& p) {
    unsigned focus=p.group==DotIntro ? p.focus&~0x100u : p.focus;
    if (!p.group || focus>(p.group>=100 ? 254u : 3u) ||
        !p.topLines || p.topLines>4 || p.name[23]) return false;
    for (auto& row:p.upper) if (row[47]) return false;
    return true;
}

struct File {
    FILE* file;
    ~File() { if (file) fclose(file); }
};

bool readBank(FILE* f,Bank& bank,unsigned& mask) {
    if (!f || fread(&bank,sizeof(bank),1,f)!=1 || memcmp(bank.format,"FZL2",4) ||
        bank.primary>=LanguageCount || !bank.events || bank.events>384 ||
        bank.offset[0]!=sizeof(Bank)) return false;
    unsigned checksum=bank.checksum;
    bank.checksum=0;
    if (crc32(&bank,sizeof(bank))!=checksum) return false;
    for (unsigned i=0;i<LanguageCount;++i) {
        if (bank.offset[i]>bank.offset[i+1]) return false;
        if (bank.offset[i]!=bank.offset[i+1]) mask|=1u<<i;
    }
    return (mask&(1u<<bank.primary)) && !fseek(f,0,SEEK_END) &&
           ftell(f)==long(bank.offset[LanguageCount]);
}
} // namespace

bool Panel::changeLanguage(Game& game,const char* path) {
    auto& store=game.flow.store;
    File handle{fopen(path,"rb")};
    FILE* file=handle.file;
    Bank bank{};
    unsigned mask=0;
    if (!readBank(file,bank,mask)) return false;
    unsigned id=store.language;
    if (id>=LanguageCount || !(mask&(1u<<id))) id=bank.primary;
    LanguageHeader h{};
    if (fseek(file,bank.offset[id],SEEK_SET) || fread(&h,sizeof(h),1,file)!=1 ||
        h.id!=id || !h.glyphs || h.glyphs>1024 || h.small>1024 ||
        !h.credits || h.credits>256 || !credits.data ||
        h.pages<bank.events || h.pages>384) return false;
    // Load only the chosen language. Keep the active UI and dialogue intact
    // until the new font, strings and speech records have all been validated.
    unsigned size=sizeof(settings)+sizeof(strings)+(h.glyphs+h.small)*sizeof(Glyph)+
                  h.credits*sizeof(Credit)+h.pages*sizeof(Entry);
    Table<uint8_t,512*1024> buffer;
    if (bank.offset[id+1]-bank.offset[id]!=sizeof(h)+size ||
        !buffer.read(file,size) || crc32(buffer.data,size)!=h.checksum) return false;
    const auto* names=reinterpret_cast<const char16_t*>(buffer.data);
    const auto* labels=names+sizeof(settings)/sizeof(*names);
    const auto* font=reinterpret_cast<const Glyph*>(labels+sizeof(strings)/sizeof(*labels));
    const auto* small=font+h.glyphs;
    const auto* lines=reinterpret_cast<const Credit*>(small+h.small);
    const auto* entries=reinterpret_cast<const Entry*>(lines+h.credits);
    for (unsigned i=0;i<unsigned(Setting::Count);++i)
        if (!names[48*i] || names[48*i+47]) return false;
    for (unsigned i=0;i<unsigned(Label::None);++i)
        if (!labels[160*i] || labels[160*i+159]) return false;
    if (!validFont(font,h.glyphs) || !validFont(small,h.small)) return false;
    for (unsigned i=0;i<h.credits;++i) if (lines[i].line[79]) return false;
    for (unsigned i=0;i<h.pages;++i) {
        if (!validPage(entries[i].page)) return false;
        unsigned prev=i ? entries[i-1].event : 0;
        if (entries[i].event<prev || entries[i].event>prev+unsigned(i!=0)) return false;
    }
    if (entries[h.pages-1].event+1!=bank.events) return false;

    // Page breaks differ across languages. Preserve the scripted event and
    // clamp its subpage, including a queued camera stop in Dot's tour.
    auto& story=game.story;
    auto remap=[&](int page) -> int {
        if (page<0 || language>=LanguageCount) return page;
        if (unsigned(page)>=story.count) return -2;
        unsigned event=eventIds[page], part=0;
        while (part<unsigned(page) && eventIds[page-part-1]==event) ++part;
        for (unsigned i=0;i<h.pages;++i) if (entries[i].event==event) {
            if (entries[i].page.group!=story.pages[page].group) return -2;
            while (part && i+1<h.pages && entries[i+1].event==event) { ++i; --part; }
            return int(i);
        }
        return -2;
    };
    int current=remap(game.page),pending=remap(game.tour.nextPage);
    if (current<-1 || pending<-1 || current>=int(h.pages) || pending>=int(h.pages)) return false;
    if (h.small && !smallGlyphs.data && !smallGlyphs.allocate(1024)) return false;
    memcpy(settings,names,sizeof(settings));
    memcpy(strings,labels,sizeof(strings));
    memcpy(glyphs,font,h.glyphs*sizeof(Glyph));
    if (h.small) memcpy(smallGlyphs.data,small,h.small*sizeof(Glyph));
    memcpy(credits.data,lines,h.credits*sizeof(Credit));
    count=h.glyphs;
    smallCount=h.small;
    creditCount=h.credits;
    for (unsigned i=0;i<h.pages;++i) {
        auto& p=story.pages[i];
        p=entries[i].page;
        eventIds[i]=entries[i].event;
        story.waitBefore[i]=p.group==DotIntro && (p.focus&0x100u);
        if (story.waitBefore[i]) p.focus&=~0x100u;
    }
    story.count=h.pages;
    game.page=current;
    game.tour.nextPage=pending;
    if (current>=0) game.promptAt=game.speech()->promptDelay();
    game.letterText=text(Label::GEEZER_LETTER);
    store.languageMask=mask;
    store.language=language=id;
    ++game.flow.version;
    return true;
}
} // namespace fez
