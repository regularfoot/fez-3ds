#include "room.hpp"
#include "panel.hpp"
#include "anaglyph.hpp"
#include "checksum.hpp"
#include "frame_gaps.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#include <algorithm>
#include <array>
using namespace fez;
using S=Screen;
namespace {
Game g;
Flow& f=g.flow;
Panel panel;
static uint32_t ui[512*256];
const auto& p=g.player;
constexpr Input A{0,true},B{0,false,false,0,false,true},up{0,false,false,1},down{0,false,false,-1};
void step(Input input={},int times=1) {
    for (int i=0;i<times;++i) {
        g.tick(input);
        if (f.screen==Screen::Play) f.checkpoint(g);
    }
}
void tap(Input input) { step(input); step(); }
void frameGaps() {
    static Game play;
    play.location=AreaZu4Side;
    play.player.speed=1;
    FrameGaps log;
    // The sample belongs to the submitted frame, including across wrap.
    log.begin(play,42,0xffffffffu,80,100);
    log.end(106,true,4);
    play.player.grounded=false;
    log.begin(play,43,0,110,117);
    log.end(124,true,2);
    play.player.grounded=true;
    play.player.speed=0;
    log.begin(play,44,3,128,167,125,155);
    const auto& row=log.rooms[AreaZu4Side];
    assert(log.dirty && row.frames==2 && row.late==1 && row.missed==2 && row.blanks==3);
    assert(row.worst.frame==43 && row.worst.airborne && row.worst.stereo && row.worst.samples==2);
    assert(row.draw==7 && row.update==4 && row.wait==39);
    assert(row.lower==3 && row.sync==27);
    // Idle, suspend, projection change, pause and room load break the pair.
    play.player.speed=1;
    log.begin(play,45,9,180,200);
    log.end(209,false,1);
    log.interrupt();
    log.begin(play,46,16,230,260);
    log.end(270,false,1);
    play.sight.active=true;
    log.begin(play,47,18,280,300);
    play.sight.active=false;
    log.begin(play,48,20,325,340);
    log.end(350,false,1);
    play.flow.screen=S::Pause;
    log.begin(play,49,22,370,380);
    play.flow.screen=S::Play;
    log.begin(play,50,24,410,420);
    log.end(428,false,1);
    play.location=AreaWatertowerSecret;
    log.begin(play,51,26,450,460);
    assert(row.frames==2 && !log.rooms[AreaWatertowerSecret].frames);
    log.end(468,true,4);
    log.begin(play,52,27,470,478);
    log.end(484,true,4);
    // Drop an unbounded interval even if the applet did not signal sleep.
    log.begin(play,53,328,520,560);
    log.end(575,true,4);
    play.viewTurn=.01f;
    assert(!play.turning());
    log.begin(play,54,332,592,620);
    play.viewTurn=0;
    log.begin(play,55,333,628,638);
    log.end(644,true,4);
    play.machines.turn=.25f;
    log.begin(play,56,335,650,668);
    play.machines.turn=0;
    log.begin(play,57,336,676,684);
    log.end(688,true,4);
    play.flow.screen=S::Exit;
    log.begin(play,58,339,702,716);
    const auto& smooth=log.rooms[AreaWatertowerSecret];
    assert(smooth.frames==1 && !smooth.late && !smooth.missed);
    auto* out=tmpfile();
    assert(out);
    log.report(out,1000000);
    rewind(out);
    char line[256];
    assert(fgets(line,sizeof(line),out) &&
           !strcmp(line,"scene=watertower_secret frames=1 late=0 missed=0\n"));
    assert(fgets(line,sizeof(line),out) && strstr(line,"scene=zu_4_side frames=2 late=1 missed=2"));
    assert(strstr(line,"air=1 stereo=1 aa=2 drawUs=7 updateUs=4 waitUs=39"));
    assert(strstr(line,"lowerUs=3 syncUs=27 queueUs=12"));
    assert(!fgets(line,sizeof(line),out));
    fclose(out);
    puts("OK: missed refreshes during movement, timing attribution and interruptions");
}
void splashes() {
    auto keep=f.screen;
    float time=f.time;
    auto bounds=[]() {
        int left=400,right=0,top=240,bottom=0;
        for (int y=0;y<240;++y) for (int x=0;x<512;++x) {
            unsigned pixel=ui[Canvas::offset(x,y)];
            if (x>=400) assert(!pixel);
            if ((pixel&255)<128) continue;
            left=std::min(left,x); right=std::max(right,x);
            top=std::min(top,y); bottom=std::max(bottom,y);
        }
        return std::array<int,4>{left,top,right,bottom};
    };
    auto check=[&](int left,int top,int right,int bottom) {
        auto box=bounds();
        assert(std::abs(box[0]-left)<=2 && std::abs(box[1]-top)<=2);
        assert(std::abs(box[2]-right)<=2 && std::abs(box[3]-bottom)<=2);
    };
    // Source bounds in the Mac intro scaled to the top LCD by width.
    f.screen=S::Polytron;
    f.time=2.38f;
    panel.emblem(ui,f);
    check(126,27,271,172);
    panel.splash(ui,f);
    check(126,177,273,215);
    f.screen=S::Trapdoor;
    panel.splash(ui,f);
    check(34,77,365,164);
    f.screen=S::Trixel;
    f.time=1.46f;
    panel.splash(ui,f);
    check(142,44,257,95);
    panel.emblem(ui,f);
    check(150,91,269,211);
    // The projected CMY planes overlap to produce red, green, blue
    // and black. A small cube made of three disjoint faces fails here.
    for (unsigned ink:{0xff00ffu,0x00ffffu,0xffff00u,0xff0000u,0x00ff00u,0x0000ffu,0u}) {
        unsigned n=0;
        for (int y=90;y<213;++y) for (int x=148;x<272;++x)
            n+=ui[Canvas::offset(x,y)]==((ink<<8)|255);
        assert(n>100);
    }
    f.time=.65f; panel.emblem(ui,f);
    auto in=bounds();
    f.time=2.25f; panel.emblem(ui,f);
    auto out=bounds();
    assert(in[0]<140 && in[2]>275 && in[1]<75);
    assert(out[1]>in[1] && out[3]>205);
    f.time=.1f; panel.emblem(ui,f);
    assert(bounds()[0]==400);
    f.screen=keep;
    f.time=time;
}

void screen(S s) {
    assert(f.screen==s);
    if (!f.menu()) return;
    panel.menu(ui,g);
    for (int y=0;y<240;++y)
        for (int x=400;x<512;++x) assert(!ui[Canvas::offset(x,y)]);
}
void load(const char* root) {
    assert(gomez.load(root));
    std::string base=root;
    for (unsigned i=0;i<LocationCount;++i) {
        FILE* file=fopen((base+"/"+sceneFiles[i]+".bin").c_str(),"rb");
        assert(file && g.levels[i].read(file)); fclose(file);
    }
    FILE* file=fopen((base+"/story.bin").c_str(),"rb");
    assert(file && g.story.read(file)); fclose(file);
    file=fopen((base+"/panel.bin").c_str(),"rb");
    assert(file && panel.read(file)); fclose(file);
    auto hint=std::u16string(panel.text(Label::FPVIEW_INSTRUCTIONS));
    assert(hint.find(u"TOUCH")==hint.npos && hint.find(char16_t(0xe001))!=hint.npos);
    assert(g.linked());
    g.reset();
}

void lower(const char* path) {
    std::vector<uint16_t> atlas(1024*1024);
    std::ifstream src(std::string(path)+"/navigation.bin",std::ios::binary);
    src.seekg(-std::streamoff(atlas.size()*2+512*256*2),std::ios::end);
    src.read(reinterpret_cast<char*>(atlas.data()),atlas.size()*2);
    assert(src.good());
    std::vector<uint8_t> data(320*240*3+2,91);
    // Compare the inactive LCD page with the original tiled reference,
    // including clipped alpha edges, odd addresses and a flipped image.
    Canvas tiled{panel,ui};
    tiled.clear(256);
    tiled.image(Art::Stars,0,0);
    auto samePixels=[&](const uint8_t* pixels) {
        for (unsigned x=0;x<320;++x) for (unsigned y=0;y<240;++y) {
            unsigned rgba=ui[Canvas::offset(x,y)];
            const auto* p=pixels+3*(x*240+239-y);
            assert(p[0]==uint8_t(rgba>>8) && p[1]==uint8_t(rgba>>16) && p[2]==uint8_t(rgba>>24));
        }
    };
    samePixels(panel.lowerStars);
    std::memcpy(data.data()+1,panel.lowerStars,sizeof panel.lowerStars);
    auto lcd=Canvas::lower(panel,data.data()+1);
    for (auto* c:{&tiled,&lcd}) {
        c->image(Art::Cube,-9,195);
        c->image(Art::MapFront,79,-8,256,256,true);
        c->label(14,32,u"18",0xffffff);
        c->rect(316,232,11,15,0x114477);
    }
    samePixels(data.data()+1);
    assert(data.front()==91 && data.back()==91);
    LowerScreen state;
    auto verify=[&](LowerScreen::Page target,const char* name) {
        assert(state.update(g) && state.page==target);
        state.draw(data.data()+1,panel,g,atlas.data());
        assert(!state.update(g));
        assert(data[0]==91 && data.back()==91);
        auto count=std::count_if(data.begin()+1,data.end()-1,[](uint8_t p){return p!=0;});
        assert(target==LowerScreen::Blank ? count==0 : count>1000);
        if (auto* dump=getenv("FEZ_LCD")) {
            std::ofstream out(std::string(dump)+"/fez-"+name+".raw",std::ios::binary);
            out.write(reinterpret_cast<char*>(data.data()+1),data.size()-2);
            assert(out.good());
        }
    };
    g.newGame();
    assert(!state.update(g));
    g.resume(true);
    verify(LowerScreen::Counters,"start");
    g.inventory={25,2,1,1};
    for (unsigned i=1;i<=8;++i) {
        g.inventory.bits=24+i;
        g.assembling=i==8;
        verify(LowerScreen::Counters,("parts"+std::to_string(i)).c_str());
        assert(state.parts==i && state.cubes==3);
    }
    g.assembling=false;
    g.location=World;
    for (unsigned i=0;i<g.story.nodeCount;++i) {
        unsigned links=0;
        for (unsigned j=0;j<g.story.nodeCount;++j)
            if (i!=j && ((j && g.story.nodes[j].parent==i) || (i && g.story.nodes[i].parent==j))) ++links;
        assert(links<=24);
    }
    // The map must change only the area to the right of the counters.
    verify(LowerScreen::Counters,"before-map");
    auto beforeMap=data;
    g.progress.hints|=1u<<WorldMap;
    verify(LowerScreen::Region,"region");
    constexpr unsigned columnEnd=1+86*240*3;
    assert(std::equal(beforeMap.begin(),beforeMap.begin()+columnEnd,data.begin()));
    assert(!std::equal(beforeMap.begin()+columnEnd,beforeMap.end(),data.begin()+columnEnd));
    for (unsigned i=0;i<LocationCount;++i) g.progress.visit(i);
    g.change();
    verify(LowerScreen::Region,"region-full");
    g.overlay=Overlay::Map;
    verify(LowerScreen::Legend,"legend");
    g.overlay=Overlay::Treasure;
    verify(LowerScreen::Paper,"reverse");
    g.mapSide=1;
    verify(LowerScreen::Paper,"paper");
    g.newGame();
    verify(LowerScreen::Blank,"blank");
    std::puts("OK: 320x240 counters, all eight parts, map unlock, region, legend, both paper faces");
}

void menus(const char* path) {
    Input start{};
    start.start=true;
    f.boot(path);
    for (auto s:{S::White,S::Polytron,S::Trapdoor,S::Trixel,S::SaveNotice}) {
        screen(s);
        for (int i=0;f.screen==s && i<300;++i) step();
    }
    screen(S::Fez);
    step({},110);
    tap(start);
    screen(S::Stars);
    step({},295);
    screen(S::Slots);
    {
        auto saved=f.store;
        for (auto& slot:f.store.slots) {
            slot.flags|=Save::Used;
            slot.bits=32*8;
            slot.anti=32;
            slot.seconds=359999;
        }
        screen(S::Slots);
        for (int row=0;row<3;++row) {
            auto ink=[row](int left,int right) {
                unsigned pixels=0;
                for (int y=70+44*row;y<=91+44*row;++y)
                    for (int x=left;x<right;++x) pixels+=ui[Canvas::offset(x,y)]!=0;
                return pixels;
            };
            assert(ink(31,127) && ink(137,151) && ink(157,184) && ink(192,206) &&
                   ink(212,240) && ink(256,366));
            assert(!ink(128,136) && !ink(152,156) && !ink(185,191) &&
                   !ink(207,211) && !ink(241,256));
        }
        f.store=saved;
        std::puts("OK: 3 occupied slots, gaps between Russian labels, gold, anti and elapsed time");
    }
    tap(down);
    tap(A);
    screen(S::Main);
    assert(f.slot==1 && f.choice==1 && !f.enabled(0));
    tap(down); tap(A);
    screen(S::Options);
    tap(A); screen(S::Controls); tap(B);
    tap(down); tap(A); screen(S::Settings);
    tap(A); assert(!f.store.stereo);
    assert(f.store.worldScale==4 && f.rows()==5 && f.store.largeText);
    tap(up);
    assert(f.choice==4);
    tap({1});
    screen(S::Settings);
    assert(!f.store.largeText && f.store.worldScale==Store::DefaultScale);
    tap(B);
    Store textSize{};
    textSize.load(path);
    assert(!textSize.largeText && !textSize.stereo);
    tap(A); tap(up); tap(A);
    assert(f.choice==4 && f.store.largeText);
    tap(down);
    assert(f.choice==0);
    // The title reads the selected save. Before a checkpoint the pause
    // menu must already see a newly acquired second pair of glasses.
    f.store.slots[0].history.global|=WorldHistory::Stereo;
    step();
    assert(f.rows()==5);
    f.slot=0;
    step();
    assert(f.rows()==6);
    tap(up);
    assert(f.choice==5);
    tap({1});
    screen(S::Settings);
    assert(f.store.anaglyph && !f.store.stereo);
    f.slot=1;
    f.choice=0;
    step();
    assert(f.rows()==5 && f.store.anaglyph);
    f.paused=true;
    g.history.global|=WorldHistory::Stereo;
    step();
    assert(f.rows()==6);
    tap(A);
    assert(f.store.stereo && !f.store.anaglyph);
    tap(up); tap(A);
    assert(f.store.anaglyph && f.store.stereo);
    tap({-1});
    assert(!f.store.anaglyph && f.store.stereo);
    tap(down); tap(A);
    f.paused=false;
    g.history.global&=~WorldHistory::Stereo;
    f.store.slots[0].history.global&=~WorldHistory::Stereo;
    step();
    assert(f.rows()==5 && !f.choice && !f.store.stereo);
    tap(down); tap(down);
    assert(f.choice==2 && f.store.frontDepth==5 && f.store.backDepth==10);
    for (unsigned i=0;i<6;++i) tap({-1});
    assert(!f.store.frontDepth && f.store.backDepth==10);
    tap(down);
    for (unsigned i=0;i<6;++i) tap({1});
    assert(!f.store.frontDepth && f.store.backDepth==10);
    for (unsigned i=0;i<6;++i) tap({-1});
    assert(!f.store.frontDepth && f.store.backDepth==4);
    tap(A);
    tap(up);
    for (unsigned i=0;i<5;++i) tap({1});
    assert(f.store.frontDepth==5 && f.store.backDepth==5 && !f.store.stereo);
    tap(up); tap(up);
    tap(down);
    for (unsigned i=0;i<4;++i) tap({-1});
    for (unsigned scale=Store::OriginalScale;scale<=Store::MaxScale;++scale) {
        assert(f.choice==1 && !f.store.stereo && f.store.worldScale==scale);
        screen(S::Settings);
        if (auto* dump=getenv("FEZ_LCD")) {
            std::ofstream out(std::string(dump)+"/scale-"+std::to_string(scale)+".raw",std::ios::binary);
            for (int x=0;x<400;++x) for (int y=239;y>=0;--y) {
                unsigned v=ui[Canvas::offset(x,y)];
                out.put(char(v>>8)); out.put(char(v>>16)); out.put(char(v>>24));
            }
            assert(out.good());
        }
        tap({1});
    }
    assert(f.store.worldScale==8);
    tap(A); assert(f.store.worldScale==Store::OriginalScale);
    tap(B);
    Store savedScale{};
    savedScale.load(path);
    assert(savedScale.worldScale==Store::OriginalScale);
    tap(A); tap(down);
    tap(A); assert(f.store.worldScale==4);
    tap({1}); tap(B);
    tap(down); tap(A); screen(S::Audio);
    tap({-1}); tap(down); tap({-1}); tap({-1});
    assert(f.store.sound==9 && f.store.music==8);
    tap(B); tap(B); tap(up); tap(A);
    screen(S::Flight);
    // New game has written its first slot. The red face rotates only
    // while visible and keeps its last angle for the next save.
    assert(fabsf(f.indicatorOpacity()-.17f)<.001f);
    step({},5);
    assert(f.indicatorOpacity()==1 && fabsf(f.saveAngle-18*Tick)<.001f);
    step({},29);
    assert(f.indicatorOpacity()==1);
    step({},2);
    assert(fabsf(f.indicatorOpacity()-.71f)<.001f);
    step({},5);
    assert(f.indicatorOpacity()==0);
    float stopped=f.saveAngle;
    step({},399);
    assert(stopped==f.saveAngle);
    screen(S::Flight);
    step({},4);
    screen(S::Zoom);
    assert(f.houseScale()<.006f);
    assert(f.loaded && !f.writeError && f.available());
    for (unsigned i=0;i<350;++i) {
        float old=f.houseScale();
        step();
        assert(f.houseScale()>old);
    }
    assert(f.houseScale()>.995f);
    step({},5);
    screen(S::Play);
    assert(g.location==House && g.playTime>0 && !g.fez);
    step({},160);
    tap(start); screen(S::Pause);
    assert(fabsf(f.indicatorOpacity()-.17f)<.001f && fabsf(f.saveAngle-stopped-3*Tick)<.001f);
    double time=g.sun.hour;
    Vec3 pos=p.pos;
    step({},70);
    assert(g.sun.hour==time && !memcmp(&pos,&p.pos,sizeof(pos)));
    tap(up); tap(A); screen(S::ConfirmReturn); tap(A);
    screen(S::Main);
    assert(f.choice==0 && f.available());
    tap(down); tap(A); screen(S::ConfirmNew); tap(B);
    tap(up); tap(A); screen(S::Play);
    assert(g.location==House && g.playTime>2);
    std::puts("OK: logos, FEZ, slot 2, save face rotation and fade, options, game, pause, confirm and continue");
}
void files(const char* path) {
    std::string root=path;
    std::ofstream(root+"/intro.v1",std::ios::binary)<<"2";
    Store a{};
    a.load(path);
    assert(a.slots[0].used() && a.slots[1].used() && !a.slots[2].used());
    assert(!a.stereo && a.sound==9 && a.music==8 && a.worldScale==5);
    // Older versions omit the size, and FSO1..3 also omit stereo depth.
    // Read their actual layouts even though the writer now uses FSO5.
    for (unsigned version=1;version<=4;++version) {
        uint32_t words[]={0,9,8,1,6,0};
        std::memcpy(words,"FSO1",4);
        reinterpret_cast<char*>(words)[3]=char('0'+version);
        if (version==4) words[3]|=(3u<<2)|(7u<<6);
        unsigned end=version==1 ? 4 : 5;
        words[end]=crc32(words,end*4);
        std::ofstream(root+"/settings.v1",std::ios::binary).write(
            reinterpret_cast<const char*>(words),(end+1)*4);
        Store old{};
        old.load(path);
        assert(old.sound==9 && old.music==8 && old.stereo && old.largeText);
        assert(old.worldScale==(version==1 ? 4u : 6u));
        assert(old.frontDepth==(version==4 ? 3u : 5u) && old.backDepth==(version==4 ? 7u : 10u));
    }
    a.worldScale=Store::DefaultScale;
    assert(a.settings());
    Store legacy{};
    legacy.load(path);
    assert(!legacy.stereo && legacy.sound==9 && legacy.music==8 && legacy.worldScale==4);
    assert(legacy.frontDepth==5 && legacy.backDepth==5 && legacy.largeText);
    for (unsigned scale=Store::OriginalScale;scale<=Store::MaxScale;++scale) {
        legacy.worldScale=scale;
        assert(legacy.settings());
        Store reread{};
        reread.load(path);
        assert(reread.worldScale==scale);
    }
    legacy.worldScale=Store::OriginalScale-1;
    assert(!legacy.settings());
    legacy.worldScale=8;
    assert(legacy.settings());
    Store chosen{};
    chosen.load(path);
    assert(chosen.worldScale==8 && chosen.stereo==legacy.stereo);
    for (bool native:{false,true}) {
        chosen.anaglyph=true;
        chosen.stereo=native;
        assert(chosen.settings());
        Store restored{};
        restored.load(path);
        assert(restored.anaglyph && restored.stereo==native && restored.worldScale==8);
        restored.anaglyph=false;
        assert(restored.settings());
        restored.load(path);
        assert(!restored.anaglyph && restored.stereo==native);
    }
    for (bool color:{false,true}) {
        chosen.anaglyph=color;
        chosen.frontDepth=0;
        chosen.backDepth=7;
        chosen.largeText=false;
        assert(chosen.settings());
        Store split{};
        split.load(path);
        assert(split.frontDepth==0 && split.backDepth==7 && split.anaglyph==color);
        assert(split.worldScale==8 && split.stereo==chosen.stereo);
        assert(!split.largeText);
        split.largeText=true;
        split.worldScale=Store::OriginalScale;
        assert(split.settings());
        Store enlarged{};
        enlarged.load(path);
        assert(enlarged.largeText && enlarged.frontDepth==0 && enlarged.backDepth==7 &&
               enlarged.anaglyph==color && enlarged.worldScale==Store::OriginalScale && enlarged.stereo==chosen.stereo);
        enlarged.largeText=false;
        assert(enlarged.settings());
        split.load(path);
        assert(!split.largeText);
        split.frontDepth=11;
        assert(!split.settings());
    }
    auto settings=root+"/settings.v1";
    std::fstream(settings,std::ios::binary|std::ios::in|std::ios::out).seekp(16).put(7);
    Store damaged{};
    damaged.load(path);
    assert(damaged.worldScale==4 && damaged.sound==10 && damaged.slots[1].used() &&
           damaged.largeText && damaged.frontDepth==5 && damaged.backDepth==10);
    f.store.worldScale=Store::DefaultScale;
    a.slots[0].restore(g);
    assert(g.fez && g.dotDone && g.location==House3D);
    g.location=World;
    g.reset();
    g.sun.hour=22.75;
    g.progress.collected[World]|=1;
    g.progress.visit(MaxLevels-1);
    g.recount();
    Save snap{};
    snap.capture(g);
    assert(a.write(2,snap));
    snap.hour=2.3f;
    assert(a.write(2,snap));
    Store b{};
    b.load(path);
    assert(b.sequence[2]==2 && b.slots[2].hour==snap.hour && !b.corrupt[2]);
    std::ofstream(root+"/slot3.b",std::ios::trunc|std::ios::binary)<<"F3S2";
    Store c{};
    c.load(path);
    assert(c.sequence[2]==1 && !c.corrupt[2]);
    c.slots[2].restore(g);
    assert(g.sun.hour==22.75 && g.location==World && g.fez && g.dotDone);
    assert(g.progress.collected[World]==1 && g.known(MaxLevels-1));
    std::fstream bad(root+"/slot3.a",std::ios::in|std::ios::out|std::ios::binary);
    bad.seekp(23); bad.put(char(0xaf)); bad.close();
    Store d{};
    d.load(path);
    assert(d.corrupt[2] && !d.slots[2].used() && !d.corrupt[1]);
    assert(d.write(0,Save{}));
    Store e{};
    e.load(path);
    assert(!e.slots[0].used() && e.slots[1].used());
    assert(std::ifstream(root+"/intro.v1").get()=='2');
    std::puts("OK: milestones, settings, slot isolation, time and progress, truncated writes and CRC");
}

void queuedSaves() {
    char dir[]="/tmp/fez-queue-XXXXXX";
    assert(mkdtemp(dir));
    f=Flow{};
    g.newGame();
    f.boot(dir);
    f.loaded=true;
    f.show(S::Play);
    f.startWriter();
    // The main thread hasn't collected the first write yet. The last of
    // the two newer states should replace the pending one.
    for (int i=1;i<=3;++i) {
        g.playTime=float(i);
        g.change();
        f.checkpoint(g);
        assert(f.saving && !f.store.sequence[0]);
    }
    f.pollWrites(true);
    assert(!f.saving && !f.writeError && f.store.sequence[0]==2);
    assert(f.saved==g.revision && f.store.slots[0].seconds==3);
    Input pause{};
    pause.start=true;
    step(pause);
    assert(f.screen==S::Pause && !f.saving);
    f.show(S::Play);
    f.paused=false;

    // Deny the next page, then ensure retry keeps the good one intact.
    auto a=std::string(dir)+"/slot1.a",b=std::string(dir)+"/slot1.b";
    assert(!std::remove(a.c_str()) && !mkdir(a.c_str(),0700));
    g.playTime=4;
    g.change();
    f.checkpoint(g,true);
    f.pollWrites(true);
    assert(f.writeError && f.store.sequence[0]==2 && f.store.slots[0].seconds==3);
    Store backup{};
    backup.load(dir);
    assert(backup.sequence[0]==2 && backup.slots[0].seconds==3);
    assert(!rmdir(a.c_str()));
    g.playTime=5;
    g.change();
    f.checkpoint(g,true);
    f.stopWriter();
    Store restored{};
    restored.load(dir);
    assert(!f.saving && !f.writeError && restored.sequence[0]==3 && restored.slots[0].seconds==5);
    assert(!std::remove(a.c_str()) && !std::remove(b.c_str()) && !rmdir(dir));
    std::puts("OK: queued checkpoints, duplicate pause, failed write, retry and shutdown");
}

void navigation() {
    f.active=false;
    g.resume(true);
    g.location=World;
    g.reset();
    assert(g.story.nodeCount==138);
    g.visit();
    g.pending=0;
    g.player.pose(Idle);
    Input map{},inv{},turn{},zoom{},look{},start{};
    map.map=true; inv.inventory=true; turn.turn=1; zoom.zoom=1; look.lookX=.8f; start.start=true;
    tap(map);
    assert(g.overlay==Overlay::None && !g.speech());
    g.progress.hints|=1u<<WorldMap;
    const auto position=p.pos;
    const auto side=g.room().side;
    const double hour=g.sun.hour;
    tap(map);
    assert(g.overlay==Overlay::Map && g.story.nodes[g.cursor].level==World);
    assert(!g.canRotate());
    for (int i=0;i<6;++i) {
        assert(g.speech() && g.speech()->group==MapHelp);
        tap(B);
    }
    assert(!g.speech() && g.overlay==Overlay::Map);
    const auto initial=g.nav;
    const auto first=g.cursor;
    TouchControls touch;
    Input drag{};
    touch.sample(drag,TouchControls::Map,true,100,100);
    touch.sample(drag,TouchControls::Map,true,102,101);
    assert(!drag.dragX && !drag.dragY);
    touch.sample(drag,TouchControls::Map,true,120,106);
    touch.sample(drag,TouchControls::Map,true,132,116);
    assert(drag.dragX==32 && drag.dragY==16);
    touch.sample(drag,TouchControls::Map,false,0,0);
    Input tapOnly{};
    touch.sample(tapOnly,TouchControls::Map,true,12,86);
    touch.sample(tapOnly,TouchControls::Map,false,0,0);
    assert(!tapOnly.dragX && !tapOnly.dragY && !tapOnly.view);
    for (int level=0;level<5;++level) for (int view=0;view<4;++view) {
        auto& n=g.nav;
        n=initial;
        n.time=1;
        n.level=level;
        n.zoom=n.radius();
        n.angle=n.target=float(view);
        n.tilt=.55f;
        const auto before=n;
        step(drag);
        assert(n.target>before.target && n.tilt>before.tilt);
        const auto goal=n.target,tilt=n.tilt;
        step({},48);
        assert(n.angle==goal && n.tilt==tilt);
        assert(!memcmp(&before.center,&n.center,sizeof(n.center)));
        // A right/left or up/down stroke must orbit exactly like the C Stick.
        for (int sign:{-1,1}) for (bool horizontal:{false,true}) {
            Input stroke{},stick{};
            if (horizontal) { stroke.dragX=3*sign; stick.lookX=float(sign); }
            else { stroke.dragY=-3*sign; stick.lookY=float(sign); }
            n=before;
            step(stick,10);
            auto reference=n;
            n=before;
            step(stroke,10);
            assert(n.target==reference.target && n.angle==reference.angle && n.tilt==reference.tilt);
            assert(!memcmp(&before.center,&n.center,sizeof(n.center)));
        }
        n=before;
        Input swipe{};
        swipe.dragY=239;
        step(swipe);
        assert(n.tilt==1.25f);
        swipe.dragY=-239;
        step(swipe);
        assert(n.tilt==-1.25f);
        n=before;
        step({1});
        assert(memcmp(&before.center,&n.center,sizeof(n.center)));
        assert(n.target==before.target && n.tilt==before.tilt);
    }
    std::puts("OK: touch matches C Stick orbit at 5 zooms and 4 angles, Circle Pad pans");
    g.nav=initial;
    g.cursor=first;
    g.mapSide=side;
    panel.inventory(ui,g);
    for (int y=0;y<240;++y) {
        for (int x=400;x<512;++x) assert(!ui[Canvas::offset(x,y)]);
        for (int x=160;x<240;++x) assert(!ui[Canvas::offset(x,y)]);
    }
    tap(start);
    assert(f.screen==Screen::Play && g.overlay==Overlay::Map);
    tap(turn);step({},40);
    assert(g.mapSide==((side+1)&3));
    for (int i=0;i<4;++i) tap(zoom);
    step({},54);
    assert(g.nav.level==4 && fabsf(g.nav.zoom-5)<.001f);
    zoom.zoom=-1;
    for (int i=0;i<7;++i) tap(zoom);
    step({},54);
    assert(g.nav.level==0 && fabsf(g.nav.zoom-80)<.001f);
    auto angle=g.nav.angle;
    step(look,25);
    assert(g.nav.angle>angle);
    tap(B); // An extra free frame after closing would advance the Sun.
    assert(g.overlay==Overlay::None);
    tap(map);
    assert(g.overlay==Overlay::Map && !g.speech());
    step(B);
    tap(inv);
    assert(g.overlay==Overlay::Inventory && g.mapSide==0);
    for (unsigned i=1;i<=4;++i) {
        tap(turn);step({},40);
        assert(g.mapSide==(i&3));
        panel.inventory(ui,g);
        if (i==1) {
            step({1},80);
            assert(g.cursor==2);
            step(down,80);
            assert(g.cursor==8);
            tap(A);
            assert(g.overlay==Overlay::Inventory);
        }
    }
    step(B);
    assert(g.overlay==Overlay::None && g.room().side==side && !g.turning());
    assert(!memcmp(&position,&p.pos,sizeof(position)));
    assert(fabs(g.sun.hour-hour-260*Tick/3600)<.00001);
    std::puts("OK: 138 MapTree nodes, first-use help, map camera, zoom limits, inventory and freeze");
}

void tome() {
    // All sixteen printed sides must be reachable, including the back
    // of the eighth leaf. The endpaper is a separate, ninth sheet.
    auto& n=g.nav;
    n={};
    n.face=2;
    n.paper=1;
    g.inventory.artifacts=1;
    g.inventory.artifactOrder[0]=Tome-NumberCube;
    g.overlay=Overlay::Treasure;
    Input use{},left{},right{};
    use.interact=true; left.turn=-1; right.turn=1;
    step(use);
    step({},51);
    assert(n.bookOpen && n.cover<1 && n.cover>.98f);
    step();
    assert(n.spread(0));
    tap(right);
    assert(n.spread(0));
    for (unsigned j=1;j<=9;++j) {
        step(left);
        step({},14);
        assert(n.pages[j-1]>.95f && !n.spread(j));
        step();
        assert(n.spread(j));
    }
    tap(left);
    assert(n.spread(9));
    for (int j=8;j>=0;--j) {
        step(right);
        step({},15);
        assert(n.spread(unsigned(j)));
    }
    for (int j=0;j<9;++j) tap(left);
    assert(n.pages[8]>0 && n.pages[8]<n.pages[7]);
    step({},16);
    assert(n.spread(9));
    step(B);
    step({},16);
    assert(!n.bookOpen && n.cover>0 && n.pages[8]==0 && n.pages[0]>0);
    step({},10);
    assert(!n.cover && !n.pages[0] && g.overlay==Overlay::Treasure);
    tap(B);
    assert(g.overlay==Overlay::Inventory);
    tap(B);
    assert(g.overlay==Overlay::None);
    std::puts("OK: tome endpaper, all 16 printed sides, overlapping turns and staggered close");
}

void heartCodes() {
    // Exercise the same inventory and directional input path as the hardware.
    // The full journey checks the other artifact order and both reboots.
    auto open=[](unsigned room, unsigned hearts) {
        f.active=false;
        g.resume(true);
        g.location=room;
        g.reset();
        g.inventory.hearts=hearts;
        g.inventory.artifacts=4;
        for (unsigned i=0;i<4;++i) g.inventory.artifactOrder[i]=i;
        g.overlay=Overlay::Inventory;
        g.nav={};
        g.nav.face=2;
    };
    auto inspect=[](unsigned kind) {
        assert(g.overlay==Overlay::Inventory);
        g.nav.selection[2]=kind-NumberCube;
        g.menuStep(A);
        assert(g.overlay==Overlay::Treasure);
        for (int i=0;i<20;++i) g.menuStep({});
    };
    auto leave=[] {
        g.menuStep(B);
        assert(g.overlay==Overlay::Inventory);
        for (int i=0;i<20;++i) g.menuStep({});
    };
    auto type=[](const char* text) {
        for (;*text;++text) {
            Input pad{};
            pad.code=*text=='L' ? 16 : *text=='R' ? 32 : 64;
            pad.turn=*text=='L' ? -1 : *text=='R' ? 1 : 0;
            g.menuStep(pad);
            g.menuStep({});
        }
    };
    constexpr auto letters="LRRLRLLL", digits="RRRLRRLL";
    for (unsigned n=0;n<3;++n) {
        open(AreaTempleOfLove,n);
        inspect(LetterCube); type(letters); leave();
        inspect(NumberCube); type(digits);
        assert(!g.nav.heartCodes && !(g.history.global&WorldHistory::HeartReboot));
    }
    open(House3D,3);
    inspect(NumberCube); type(digits);
    assert(!g.nav.heartCodes);
    open(AreaTempleOfLove,3);
    inspect(TriSkull); type(digits); type(letters); leave();
    inspect(LetterCube); type(digits); leave();
    inspect(NumberCube); type(letters); type("RRRL"); leave();
    inspect(NumberCube); type("RRLL"); type("RRRLARRLL");
    assert(!g.nav.heartCodes);
    type(digits);
    assert(g.nav.heartCodes==2 && g.heart.phase==Game::Heart::Waiting);
    leave();
    g.menuStep(B);
    assert(g.overlay==Overlay::None);
    Input bag{}; bag.inventory=true;
    for (int i=0;i<40;++i) g.menuStep({});
    g.menuStep(bag);
    assert(g.overlay==Overlay::Inventory && !g.nav.heartCodes);
    g.nav.face=2;
    inspect(NumberCube); type(digits); leave();
    inspect(LetterCube); type(letters);
    assert(g.heart.phase==Game::Heart::Closing && g.overlay==Overlay::Inventory);
    assert((g.history.global&WorldHistory::HeartReboot) && (g.progress.solved[g.location]&(1u<<30)));
    for (int i=0;i<20;++i) g.menuStep({});
    assert(g.overlay==Overlay::None && g.nav.closing>0);
    g.reset();
    assert(g.heart.phase==Game::Heart::Absent);
    g.overlay=Overlay::Inventory;
    g.nav.face=2;
    inspect(NumberCube); type(digits);
    assert(!g.nav.heartCodes);
    std::puts("OK: temple heart, all prerequisites, split codes, inventory reset and reverse order");
}

void camera() {
    f.active=false;
    g.resume(true);
    g.location=World;
    g.reset();
    assert(g.room().zoom()==3 && g.levels[Village].zoom()==4 && g.levels[House].zoom()==5);
    for (unsigned scale=4;scale<=8;++scale) {
        f.store.worldScale=scale;
        assert(g.zoom()*16/3==4*scale);
        for (auto act:{Act::Meeting,Act::Delivery,Act::DotTour,Act::DotPan}) {
            g.act=act;
            assert(g.zoom()==g.room().zoom());
        }
        g.act=Act::Free;
        auto screen=f.screen;
        f.screen=Screen::Flight;
        assert(g.zoom()==g.room().zoom());
        f.screen=screen;
        assert(g.zoom()*16/3==4*scale && f.store.worldScale==scale);
        const auto start=g.camera;
        const auto& world=g.room();
        const float u=world.across(g.player.pos);
        for (float direction:{-1.f,1.f}) {
            for (float offset:{23.f,25.f}) {
                g.camera=world.point(u-direction*offset/g.pixelsPerUnit(),start.y,world.depth(start));
                float before=world.across(g.camera);
                g.follow(Tick);
                float moved=direction*(world.across(g.camera)-before);
                assert(offset<24 ? moved==0 : moved>0);
            }
        }
        g.camera=start;
        for (const auto& r:g.levels) {
            if (r.outside()) assert(r.fieldZoom(scale)==.75f*scale && !r.fixed() && !r.pan());
            else assert(r.fieldZoom(scale)==r.fieldZoom());
        }
    }
    f.store.worldScale=Store::OriginalScale;
    assert(g.zoom()==3 && g.levels[Village].fieldZoom(Store::OriginalScale)==4);
    assert(g.levels[House].fieldZoom(Store::OriginalScale)==5);
    assert(g.levels[Nature].fieldZoom(Store::OriginalScale)==2);
    assert(g.levels[AreaPyramid].fieldZoom(Store::OriginalScale)==1);
    for (auto& r:g.levels) {
        assert(r.fieldZoom(Store::OriginalScale)==r.zoom());
        if (!(r.info.flags&8)) continue;
        unsigned previous=r.previousZoom;
        for (unsigned inherited:{2u,3u,4u}) {
            r.previousZoom=inherited;
            assert(r.fieldZoom(Store::OriginalScale)==inherited);
        }
        r.previousZoom=previous;
    }
    f.store.worldScale=Store::DefaultScale;
    assert(g.zoom()*16/3==16 && g.levels[Village].fieldZoom()==3 && g.levels[House].fieldZoom()==6);
    for (const auto& r:g.levels) {
        if (r.outside()) {
            assert(r.fieldZoom()==3);
            continue;
        }
        if (!r.info.portals) {
            assert(r.standalone() && r.fieldZoom()==r.zoom());
            continue;
        }
        float pixels=r.fieldZoom()*(16.f/3);
        assert(pixels==roundf(pixels) && r.fieldZoom()>r.zoom());
        assert(r.info.batches || r.info.walls);
        for (unsigned j=0;j<r.info.batches;++j) {
            const auto& box=r.batches[j];
            if (box.object!=Static) continue;
            assert((box.high.y-r.info.focus.y)*pixels<=119);
            assert((r.info.focus.y-box.low.y)*pixels<=119);
        }
        for (unsigned i=0;i<r.info.portals;++i) {
            const auto& d=r.doors[i];
            assert((r.info.focus.y-d.bottom)*pixels<120);
        }
    }
    TouchControls touch;
    using T=TouchControls;
    auto sample=[&](T::Mode mode,bool held,int x=0,int y=0) {
        Input input{};
        touch.sample(input,mode,held,x,y);
        assert(!input.move && !input.climb && !input.dragX && !input.dragY);
        return input;
    };
    for (int sign:{-1,1}) for (bool horizontal:{false,true}) {
        auto press=sample(T::Look,true,120,90);
        assert(!press.view && !press.lookX && !press.lookY);
        int dx=horizontal ? sign : 0, dy=horizontal ? 0 : sign;
        auto half=sample(T::Look,true,120+dx*28,90-dy*28);
        assert(fabsf(half.lookX-dx*23.f/47)<.001f && fabsf(half.lookY-dy*23.f/47)<.001f);
        for (int i=0;i<30;++i) {
            auto hold=sample(T::Look,true,120+dx*75,90-dy*75);
            assert(!hold.view && fabsf(hold.lookX-dx)<.001f && fabsf(hold.lookY-dy)<.001f);
        }
        auto back=sample(T::Look,true,120,90);
        assert(!back.lookX && !back.lookY && !sample(T::Look,false).view);
    }
    for (auto mode:{T::Map,T::Off}) {
        sample(mode,true,10,20);
        auto held=sample(T::Look,true,140,104);
        assert(!held.lookX && !held.lookY && !sample(T::Look,false).view);
        sample(T::Look,true,10,20);
        sample(mode,true,10,20);
        assert(!sample(T::Look,false).view);
    }
    sample(T::Look,true,10,200);
    auto diagonal=sample(T::Look,true,270,5);
    assert(fabsf(diagonal.lookX-.8f)<.001f && fabsf(diagonal.lookY-.6f)<.001f);
    Input physical{};
    physical.lookY=-1;
    touch.sample(physical,T::Look,true,270,5);
    assert(!physical.lookX && physical.lookY==-1 && !sample(T::Look,false).view);
    std::puts("OK: touch look, both axes, sustained hold, diagonal limit, C Stick priority, overlay changes");
    float x0=g.camera.x;
    step(sample(T::Look,true,100,100));
    const auto atRest=p.pos;
    for (int i=0;i<80;i++) step(sample(T::Look,true,152,100));
    assert(g.looking && !g.sight.active && g.camera.x>x0);
    Vec3 touchEnd=g.camera;
    assert(!memcmp(&atRest,&p.pos,sizeof(atRest)));
    step(sample(T::Look,false));
    g.reset();
    Input look{};
    look.lookX=1;
    step(look,80);
    Vec3 end=g.camera;
    assert(fabsf(end.x-touchEnd.x)<.001f && fabsf(end.y-touchEnd.y)<.001f);
    const float limit=.4f*400/(g.zoom()*(16.f/3));
    assert(g.looking && end.x>x0+limit*.9f && end.x<=x0+limit+.001f);
    step({},400);
    assert(!memcmp(&g.camera,&end,sizeof(end)));
    step({1},102);
    step({},140);
    assert(!g.looking && fabsf(p.pos.x-g.camera.x)<1.55f);
    g.reset();
    look.lookX=-.68f;
    step(look,60);
    step({},30);
    assert(g.looking);
    step({1},50);
    step({},190);
    assert(!g.looking && fabsf(p.pos.x-g.camera.x)<1.55f);
    g.reset();
    step(look,48);
    Input press{}; press.clampLook=true;
    step(press);
    assert(!g.looking);
    g.location=House;
    g.reset();
    auto center=g.camera;
    step(look,120);
    assert(!g.looking && !memcmp(&g.camera,&center,sizeof(center)));
    Sun sun;
    sun.hour=0;
    assert(sun.night()==1 && sun.dawn()==0);
    sun.hour=4;
    assert(sun.night()==0 && sun.dawn()==1);
    sun.hour=20;
    assert(sun.night()==0 && sun.dusk()==1);
    sun.hour=12;
    sun.advance(86400.f/260);
    assert(fabs(sun.hour-12)<.00001);
    std::puts("OK: sticky look at rest, approach / opposite edge, clamp, constrained room, 24-hour wrap");
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    char path[]="/tmp/fez-test-XXXXXX";
    assert(mkdtemp(path));
    load(argv[1]);
    frameGaps();
    uint32_t left[6]{},right[6]{};
    auto* rgb=reinterpret_cast<unsigned char*>(left);
    auto* cyan=reinterpret_cast<unsigned char*>(right);
    for (unsigned i=0;i<sizeof(left);++i) { rgb[i]=i; cyan[i]=255-i; }
    combineEyes(left,right,2);
    for (unsigned i=0;i<sizeof(left);++i) assert(rgb[i]==(i%3==2 ? i : 255-i));
    splashes();
    lower(argv[1]);
    menus(path);
    files(path);
    navigation();
    tome();
    camera();
    heartCodes();
    queuedSaves();
    for (auto name:{"intro.v1","slot1.a","slot2.a","slot2.b","slot3.a","slot3.b","settings.v1"})
        std::remove((std::string(path)+"/"+name).c_str());
    assert(!rmdir(path));
}
