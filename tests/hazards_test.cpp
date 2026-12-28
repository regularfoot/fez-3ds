#include "world_fixture.hpp"
#include "audio.hpp"
#include <cstring>
#include <vector>

namespace {
using namespace fez;
int id(unsigned kind) {
    for (unsigned i=0;i<g.room().bodyCount;++i)
        if (g.room().bodies[i].actor==kind) return int(i);
    std::abort();
}
void wait(int n) { while (n--) g.mechanismStep({},Tick); }
void land(unsigned i) {
    auto& r=g.room();
    for (const auto& p:r.supports()) {
        if (p.solid() && p.shape() && r.shapes[p.shape()-1].body==i) {
            g.player.pos=r.point((p.lo+p.hi)/2,p.y,p.depth);
            g.player.grounded=true;
            assert(g.standingOn()==int(i));
            return;
        }
    }
    std::abort();
}
void weather() {
    using Sound=audio::Sound;
    unsigned rainy=0,roofs=0,bolts=0;
    for (unsigned l=0;l<LocationCount;++l) {
        const auto& r=g.levels[l];
        assert(r.rainy()==(r.roofCount!=0));
        if (!r.rainy()) continue;
        begin(l);
        ++rainy;
        roofs+=r.roofCount;
        for (unsigned j=0;j<r.roofCount;++j) {
            const auto& roof=r.roofs[j];
            const Vec3 center=roof.contact();
            for (float x:{0.f,.5f,1.f}) for (float z:{0.f,.5f,1.f}) {
                const Vec3 p=roof.contact(x,z);
                assert(p.x==center.x+.5f*x*(roof.w/16.f) && p.y==center.y);
                assert(p.z==center.z+.5f*z*(roof.d/16.f));
            }
        }
        // A turned, partial tile must not use the wider axis for both.
        RainRoof strip{-12,33,64,3,16};
        assert(strip.contact(1,1).x==-9/32.f && strip.contact(1,1).z==2.5f);
        unsigned rumble=0,distant=0,thunder=0,bright=0,streak=0;
        float pan=0;
        unsigned seed=g.machines.seed;
        for (int i=0;i<960;++i) {
            unsigned before=g.soundSequence;
            g.rainStep(Tick);
            const auto& w=g.rain;
            assert(g.machines.seed==seed);
            if (i>=36) assert(w.count>=360 && w.count<=370);
            assert(w.splashes<=w.Splashes);
            for (unsigned j=0;j<w.count;++j) {
                const auto& p=w.drops[j];
                assert(p.length>=3 && p.length<=6 && p.alpha>=8 && p.alpha<=56);
                assert(p.age>=0 && p.age<.6f);
            }
            for (unsigned j=0;j<w.splashes;++j) {
                const auto& p=w.spray[j];
                assert(p.alpha>=64 && p.alpha<=128 && p.age>=0 && p.age<.275f);
            }
            assert(w.bolt>=0 && w.bolt<=1);
            if (w.bolt>0) ++bolts;
            if (g.machines.lightning>.99f) ++bright;
            if (w.splashes) ++streak;
            while (before<g.soundSequence) {
                auto e=g.sounds[before++%g.CueCapacity];
                if (e.id==Sound::ThunderRumble) { ++rumble; pan=e.pan; }
                else if (e.id>=Sound::Thunder1 && e.id<=Sound::Thunder4) {
                    assert(e.pan==pan && rumble==thunder+1);
                    ++thunder;
                } else {
                    assert(e.id>=Sound::ThunderDistant1 && e.id<=Sound::ThunderDistant3);
                    assert(e.gain>=.75f && e.gain<=1);
                    ++distant;
                }
            }
        }
        assert(streak);
        if (l==IndustrialCity) assert(!rumble && !distant && !thunder && !bright);
        else assert(rumble>=2 && thunder>=2 && distant>=2 && bright>=20);
    }
    assert(rainy==12 && roofs>3000 && bolts>250);
    std::printf("OK: rain in %u levels, %u exposed tops, %u bolt ticks, no thunder in industrial city\n",
                rainy,roofs,bolts);
}
void platforms() {
    g.newGame();
    begin(AreaTree);
    unsigned index=id(Spring);
    land(index);
    wait(1);
    assert(!g.player.grounded && fabsf(g.player.vertical*Tick-.32f)<.001f);
    begin(AreaTreeCrumble);
    index=id(Crumbler);
    land(index);
    auto& m=g.machines.poses[index];
    wait(28);
    assert(!m.disabled);
    wait(4);
    assert(m.hidden && m.disabled && !g.player.grounded);
    wait(120);
    assert(m.disabled && !m.hidden && m.glitch>=0);
    wait(138);
    assert(!m.disabled && !m.hidden && m.glitch<0);
    std::puts("OK: spring launch and warning, collapse, rebuild of crumblers");
}
void explosives() {
    g.newGame();
    begin(Waterfall);
    auto& r=g.room();
    auto& a=g.machines;
    int slot=id(Bomb);
    Vec3 p=r.bodies[slot].pos;
    g.player.pos=r.point(r.across(p)-1,p.y-.5f,r.depth(p));
    Input grab{};
    grab.interact=true;
    g.tick(grab);
    assert(g.player.clip==Lift && g.player.carrying==1);
    for (int n=0;n<100 && a.hand.phase!=Handling::Holding;++n) g.tick({});
    assert(a.hand.phase==Handling::Holding);
    grab.move=1;
    g.tick(grab);
    assert(g.player.clip==Throw);
    for (int n=0;n<25 && g.player.carrying;++n) g.tick({});
    assert(!g.player.carrying && !a.poses[slot].disabled && a.poses[slot].velocity.y>0);

    // Check an explosion at an exposed two-block cracked wall.
    begin(Waterfall);
    r.side=0;
    auto& bomb=a.poses[slot];
    unsigned wall=id(Breakable);
    auto target=r.bodies[wall].pos;
    bomb.place(r.bodies[slot],{target.x+1,target.y,target.z});
    g.syncBodies();
    g.detonate(slot);
    assert(a.poses[wall].fuse<0); // occluded from the front
    begin(Waterfall);
    r.side=1;
    bomb.place(r.bodies[slot],{target.x,target.y,target.z+1});
    bomb.fuse=0;
    g.syncBodies();
    for (unsigned j=0;j<350;++j) g.hazardStep(Tick,-1);
    assert(!bomb.hidden && bomb.fuse>5);
    for (unsigned j=0;j<6;++j) g.hazardStep(Tick,-1);
    assert(bomb.hidden && bomb.disabled && bomb.blast>=0);
    assert(a.poses[wall].fuse>=5.75f);
    wait(32);
    assert(a.poses[wall].disabled && g.history.destroyed[Waterfall]);
    wait(240);
    assert(!bomb.disabled && !bomb.hidden && bomb.fuse<0);
    begin(Waterfall);
    assert(a.poses[wall].disabled && a.poses[wall].hidden);
    begin(AreaMineA);
    auto& mine=g.room();
    mine.side=0;
    auto plane=mine.supports();
    assert(plane.floorAt(22.5f,47.99f,30.5f,48.f));
    assert(!plane.floorAt(22.5f,49.99f,26.5f,50.f));
    auto falling=g.player;
    falling.pos=mine.point(22.5f,50.2f,27.5f);
    falling.grounded=false;
    falling.vertical=-2;
    falling.departure=falling.pos.y;
    falling.pose(Jump);
    for (unsigned frame=0;frame<60 && !falling.grounded;++frame) falling.tick(mine,{},Tick);
    assert(falling.grounded && fabsf(falling.pos.y-48.f)<.001f);
    int mineBomb=id(Bomb);
    auto& lit=a.poses[mineBomb];
    const auto& body=mine.bodies[mineBomb];
    lit.place(body,mine.point(22.5f,49.5f,19.5f));
    lit.fuse=1;
    lit.velocity=mine.point(4,0,0);
    g.moveBlock(mineBomb,Tick,-1);
    auto flight=lit.center(body);
    assert(mine.depth(flight)>=27.5f && mine.across(flight)>22.5f && !lit.grounded);
    begin(AreaMineA);
    wall=id(Breakable);
    g.clearWall(wall);
    assert(a.poses[wall].disabled && !g.history.destroyed[AreaMineA]);
    wait(235);
    assert(!a.poses[wall].disabled && !a.poses[wall].hidden);
    std::puts("OK: light lift and throw, fuse, chain, group persistence and partial rebuild");
}
void blackHoles() {
    g.newGame();
    unsigned total=0,rooms=0,maximum=0,always=0;
    for (unsigned l=0;l<LocationCount;++l) {
        unsigned n=g.story.holeCount(l);
        if (!n) continue;
        ++rooms;
        total+=n;
        if (maximum<n) maximum=n;
        begin(l);
        assert(!g.known(l) && g.holes.enabled==g.mandatoryHoles());
        always+=g.holes.enabled;
    }
    assert(total==253 && rooms==33 && maximum==15 && always==3);

    // Independent rolls with the same seed test the strict probability
    // threshold and the 32-cube cap without depending on the system clock.
    begin(AreaPivotOne);
    g.progress.visit(g.location);
    unsigned active=0;
    for (unsigned seed=1;seed<=1024;++seed) {
        Game::BlackHoles sample{};
        sample.seed=seed;
        const float u=sample.chance();
        for (unsigned cubes:{0u,1u,17u,32u,64u}) {
            g.inventory.bits=0;
            g.inventory.anti=cubes;
            g.holeSeed=seed;
            g.resetHoles();
            bool enabled=u<float(cubes>32 ? 32 : cubes)/64;
            assert(g.holes.enabled==enabled);
            if (cubes==32) active+=enabled;
        }
    }
    assert(active>400 && active<620);

    // A restore keeps the saved visit even with the opposite RNG outcome.
    for (bool enabled:{false,true}) {
        begin(AreaPivotOne);
        g.holes.enabled=enabled;
        Save slot{};
        slot.capture(g);
        assert(slot.valid() && bool(slot.flags&Save::HolesActive)==enabled);
        slot.restore(g);
        assert(g.holes.enabled==enabled && g.holes.captive<0);
    }
    g.newGame();
    begin(AreaWallInteriorHole);
    g.room().side=3;
    g.player.pos={9.5f,6,14.5f};
    assert(g.intersectHole()<0);
    begin(AreaNuzuAbandonedB);
    g.progress.hints|=1u<<BlackHoleHelp;
    auto& h=g.holes;
    g.room().side=2;
    assert(h.enabled && !h.image[1].visible && g.intersectHole()<0);
    bool partial=false;
    for (unsigned i=0;i<122;++i) {
        assert(!g.stepHoles(Tick));
        partial|=h.image[1].visible>0 && h.image[1].visible<7;
    }
    assert(partial && h.image[1].visible==7 && h.buzz>0);
    auto seed=g.holeSeed;
    g.room().side=3;
    g.player.pos={7.5f,2.861f,7.953f};
    assert(g.intersectHole()==1);
    unsigned duration=0;
    while (!g.falls && duration<200) {
        assert(g.stepHoles(Tick));
        if (!g.falls)
            assert(h.captive==1 && g.player.clip==SuckedIn && !g.canRotate());
        ++duration;
    }
    assert(duration==unsigned(ceilf(g.room().length(SuckedIn)/Tick)) &&
           duration==106 && g.falls==1 && h.captive<0 && h.enabled &&
           g.holeSeed==seed && h.image[1].visible==7 && g.intersectHole()<0);
    std::puts("OK: 253 black holes in 33 rooms, rolls, reload, occlusion, capture and respawn");
}
void watchers() {
    g.newGame();
    begin(AreaClock);
    g.room().side=0;
    g.player.pos={34.5f,16.5f,21.5f};
    unsigned k=id(Watcher);
    auto& m=g.machines.poses[k];
    wait(20);
    assert(m.stage==1);
    wait(55);
    assert(m.stage==2);
    wait(54);
    assert(g.player.clip==CrushY && g.machines.injury>0);
    wait(135);
    assert(g.falls==1 && g.machines.injury==0);
    wait(260);
    assert(m.stage==0 && fabsf(m.displacement.y)<.001f);
    std::puts("OK: watcher pair, spotting, crush, respawn and withdrawal");
    g.newGame();
    begin(AreaZuLibrary);
    g.room().side=3;
    unsigned low=id(Watcher)+3;
    auto& lower=g.machines.poses[low];
    land(low);
    constexpr float top=22.5f+31.f/64;
    assert(g.player.pos.y==top && g.standingOn()==int(low));
    for (unsigned j=0;j<82;++j) {
        g.mechanismStep({},Tick);
        g.player.tick(g.room(),{},Tick);
        assert(g.player.grounded && g.standingOn()==int(low));
        assert(fabsf(g.player.pos.y-top-lower.displacement.y)<.001f);
    }
    assert(lower.stage==2 && lower.displacement.y>1);
    g.room().side=0;
    for (unsigned j=0;j<90;++j) {
        g.mechanismStep({},Tick);
        g.player.tick(g.room(),{},Tick);
        assert(!g.machines.injury && !g.falls && g.standingOn()==int(low));
    }
    assert(lower.stage==3);
    std::puts("OK: watcher footing, warning, ascent and escape by turning");

    // In VISITOR the vertical pair only lines up along Z. When one
    // separates it by turning the world, the lower one can travel its
    // whole eight-trile range instead of stopping at the old midpoint.
    for (unsigned side:{1u,3u}) {
        g.newGame();
        begin(AreaVisitor);
        g.room().side=side;
        unsigned lift=id(Watcher);
        land(lift);
        Input turn{};
        turn.turn=1;
        for (int j=0;j<20;++j) g.tick({});
        assert(g.machines.poses[lift].stage==1);
        g.tick(turn);
        float highest=0;
        bool detached=false,landed=false;
        for (int j=0;j<196;++j) {
            g.tick({});
            auto& m=g.machines.poses[lift];
            if (m.stage==3 && !g.player.grounded && g.player.vertical>5) detached=true;
            if (m.stage==3 && detached && g.standingOn()==int(lift)) landed=true;
            if (g.player.pos.y>highest) highest=g.player.pos.y;
            assert(!g.machines.injury && !g.falls);
        }
        auto& m=g.machines.poses[lift];
        std::printf("VISITOR %u -> %u: height %.3f top %.3f, detached %d landed %d stage %u\n",
                    side,g.room().side,m.displacement.y,highest,detached,landed,m.stage);
        assert(m.displacement.y>=8 && m.displacement.y<8.26f && detached && landed);
        assert(highest>49.5f && highest<50.1f);
    }
    std::puts("OK: full watcher rise on both sides, momentum and re-landing in VISITOR");
}

void visitorContacts() {
    g.newGame();
    begin(AreaVisitor,2);
    auto& r=g.room();
    r.side=1;
    g.player.pos={42.5f,42,31.9375f};
    g.player.grounded=true;
    g.markGround();
    const unsigned lift=id(Watcher);
    // Test the same pair while the winding switch turns and then unwinds
    // both towers. Check the incremental list against a full reconstruction.
    for (unsigned trigger:{4u,5u}) {
        g.dispatch(trigger,13);
        for (unsigned t=0;t<420;++t) {
            auto& m=g.machines.poses[lift];
            m.shift({0,float(t%32)/32,0});
            g.mechanismStep({},Tick);
            if (t%7) continue;
            for (unsigned side=0;side<4;++side) {
                unsigned first=r.movingRange[side],end=r.rotatingStart[side];
                assert(end>=first+2 && end<first+32 && r.movingRange[side+1]>end+2500);
                for (unsigned k=first;k<r.movingRange[side+1];++k) {
                    const auto& p=r.platforms[r.movable[k]];
                    assert(p.motion || p.shape());
                    const bool rotor=!p.motion && r.bodies[r.shapes[p.shape()-1].body].actor==RotatingGroup;
                    assert(rotor==(k>=end));
                }
            }
            auto* p=r.platforms.data;
            std::vector<Platform> before(p,p+r.info.platforms);
            for (unsigned i=0;i<r.bodyCount;++i) g.machines.poses[i].dirty=true;
            g.syncBodies();
            assert(!std::memcmp(p,before.data(),before.size()*sizeof(Platform)));
        }
    }
    std::puts("OK: VISITOR watcher and winding switch, four projections match full refresh");
}
}
int main(int argc,char** argv) {
    assert(argc==2);
    std::setbuf(stdout,nullptr);
    load(argv[1]);
    platforms();
    explosives();
    watchers();
    visitorContacts();
    blackHoles();
    weather();
}
