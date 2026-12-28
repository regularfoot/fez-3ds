#include "world_fixture.hpp"

namespace {
using F=Finale;
Input mash() {
    Input in{};
    in.turn=1; in.jump=in.interact=in.map=in.start=true; in.climb=1; in.move=1;
    return in;
}
void extraControls() {
    g.newGame();
    begin(World);
    auto& p=g.player;
    auto& s=g.sight;
    Input view{};
    view.view=true;
    assert(!g.sightStep(view,Tick) && !s.active);
    g.history.global|=WorldHistory::FirstPerson;
    p.grounded=false;
    assert(!g.sightStep(view,Tick));
    p.grounded=true;
    p.carrying=1;
    assert(!g.sightStep(view,Tick));
    p.carrying=0;
    for (unsigned exit=0;exit<5;++exit) {
        auto eye=g.camera;
        assert(g.sightStep(view,Tick) && s.active && !g.canRotate());
        for (int i=1;i<27;++i) {
            float prev=s.blend;
            assert(g.sightStep({},Tick) && s.blend>=prev);
        }
        assert(s.blend>.9999f);
        Input pan{};
        pan.move=pan.climb=1;
        for (int i=0;i<33;++i) g.sightStep(pan,Tick);
        assert(s.yaw<0 && s.pitch<-.6f && sinf(s.pitch)>=-.6251f);
        pan.lookY=-1;
        for (int i=0;i<50;++i) g.sightStep(pan,Tick);
        assert(s.pitch>.6f && sinf(s.pitch)<=.7001f);
        Input done{};
        done.view=exit==0; done.start=exit==1; done.map=exit==2;
        done.jump=exit==3; done.back=exit==4;
        assert(g.sightStep(done,Tick) && s.returning);
        for (int i=1;i<27;++i) g.sightStep({},Tick);
        assert(!s.active && g.canRotate() && g.camera.x==eye.x &&
               g.camera.y==eye.y && g.camera.z==eye.z);
    }
    begin(House);
    assert(!g.sightStep(view,Tick));
    constexpr uint8_t flight[]={1,1,1,1,64};
    for (unsigned ending:{0u,unsigned(WorldHistory::Finished32),unsigned(WorldHistory::Finished64)}) {
        g.newGame();
        g.history.global=ending;
        begin(Village);
        for (auto c:flight) g.checkSecret(c);
        assert(!p.jetpack);
        begin(World);
        for (auto c:flight) g.checkSecret(c);
        assert(p.jetpack==bool(ending));
        if (!ending) continue;
        // A clear patch at the upper boundary avoids the village roofs.
        p.pos={34.5f,150,30.5f};
        p.grounded=false;
        p.departure=p.pos.y;
        Input hold{};
        hold.jumpHeld=true;
        for (int i=0;i<60;++i) {
            p.tick(g.room(),hold,Tick);
            assert(p.jetpack && !p.freeFall && !p.grounded && p.clip==Jump &&
                   p.frameIndex>=1 && p.frameIndex<=4);
        }
        assert(p.pos.y>155 && p.vertical>11);
        float last=p.departure;
        for (int i=0;i<10;++i) p.tick(g.room(),{},Tick);
        assert(p.departure==last && p.vertical<9);
        p.reset(g.room());
        p.jetpack=true;
        p.grounded=false;
        p.pos.y+=.125f;
        p.departure=p.pos.y;
        for (int i=0;i<30 && !p.grounded;++i) p.tick(g.room(),{},Tick);
        assert(p.grounded && !p.jetpack);
    }
    std::puts("OK: first-person locks, camera range, five exit buttons, flight after each ending and landing");
}

void framing() {
    for (unsigned level=0;level<LocationCount;++level) {
        if (!g.levels[level].info.portals || level==AreaStargate ||
            level==AreaVillageville3DEnd32 || level==AreaVillageville3DEnd64) continue;
        for (unsigned entry=0;entry<g.levels[level].info.portals;++entry) {
            g.newGame();
            begin(level,entry);
            const auto& r=g.room();
            const auto start=g.camera;
            for (unsigned scale=Store::OriginalScale;scale<=Store::MaxScale;++scale) {
                g.flow.store.worldScale=scale;
                g.camera=start;
                float pixels=g.pixelsPerUnit();
                if (scale==Store::OriginalScale) assert(fabsf(pixels-r.zoom()*(16.f/3))<.001f);
                else if (r.outside()) assert(pixels==4*scale);
                for (int k=0;k<90;++k) g.follow(Tick);
                assert(fabsf(r.across(g.player.pos)-r.across(g.camera))*pixels<=193);
                assert(fabsf(g.player.pos.y+.5f-g.camera.y)*pixels<=112);
                g.act=Act::DotSpiral;
                assert(g.zoom()==r.zoom());
                g.act=Act::Free;
            }
        }
    }
    g.flow.store.worldScale=Store::DefaultScale;
}

void gate() {
    g.newGame();
    begin(AreaStargate);
    unsigned rings[4]{},count=0;
    for (unsigned i=0;i<g.room().bodyCount;++i) {
        const auto& b=g.room().bodies[i];
        if (b.actor==StargateRing) { assert(b.flags<4); rings[b.flags]=i; ++count; }
    }
    assert(count==4);
    for (unsigned i=0;i<2;++i) assert(!g.open(i));
    for (int i=0;i<2161;++i) {
        g.tick({});
        if (i<469) assert(g.ending.angle==0);
    }
    assert(g.ending.stage==F::Rings && !g.falls);
    assert(g.ending.rays>0 && g.ending.white>.8f);
    const auto* poses=g.machines.poses;
    assert(poses[rings[0]].angle.x>0 && poses[rings[0]].angle.x==-poses[rings[2]].angle.x);
    assert(poses[rings[1]].angle.y>0 && poses[rings[1]].angle.y==-poses[rings[3]].angle.y);
    g.tick({}); g.tick({});
    assert(g.ending.stage==F::Portal && g.open(0) && g.open(1));
    for (auto k:rings) assert(poses[k].hidden);
    assert(g.ending.white>.99f && !g.ending.rays);
    Save s{}; s.capture(g); s.restore(g);
    assert(g.open(0) && g.open(1) && !g.ending.white);
    for (auto k:rings) assert(poses[k].hidden);
    begin(AreaOctoheahedron);
    for (int i=0;i<400;++i) g.tick(mash());
    assert(!g.falls && g.camera.x==39.375f && g.camera.y==49.3125f);
    std::puts("OK: 4 counter-rotating rings, two locked exits through 36.75 s, one-shot gate and restore");
}

void ledger(bool full) {
    g.newGame();
    for (unsigned l=0;l<LocationCount;++l) {
        auto& r=g.levels[l];
        for (unsigned j=0;j<r.info.items;++j) {
            auto a=r.items[j].actor();
            if (a==WholeCube || a==GoldBit || (full && a==AntiCube))
                g.progress.collected[l]|=1u<<j;
        }
    }
    if (full) g.history.global|=WorldHistory::Achievement;
    g.recount();
    assert(g.doorCubes()==(full ? 64 : 32));
}
void ending(bool full) {
    ledger(full);
    g.flow.active=g.flow.loaded=true;
    begin(AreaPyramid);
    g.history.flags[AreaStargate]|=F::GateFlag;
    g.flow.checkpoint(g,true);
    unsigned saves=g.flow.shownSave;
    auto& e=g.ending;
    assert(e.stage==F::Summit && e.body>=0);
    auto& body=g.machines.poses[e.body];
    g.room().side=0;
    g.player.pos={25,168-Player::Height*.5f,23};
    body.angle.y=.3f;
    g.tick({});
    assert(e.stage==F::Summit);
    body.angle.y=.2f;
    const auto approach=g.camera;
    g.tick({});
    assert(g.act!=Act::DotSpiral && g.camera.y==approach.y);
    assert(e.stage==F::Capture && !g.canRotate());
    auto control=mash();
    unsigned stages=0,steps=0;
    bool sawWhite=false,sawBoot=false;
    while (g.flow.screen==Screen::Play && steps++<4500) {
        stages|=1u<<e.stage;
        if (g.act==Act::Restart) {
            assert(!full && g.location==AreaHexRebuild && g.room().info.clips<=Boot);
            const auto& room=g.displayRoom();
            assert(room.info.location==Village && room.info.clips>Boot);
            const auto& image=room.frame(Boot,0);
            assert(image.w==512 && image.h==360 && image.x+512<=room.info.atlas &&
                   image.y+360<=room.info.atlas);
            sawBoot|=g.actTime>4;
        } else {
            assert(&g.displayRoom()==&g.room());
        }
        if (e.stage==F::Capture && e.time>5) sawWhite|=e.glare>80;
        if (e.stage==F::Fill && e.time>10.1f) {
            assert(e.lit==g.doorCubes());
            for (unsigned i=0;i<64;++i) assert(e.colors[i]==(i<e.lit ? 0xffffffffu : 0));
        }
        g.tick(control);
        g.flow.checkpoint(g);
        assert(!g.falls && g.overlay==Overlay::None && g.flow.shownSave==saves);
    }
    assert(steps<4500 && sawWhite && sawBoot==!full && &g.displayRoom()==&g.room());
    for (unsigned i=F::Capture;i<=F::Second;++i) assert(stages&(1u<<i));
    assert(bool(stages&(1u<<F::Shine))==full && bool(stages&(1u<<F::Crash))!=full);
    assert(g.endingHouse() && g.flow.screen==Screen::Polytron && g.flow.glitch()!=full);
    assert(g.location==(full ? AreaGomezHouseEnd64 : AreaGomezHouseEnd32));
    Input a{}; a.jump=true;
    for (unsigned i=0;i<2200 && g.flow.screen!=Screen::Play;++i) g.tick(a);
    assert(g.flow.screen==Screen::Play);
    // Walk from bed to the correct exit rather than setting a doorway pose.
    auto& r=g.room();
    for (unsigned i=0;i<600 && g.phase==Playing;++i) {
        Input walk{};
        float offset=r.doors[0].center()-r.across(g.player.pos);
        if (fabsf(offset)>.08f) walk.move=offset>0 ? 1 : -1;
        if (g.player.atDoor(r)) walk.climb=1;
        g.tick(walk);
    }
    assert(g.phase!=Playing);
    for (unsigned i=0;i<400 && g.phase!=Playing;++i) g.tick({});
    assert(g.endingVillage() && e.stage==F::LastVillage && e.full==full);
    assert(e.villageFade()==1);
    float village=1;
    unsigned films=0,ticks=0;
    while (g.flow.screen==Screen::Play && ticks++<20000) {
        assert(e.villageFade()>=0 && e.villageFade()<=village);
        village=e.villageFade();
        if (e.film!=F::Wait || e.time>=.9375f) assert(village==0);
        films|=1u<<e.film;
        assert(std::isfinite(g.zoom()) && g.zoom()>0);
        g.tick(control);
        assert(!g.falls);
    }
    assert(g.flow.screen==Screen::Credits && g.flow.plus());
    assert(g.flow.shownSave==saves+1 && g.flow.store.slots[0].location==House3D);
    for (unsigned i=F::Pixelizer;i<=F::SwitchOff;++i) assert(bool(films&(1u<<i))==(full==(i>=F::ZoomOut)));
    g.tick(a);
    assert(g.flow.screen==Screen::Main && g.flow.rows()==6 && g.flow.choice==2 && !g.flow.enabled(0));
    g.tick(a);
    assert(g.flow.screen==Screen::Flight && !g.flow.plus() && !g.fez && g.location==House);
    assert(g.doorCubes()==(full ? 64 : 32) && (g.history.global&WorldHistory::Plus));
    assert(g.history.global&(full ? WorldHistory::Finished64 : WorldHistory::Finished32));
    assert(g.history.flags[AreaStargate]&F::GateFlag);
    assert(g.player.clip==Wakeup && !g.room().bare(Wakeup));
    for (unsigned j=0;j<g.room().count(Wakeup);++j) {
        const auto& cel=g.room().cel(Wakeup,j);
        assert(&cel==&gomez.cel(false,Wakeup,j));
        bool red=false;
        for (int k=0;k<cel.frame.w*cel.frame.h;++k) {
            uint32_t color=gomez.palette[gomez.pixels[cel.offset+k]];
            red|=(color&255) && (color>>24)>((color>>16)&255)+40;
        }
        assert(red);
    }
    Save restart{};
    restart.capture(g);
    g.newGame();
    assert(g.room().bare(Wakeup) && g.room().bare(Idle));
    restart.restore(g);
    assert(!g.fez && !g.room().bare(Wakeup) && !g.room().bare(Idle));
    for (unsigned scene:{Village,School2D,Kitchen2D,Elders}) {
        g.location=scene;
        g.reset();
        assert(!g.room().bare(EnterDoor) && !g.room().bare(ExitDoor) && !g.room().bare(Walk));
    }
    assert(&g.room().cel(Floating,0)==&gomez.cel(false,AirPanic,0));
    std::printf("OK: %u-cube ledger, pyramid capture, %u reconstruction+reboot ticks, bed to exit, "
                "%u cinematic states / %u ticks, credits, NG+ with ledger intact\n",
                g.doorCubes(),steps,__builtin_popcount(films),ticks);
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    load(argv[1]);
    extraControls();
    framing();
    gate();
    ending(false);
    ending(true);
}
