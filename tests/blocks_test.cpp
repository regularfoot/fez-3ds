// Physical interactions use X and controller inputs. Combinatorial tests
// separately exercise the end conditions without granting their rewards.
#include "world_fixture.hpp"

namespace {
using namespace fez;
void step(int n) { while (n--) g.mechanismStep({},Tick); }
void settle(int n=150) { while (n--) g.tick({}); }
void plate(unsigned scene) {
    g.newGame();
    begin(scene);
    auto& r=g.room();
    auto& a=g.machines;
    unsigned plate=0,box=0;
    for (unsigned j=0;j<r.bodyCount;++j) {
        if (r.bodies[j].actor==WeightSwitch) plate=j;
        if (r.bodies[j].actor==Box) box=j;
    }
    assert(box!=plate);
    Vec3 p=r.bodies[plate].pos;
    bool found=false;
    for (const auto& t:r.supports()) {
        if (t.shape() && r.shapes[t.shape()-1].body==plate) { p.y=t.y; found=true; break; }
    }
    assert(found);
    g.player.pos=p;
    step(60);
    assert(a.poses[plate].stage==2 && !g.history.switches[scene]);
    g.player.pos=r.doorway(0);
    step(60);
    assert(a.poses[plate].stage==0);
    p.y+=.5f;
    a.poses[box].place(r.bodies[box],p);
    g.syncBodies();
    step(70);
    if (!g.history.switches[scene])
        std::fprintf(stderr,"%s: switch %u, box height %.3f floor %d, stage %u\n",sceneFiles[scene],
                     plate,a.poses[box].center(r.bodies[box]).y,a.poses[box].floor,a.poses[plate].stage);
    if (scene==Arch) {
        // The script rotates towards the door, then Dot flies to the
        // destination. The wall has to stay closed for the entire trip.
        assert(g.turning() && !g.history.moved[scene] && (g.pending&(1u<<ArchHelp)));
        bool outbound=false,returning=false,spoke=false;
        for (int i=0;i<1200;++i) {
            Input input{};
            if (g.act==Act::DotPan && !g.tour.returning && g.actTime<g.tour.duration) {
                assert(!g.history.moved[scene] && !g.canRotate());
                outbound=true;
            }
            if (g.speech()) {
                assert(g.speech()->group==ArchHelp && g.history.moved[scene] && g.room().side==1);
                assert(g.machines.shake>0 && g.machines.shake<2.6f);
                spoke=true;
                input.back=i%12==0;
            }
            if (g.tour.returning) returning=true;
            g.tick(input);
            if (returning && g.act==Act::Free) break;
        }
        assert(outbound && spoke && returning && g.act==Act::Free);
    }
    assert(g.history.switches[scene] && g.history.moved[scene]);
    if (scene==Arch || scene==AreaWeightswitchTemple)
        assert(g.progress.solved[scene]&(1u<<30));
    g.moveEnvironment(15);
    Save file{};
    file.capture(g);
    file.restore(g);
    assert(a.poses[plate].stage==4 && a.poses[plate].displacement.y==-.8125f);
    bool lifted=false;
    for (unsigned k=0;k<r.info.motions;++k) if (r.motions[k].persistent())
        lifted|=std::fabs(r.offsets[k+1])>1;
    assert(lifted);
}
void socketPlacement() {
    for (int dir:{-1,1}) {
        g.newGame();
        begin(AreaZu4Side);
        auto& r=g.room();
        auto& a=g.machines;
        for (int i=0;i<4;++i) {
            const auto& b=r.bodies[i];
            r.side=b.flags&3;
            Vec3 c={b.params[0],b.params[1],b.params[2]};
            auto& p=g.player;
            p={};
            p.pos=r.point(r.across(c)-dir*.8125f,c.y-.5f,r.depth(c)-1);
            p.left=dir<0;
            p.grounded=true;
            p.determineBackground(r);
            assert(p.background);
            p.carrying=2;
            a.hand={};
            a.hand.index=i;
            a.hand.phase=Handling::Holding;
            a.poses[i].enable(false);
            g.syncBodies();
            Input in{};
            in.interact=true;
            g.tick(in);
            assert(a.hand.phase==Handling::Placing);
            settle(110);
            assert(a.poses[i].stage==3);
        }
        assert(a.blockSolved);
    }
}

void inventoryMotion() {
    g.newGame();
    begin(AreaZuSwitch);
    auto& a=g.machines;
    auto& r=g.room();
    g.player.pos={17.5f,8,23.5f};
    g.player.left=true;
    Input grab{};
    grab.interact=true;
    g.tick(grab);
    assert(g.player.clip==LiftHeavy && g.player.carrying==2);
    for (int k=0;k<100 && a.hand.phase!=Handling::Holding;++k) g.tick({});
    assert(a.hand.phase==Handling::Holding);
    unsigned i=unsigned(a.hand.index);
    assert(a.poses[i].disabled && !a.poses[i].hidden);
    settle(3);
    auto p=a.poses[i].center(r.bodies[i]);
    assert(std::fabs(r.across(g.player.pos)-r.across(p))<.08f && p.y>g.player.pos.y+1);
    auto turn=Input{};
    turn.turn=1;
    g.tick(turn);
    for (int j=0;j<60 && g.turning();++j) g.tick({});
    assert(a.poses[i].quarter==1 && g.player.carrying==2);
    g.tick(grab);
    assert(g.player.clip==DropHeavy);
    settle(90);
    assert(!g.player.carrying && !a.poses[i].disabled && a.poses[i].grounded);
    std::puts("OK: lift, carry, turn, place and settle a crate");
}
void set(unsigned i,Vec3 p) {
    auto& m=g.machines.poses[i];
    m.place(g.room().bodies[i],p);
    m.velocity={};
    m.grounded=true;
}
void solve() {
    auto& r=g.room();
    unsigned index=0;
    while (index<r.info.items && r.items[index].source()!=FromBlocks) ++index;
    assert(index<r.info.items && !g.available(index));
    g.blockPuzzle(Tick);
    assert(g.machines.blockTime>0 && !g.available(index));
    for (int i=0;i<230;++i) g.blockPuzzle(Tick);
    assert(g.machines.blockSolved && g.available(index));
    unsigned event=g.event;
    for (int i=0;i<180;++i) g.blockPuzzle(Tick);
    assert(g.event==event && g.available(index));
    auto l=g.location;
    begin(l);
    assert(g.machines.blockSolved && g.available(index));
}
void nets() {
    constexpr int slots[][2]={{-2,0},{-3,-1},{-3,-5},{-4,-6}};
    for (const auto& net:slots) {
        g.newGame();
        begin(AreaZuUnfold);
        assert(!g.slotsMatch());
        for (int j=0;j<6;++j) set(j,{9.f+net[j/3]+j%3,j<3 ? 58.5f : 57.5f,11.5f});
        assert(g.slotsMatch());
        g.room().side=1;
        assert(!g.slotsMatch());
        g.room().side=0;
        g.machines.poses[2].grounded=false;
        assert(!g.slotsMatch());
        g.machines.poses[2].grounded=true;
        solve();
    }
}
void towers() {
    for (int sign:{-1,1}) {
        g.newGame();
        begin(AreaZuTetris);
        assert(!g.slotsMatch());
        set(0,{12.75f,19.5f,13.5f});
        set(1,{12.75f,20.5f,13.5f});
        set(2,{14.5f,19.5f,13.5f+sign*1.75f});
        set(3,{16.25f,19.5f,13.5f+sign*1.75f});
        assert(!g.slotsMatch());
        set(3,{16.25f,19.5f,13.5f-sign*1.75f});
        assert(g.slotsMatch());
        solve();
    }
}
void carriedCorner() {
    g.newGame();
    begin(AreaZuZuish);
    auto& r=g.room();
    r.side=0;
    set(4,{16.5f,57.5f,13.5f});
    g.syncBodies();
    // A .35 gap is supported only with the wider carrying footprint.
    // Saving this spot as static ground would lose it when the box resets.
    g.player.pos={15.65f,58.f,13.5f};
    g.player.grounded=true;
    g.player.carrying=2;
    assert(g.standingOn()==4);
    g.player.carrying=0;
    assert(g.standingOn()<0);
}
void letters() {
    g.newGame();
    begin(AreaZuZuish);
    assert(!g.slotsMatch());
    auto& r=g.room();
    unsigned glyphs[]={0,4,1,0,1,5,2,1},faces[]={2,0,1,0,1,2,2,2};
    unsigned used=0;
    for (unsigned rank=0;rank<8;++rank)
        for (unsigned i=0;i<r.bodyCount;++i) {
            const auto& b=r.bodies[i];
            if (b.actor==Box && b.extra==glyphs[rank] && !(used&(1u<<i))) {
                set(i,{6.5f+rank*2,57.5f,21.5f-rank*2});
                g.machines.poses[i].quarter=(2-b.flags-faces[rank])&3;
                used|=1u<<i;
                break;
            }
        }
    assert(g.slotsMatch());
    g.machines.poses[0].quarter^=1;
    assert(!g.slotsMatch());
    g.machines.poses[0].quarter^=1;
    solve();
}
void rafts() {
    g.newGame();
    begin(AreaSewerPivot);
    auto& r=g.room();
    auto& poses=g.machines.poses;
    auto& raft=poses[0];
    const auto& b=r.bodies[0];
    assert(b.actor==Raft && raft.raftRadius==1.5f && r.bodies[2].actor==Pivot);
    auto point=[&] { return raft.center(g.room().bodies[0]); };
    // Place the arm under the projected raft and drain through it.
    r.side=0;
    poses[2].quarter=2;
    poses[2].angle.y=float(M_PI);
    poses[2].dirty=true;
    g.syncBodies();
    g.machines.waterTarget=0;
    g.machines.waterSpeed=1;
    step(1800);
    assert(raft.grounded && !raft.floating && raft.floor==2 && point().y==27.5f);
    Vec3 start=point();
    auto radius=[](Vec3 p) { return std::hypot(p.x-20.5f,p.z-20.5f); };
    g.player.pos={19.25f,24,23.0625f};
    g.player.grounded=true;
    Input push{};
    push.interact=true;
    g.mechanismStep(push,Tick);
    assert(g.machines.handle==2);
    for (unsigned k=0;k<140;++k) {
        step(1);
        assert(std::fabs(radius(point())-radius(start))<.001f);
        assert(point().y==27.5f && raft.floor==2);
    }
    assert(raft.quarter==3 && poses[2].quarter==1 && point().z==start.x);
    assert(std::fabs(point().x+start.z-41)<.001f);
    g.machines.waterTarget=32;
    g.machines.waterSpeed=1;
    for (int k=0;k<2000;++k) {
        auto prev=point();
        step(1);
        assert(prev.x==point().x && prev.z==point().z);
    }
    assert(!raft.grounded && raft.floating && raft.floor==-1 && point().y>31.5f);
    assert(point().z==start.x);

    begin(AreaSewerPillars);
    assert(raft.raftRadius==0 && raft.floating);
    g.player.pos=point();
    g.player.pos.y+=.5f;
    g.player.grounded=true;
    for (int j=0;j<90;++j) {
        assert(g.standingOn()==0);
        step(1);
        assert(std::fabs(g.player.pos.y-point().y-.5f)<.001f);
    }
    assert(std::fabs(raft.amount+.25f)<.001f);
    g.player.grounded=false;
    step(90);
    assert(std::fabs(raft.amount)<.001f);
    // Ride the full lift in LAVA. A check at the top alone would miss a
    // change of depth or a frame of free fall as the deck floats free.
    begin(AreaLava);
    auto& lava=g.room();
    assert(lava.bodies[0].actor==Raft && !raft.floating && lava.water==24);
    lava.side=3;
    g.player.pos=point();
    g.player.pos.x-=1.5f;
    g.player.pos.y+=.5f;
    g.player.grounded=true;
    g.player.departure=g.player.pos.y;
    g.machines.waterTarget=190;
    g.machines.waterSpeed=.9f;
    Vec3 rider=g.player.pos;
    bool afloat=false;
    for (unsigned j=0;j<11400;++j) {
        float oldHeight=g.player.pos.y;
        g.tick({});
        assert(g.player.grounded && g.standingOn()==0 && !g.falls && !g.player.sinking);
        if (j==116) assert(g.machines.waterSpeed==.9f);
        if (j==119) assert(g.machines.waterSpeed==.875f);
        assert(std::fabs(g.player.pos.y-point().y-.5f)<.001f);
        assert(g.player.pos.x==rider.x && g.player.pos.z==rider.z);
        assert(std::fabs(g.player.pos.y-oldHeight)<.04f);
        if (lava.water>136) {
            assert(raft.floating);
            afloat=true;
        }
    }
    assert(afloat && lava.water==190 && std::fabs(g.player.pos.y-190)<.17f);
    std::puts("OK: raft landing, pivot arc, rider weight and 11400 ticks on the lava lift");
}
void lavaCheckpoint() {
    g.newGame();
    begin(AreaLava);
    auto& r=g.room();
    assert(r.regionCount()==1 && r.regions[0].source==5);
    r.side=3;
    g.player.pos={45.5f,134.f,21.875f};
    g.player.departure=134;
    g.player.grounded=true;
    settle(1);
    assert(g.machines.regions==1 && r.water==132 && g.checkpoint.pos.y==134);
    assert(g.machines.waterSpeed==0 && !g.machines.checkpoint && g.safeSide==3);
    Save snapshot{};
    snapshot.capture(g);
    for (int attempt=0;attempt<2;++attempt) {
        if (attempt) {
            g.newGame();
            snapshot.restore(g);
            settle(1);
            assert(r.side==3 && r.water==132 && g.checkpoint.pos.y==134);
        }
        settle(116);
        assert(r.water==132);
        settle(3);
        assert(r.water>132 && r.water<132.05f && g.machines.waterSpeed==.875f);
        // Wait on the shore instead of boarding. After submersion the
        // short respawn would place the player back under the surface.
        for (int t=0;t<270 && !g.player.sinking;++t) g.tick({});
        assert(g.player.sinking && g.drowned && g.deathFade()==0);
        unsigned hidden=0,partial=0,black=0;
        for (int t=0;t<145 && !g.falls;++t) {
            float opacity=g.hurtOpacity();
            hidden+=opacity==0;
            partial+=opacity>0 && opacity<1;
            black+=g.deathFade()>.9f;
            g.tick({});
        }
        assert(hidden && partial && black && g.falls==1 && g.deathFade()==1);
        assert(!g.player.sinking && g.player.pos.y==134 && r.side==3 && r.water<134);
        settle(91);
        assert(g.falls==1 && !g.player.sinking && g.player.grounded && r.water==132);
        assert(g.deathFade()==0 && g.hurtOpacity()==1);
    }
    // Returning from LAVA_SKULL moves the liquid to the upper landing.
    g.newGame();
    begin(AreaLava,r.entrance(2));
    g.entryActions();
    assert(g.machines.waterSpeed==1.2f && g.machines.waterTarget==190);
    step(8300);
    assert(r.water==190 && g.machines.waterSpeed==0 && (g.history.flags[AreaLava]&511)==191);
    std::puts("OK: lava checkpoint, delayed rise, drowning, fades, disk state and upper entrance");
}

void sockets() {
    g.newGame();
    begin(AreaZu4Side);
    const auto& r=g.room();
    auto& a=g.machines;
    auto insert=[&](unsigned block,unsigned slot) {
        const auto& b=r.bodies[slot];
        g.room().side=b.flags&3;
        set(block,{b.params[0],b.params[1],b.params[2]});
        g.socketStep(block,Tick);
        assert(a.poses[block].stage==2 && !g.canRotate());
        for (int k=0;k<30;++k) g.socketStep(block,Tick);
        assert(g.canRotate());
    };
    insert(0,1);
    assert(a.poses[0].stage==4 && !a.blockSolved && a.shake==.25f);
    assert(std::fabs(r.across(a.poses[0].velocity))==6 && a.poses[0].velocity.y==4.5f);
    auto before=a.poses[0].center(r.bodies[0]);
    g.moveBlock(0,Tick,-1);
    auto after=a.poses[0].center(r.bodies[0]);
    assert(a.poses[0].stage==4 && std::fabs(r.across(after)-r.across(before))>.05f);
    begin(AreaZu4Side);
    for (unsigned i=0;i<4;++i) {
        insert(i,i);
        assert(a.poses[i].stage==3 && (a.blockSolved==(i==3)));
    }
    assert(g.history.moved[g.location] && !g.open(1));
    for (unsigned j=0;j<4;++j)
        assert(a.poses[j].disabled && !a.poses[j].hidden && a.poses[j].glitch==0);
    for (int k=0;k<143;++k) g.hazardStep(Tick,-1);
    for (unsigned j=0;j<4;++j)
        assert(!a.poses[j].hidden && a.poses[j].glitch>2.25f);
    for (int k=0;k<9;++k) g.hazardStep(Tick,-1);
    for (unsigned j=0;j<4;++j) assert(a.poses[j].hidden && a.poses[j].disabled);
    g.moveEnvironment(5);
    assert(g.open(1));
    begin(AreaZu4Side);
    assert(g.open(1) && a.blockSolved);
    for (unsigned j=0;j<4;++j) assert(a.poses[j].hidden && a.poses[j].disabled);
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    std::setbuf(stdout,nullptr);
    load(argv[1]);
    begin(Village);
    settle(180);
    unsigned vases=0;
    for (unsigned i=0;i<g.room().bodyCount;++i) {
        const auto& b=g.room().bodies[i];
        if (b.actor!=Vase) continue;
        const auto& m=g.machines.poses[i];
        assert(!m.hidden && m.grounded && m.center(b).z==b.pos.z);
        assert(g.room().frontAt(b.pos.x,b.pos.y)>b.pos.z+.5f);
        ++vases;
    }
    assert(vases==1);
    plate(Arch);
    plate(AreaWeightswitchTemple);
    plate(AreaZuSwitch);
    std::puts("OK: three permanent switches, half pressure, full pressure and save reload");
    socketPlacement();
    inventoryMotion();
    nets();
    towers();
    carriedCorner();
    letters();
    sockets();
    rafts();
    lavaCheckpoint();
    std::puts("OK: four nets, two tower orientations, glyph order, sockets, delayed rewards and rejects");
}
