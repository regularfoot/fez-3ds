#include "room.hpp"
#include "panel.hpp"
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
    assert(g.linked());
    g.reset();
}

void lower(const char* path) {
    std::vector<uint16_t> atlas(1024*1024);
    std::ifstream src(std::string(path)+"/navigation.bin",std::ios::binary);
    src.seekg(-std::streamoff(atlas.size()*2),std::ios::end);
    src.read(reinterpret_cast<char*>(atlas.data()),atlas.size()*2);
    assert(src.good());
    std::vector<uint8_t> data(320*240*3+2,91);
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
    g.progress.hints|=1u<<WorldMap;
    verify(LowerScreen::Region,"region");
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
    tap(A); assert(!f.store.stereo); tap(B);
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
    assert(!a.stereo && a.sound==9 && a.music==8);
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

void camera() {
    f.active=false;
    g.resume(true);
    g.location=World;
    g.reset();
    assert(g.room().zoom()==3 && g.levels[Village].zoom()==4 && g.levels[House].zoom()==5);
    assert(g.zoom()*16/3==24 && g.levels[Village].fieldZoom()==4.5f && g.levels[House].fieldZoom()==6);
    for (const auto& r:g.levels) {
        if (r.outside()) {
            assert(r.fieldZoom()==(!r.fixed() && !r.pan() ? 4.5f : float(r.zoom())));
            continue;
        }
        float pixels=r.fieldZoom()*(16.f/3);
        assert(pixels==roundf(pixels) && r.fieldZoom()>r.zoom());
        const auto& box=r.batches[0];
        assert((box.high.y-r.info.focus.y)*pixels<=119);
        assert((r.info.focus.y-box.low.y)*pixels<=119);
        for (unsigned i=0;i<r.info.portals;++i) {
            const auto& d=r.doors[i];
            assert((r.info.focus.y-d.bottom)*pixels<120);
        }
    }
    float x0=g.camera.x;
    Input look{};
    look.lookX=1;
    step(look,80);
    Vec3 end=g.camera;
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
    lower(argv[1]);
    menus(path);
    files(path);
    navigation();
    camera();
    for (auto name:{"intro.v1","slot1.a","slot2.a","slot2.b","slot3.a","slot3.b","settings.v1"})
        std::remove((std::string(path)+"/"+name).c_str());
    assert(!rmdir(path));
}
