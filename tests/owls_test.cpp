#include "world_fixture.hpp"

namespace {
using namespace fez;
unsigned findOwl() {
    auto& r=g.room();
    for (unsigned j=0;j<r.info.sprites;++j)
        if (r.sprites[j].owl()) return j;
    std::abort();
}

void conversation(unsigned level,unsigned count) {
    Input b{};
    b.back=true;
    begin(level);
    auto& r=g.room();
    auto j=findOwl();
    auto& s=r.sprites[j];
    auto& o=g.owls[0];
    g.camera=g.player.pos=s.pos;
    g.camera.y+=1;
    g.player.grounded=true;
    g.sun.hour=12;
    g.updateOwls(Tick);
    assert(!g.npcOpacity(j) && g.interaction()!=300+16*level+s.npc());
    g.sun.hour=21;
    g.updateOwls(Tick);
    assert(g.npcOpacity(j) && o.phase==Game::OwlState::FlyingIn && o.pos.y>s.pos.y);
    float y=o.pos.y;
    for (int k=0;k<700 && o.phase==Game::OwlState::FlyingIn;++k) {
        g.updateOwls(Tick);
        assert(o.pos.y<=y);
        y=o.pos.y;
    }
    assert(o.phase==Game::OwlState::Landing);
    for (int k=0;k<200 && o.phase==Game::OwlState::Landing;++k) g.updateOwls(Tick);
    assert(o.phase==Game::OwlState::Perched);
    int speaker=-1;
    assert(g.interaction(&speaker)==300+16*level+s.npc() && speaker==int(j));
    assert(g.storyStep(b,Tick));
    assert(g.speech() && g.speaker==int(j) && !g.speech()->zu());
    assert(g.pose(j).clip==s.talk);
    unsigned lines=0;
    while (g.speech()) {
        assert(g.owlCount()==count-1);
        assert(++lines<8);
        assert(g.storyStep(b,Tick));
    }
    assert(lines>=2 && o.phase==Game::OwlState::Departing && g.owlCount()==count);
    for (int k=0;k<700 && g.npcOpacity(j);++k) g.updateOwls(Tick);
    assert(!g.npcOpacity(j));
    begin(level);
    g.sun.hour=22;
    g.updateOwls(Tick);
    assert(!g.npcOpacity(j));
}

void roost(unsigned count) {
    begin(AreaOwl);
    int gate=g.room().entrance(2);
    assert(gate>=0 && !g.enabled(gate));
    g.sun.hour=12;
    g.camera={18,22,14};
    for (int k=0;k<700 && g.roostCount<count;++k) g.updateOwls(Tick);
    assert(g.roostCount==count);
    if (count<4) {
        assert(!g.enabled(gate) && !g.useDoor(gate));
    } else {
        assert(!g.open(gate) && g.machines.shake>4 && g.effect==Reward::Secret);
        for (int k=0;k<260;++k) g.moveEnvironment(Tick);
        assert(g.room().offsets[1]==2 && g.open(gate));
        Save save{};
        save.capture(g);
        g.newGame();
        save.restore(g);
        assert(g.owlCount()==4 && g.open(gate) && g.room().offsets[1]==2 && g.roostCount==4);
        g.player.pos=g.room().doorway(gate);
        g.player.grounded=true;
        g.lockDoor=false;
        Input up{};
        up.climb=1;
        g.simulate(up,Tick);
        for (int j=0;j<300 && g.phase!=Playing;++j) g.simulate({},Tick);
        assert(g.location==AreaBigOwl && g.phase==Playing);
    }
}

void languages() {
    unsigned zu=0,ghost=0;
    for (unsigned level=0;level<LocationCount;++level) {
        begin(level);
        auto& r=g.room();
        for (unsigned j=0;j<r.info.sprites;++j) {
            const auto& s=r.sprites[j];
            if (s.type!=Npc) continue;
            if (s.zu()) {
                int page=g.story.find(0x4000+64*level+s.npc());
                assert(page>=0 && g.story.pages[page].zu() && !g.story.pages[page].below());
                ++zu;
            }
            if (s.ghost()) {
                g.player.pos=g.pose(j).pos;
                g.player.grounded=true;
                g.player.background=false;
                int actor=-1;
                assert(g.interaction(&actor)==300+16*level+s.npc() && actor==int(j));
                g.talk(300+16*level+s.npc(),j);
                assert(g.speech() && !g.speech()->zu());
                for (int k=0;k<55;++k) g.updateOwls(Tick);
                assert(g.npcOpacity(j)==.5f);
                g.enter(Act::Free);
                for (int k=0;k<55;++k) g.updateOwls(Tick);
                assert(g.npcOpacity(j)==0);
                ++ghost;
            }
        }
    }
    assert(zu==33 && ghost==4);
    std::printf("OK: %u Zu speakers keep their glyphs, %u ghosts appear in conversation\n",zu,ghost);
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    load(argv[1]);
    g.newGame();
    unsigned count=0;
    for (auto scene:{Waterfall,AreaVisitor,AreaPivotOne,AreaTree}) {
        conversation(scene,++count);
        roost(count);
    }
    std::puts("OK: four nocturnal owls, complete dialogue, flight, landing, statue, reload and passage");
    languages();
}
