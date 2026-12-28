#include "panel.hpp"
#include "checksum.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <unistd.h>

using namespace fez;
namespace {
Game g;
Panel panel;
uint32_t image[512*256];
const auto& bank=g.flow.store;
unsigned pageCount=0, hintCount=0;
void load(const std::string& data) {
    auto* f=fopen((data+"/story.bin").c_str(),"rb");
    assert(f && g.story.read(f));
    fclose(f);
    f=fopen((data+"/panel.bin").c_str(),"rb");
    assert(f && panel.read(f));
    fclose(f);
}

void checkLayout() {
    auto& flow=g.flow;
    auto& story=g.story;
    assert(panel.language==bank.language && panel.setting(Setting::Language)[0]);
    assert(g.letterText==panel.text(Label::GEEZER_LETTER));
    for (unsigned group=Letter;group<=ArchHelp;++group) assert(story.find(group)>=0);
    for (unsigned i=0;i<flow.rows();++i) {
        flow.choice=i;
        MenuBox box;
        panel.menu(image,g,&box);
        assert(box.present() && box.x>=16 && box.x+box.w<=384 && box.y>40 && box.y+box.h<=211);
    }
    for (bool large:{false,true}) {
        for (unsigned j=unsigned(Label::ROTATE_INSTRUCTIONS);j<unsigned(Label::None);++j) {
            for (auto* p=panel.text(Label(j));*p;++p) assert(*p!=u'{' && *p!=u'}');
            auto b=panel.scroll(image,Label(j),large);
            assert(b.w<=388 && b.h<=86 && b.large==large);
            unsigned ink=0;
            for (int y=0;y<96;++y) for (int x=0;x<512;++x) {
                if (!(image[Canvas::offset(x,128+y)]&255)) continue;
                ++ink;
                assert(x>=4 && x<b.w-4 && y<b.h-8);
                assert((image[Canvas::offset(x,y+4)]&255)==255);
            }
            assert(ink);
            ++hintCount;
        }
        for (unsigned j=0;j<story.count;++j) {
            const auto& page=story.pages[j];
            auto b=panel.bubble(image,page,159,large);
            assert(b.w<=388 && b.h<=216 && b.large==large);
            if (page.group==Letter) {
                unsigned ink=0;
                for (int y=0;y<216;++y) for (int x=0;x<192;++x) {
                    if (image[Canvas::offset(x,y)]!=0x362f25ff) continue;
                    ++ink;
                    assert(x>0 && x<b.w-1 && y>0 && y<b.h-1);
                }
                assert(ink && b.assistWidth>4 && b.assistWidth<=304);
            }
            for (unsigned line=0;line<page.topLines;++line)
                for (auto* p=page.upper[line];*p;++p) assert(panel.find(*p,page.zu()));
            ++pageCount;
        }
    }
}

void input(Input key) {
    assert(g.flow.advance(g,key,Tick));
    assert(g.flow.advance(g,{},Tick));
}

void cycle(const std::string& file,int direction,bool unlocked) {
    auto& flow=g.flow;
    flow.store.slots[0].history.global=unlocked ? WorldHistory::Stereo : 0;
    flow.show(Screen::Settings);
    assert(flow.advance(g,{},Tick));
    assert(flow.rows()==6u+unlocked);
    // Up from the first row wraps to Language, after all existing options.
    Input up{};
    up.climb=1;
    input(up);
    assert(flow.languageRow(flow.choice));
    unsigned first=bank.language, visited=0;
    g.page=int(g.story.count)-1;
    g.tour.nextPage=g.story.find(DotIntro);
    unsigned current=panel.eventIds[g.page],queued=panel.eventIds[g.tour.nextPage];
    do {
        unsigned old=bank.language;
        assert(!(visited&(1u<<old)));
        visited|=1u<<old;
        Input press{};
        if (!direction) press.jump=true;
        else press.move=float(direction);
        input(press);
        unsigned expected=old;
        do {
            expected=(expected+(direction<0 ? LanguageCount-1 : 1))%LanguageCount;
        } while (!(bank.languageMask&(1u<<expected)));
        assert(bank.language==expected && panel.changeLanguage(g,file.c_str()));
        assert(panel.eventIds[g.page]==current && panel.eventIds[g.tour.nextPage]==queued);
        assert(g.promptAt==g.speech()->promptDelay());
        if (unlocked && direction==1) checkLayout();
        Input back{};
        back.back=true;
        input(back);
        assert(!flow.writeError && flow.screen==Screen::Options);
        Store saved;
        saved.load(bank.directory);
        assert(saved.language==expected && saved.worldScale==bank.worldScale &&
               saved.largeText==bank.largeText && saved.frontDepth==bank.frontDepth &&
               saved.backDepth==bank.backDepth && saved.anaglyph==bank.anaglyph);
        flow.show(Screen::Settings,5+unlocked);
    } while (bank.language!=first);
    assert(visited==bank.languageMask);
    g.page=g.tour.nextPage=-1;
}

void damaged(const std::string& file,const std::string& root) {
    std::string bad=root+"/truncated.bin";
    FILE* f=fopen(file.c_str(),"rb");
    assert(f && !fseek(f,0,SEEK_END));
    auto size=ftell(f);
    assert(size>=60 && size<6*1024*1024);
    std::vector<uint8_t> bytes(size);
    rewind(f);
    assert(fread(bytes.data(),1,bytes.size(),f)==bytes.size());
    fclose(f);
    auto labels=crc32(panel.strings,sizeof(panel.strings));
    auto pages=crc32(g.story.pages,sizeof(g.story.pages));
    auto unchanged=[&](size_t n) {
        f=fopen(bad.c_str(),"wb");
        assert(f && fwrite(bytes.data(),1,n,f)==n && !fclose(f));
        assert(!panel.changeLanguage(g,bad.c_str()));
        assert(crc32(panel.strings,sizeof(panel.strings))==labels);
        assert(crc32(g.story.pages,sizeof(g.story.pages))==pages);
    };
    unchanged(59);
    unchanged(bytes.size()-1);
    uint32_t offset=0;
    memcpy(&offset,bytes.data()+16+4*bank.language,4);
    assert(offset+26<bytes.size());
    bytes[offset+26]^=1;
    unchanged(bytes.size());
    assert(!remove(bad.c_str()));
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    std::string data=argv[1], file=data+"/languages.bin";
    char root[]="build/test-objects/language-XXXXXX";
    assert(mkdtemp(root));
    load(data);
    g.flow.boot(root);
    assert(g.flow.rows()==0 && !bank.multipleLanguages());
    assert(panel.changeLanguage(g,file.c_str()));
    assert(bank.multipleLanguages());
    unsigned mask=bank.languageMask;
    assert(mask && mask<(1u<<LanguageCount) && (mask&(1u<<bank.language)));
    unsigned primary=bank.language;
    // Old two-byte preferences and tags unavailable on this card.
    for (unsigned id=0;id<LanguageCount;++id) {
        auto* out=fopen((std::string(root)+"/language.v1").c_str(),"wb");
        assert(out && fwrite(Languages[id],1,2,out)==2 && !fclose(out));
        g.flow.store.load(root);
        assert(bank.language==id);
        assert(panel.changeLanguage(g,file.c_str()));
        assert(panel.language==((mask&(1u<<id)) ? id : primary));
    }
    for (bool unlocked:{false,true}) {
        g.flow.store.anaglyph=unlocked;
        g.flow.store.worldScale=unlocked ? Store::OriginalScale : Store::DefaultScale;
        g.flow.store.largeText=unlocked;
        for (int direction:{-1,0,1}) cycle(file,direction,unlocked);
    }
    damaged(file,root);
    assert(!remove((std::string(root)+"/language.v1").c_str()));
    assert(!remove((std::string(root)+"/settings.v1").c_str()));
    assert(!rmdir(root));
    printf("OK: languages mask %03x, %u dialogue and %u hint layouts, settings, resume, damaged bank\n",
           mask,pageCount,hintCount);
}
