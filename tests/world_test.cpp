// Structural, controller-boundary and inventory tests on a locally imported
// installation. These fixtures start at door volumes or pickups. Continuous
// play from the bed is covered separately by the travel-test input tapes.
#include "world_fixture.hpp"
#include "checksum.hpp"
#include "vistas.hpp"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <unistd.h>

namespace {
using namespace fez;
bool reachable[LocationCount]{};
void facadeContacts() {
    const auto plane=g.levels[AreaSewerStart].supports(0);
    for (int y=31;y<=43;++y) {
        const auto* wall=plane.nearest(13.5f,y-.01f);
        assert(wall && wall->depth==36.5f && !wall->solid());
        assert(!plane.floorAt(13.5f,y-.01f,36.5f,float(y)));
    }
    assert(plane.floorAt(13.5f,44.99f,36.5f,45));
    const auto tower=g.levels[AreaPyramid].supports(3);
    for (float x:{20.01f,21.99f}) for (int y:{92,104,108,111}) {
        const auto* seam=tower.nearest(x,y-.01f);
        assert(seam && !seam->solid());
        assert(!tower.floorAt(x,y-.01f,-20.5f,float(y)));
    }
    for (float x:{24.5f,25.5f}) assert(tower.floorAt(x,90.99f,-24.5f,91));
    std::puts("OK: sewer and pyramid wall seams mask depth without catching feet, roofs retained");
}
void mineResume() {
    // Test the old blue wall contact before and after the HugWalls push.
    // A real save on the shelf below must still restore in place.
    for (unsigned entry:{0u,1u}) for (float x:{23.5f,24.502f,25.5f}) {
        g.newGame();
        begin(AreaMineA,entry);
        auto& r=g.room();
        g.progress.visit(AreaMineA);
        // Coming back from MINE_WRAP requires blasting the gates first.
        if (entry) {
            for (unsigned i=0;i<r.bodyCount;++i)
                if (r.bodies[i].actor==Breakable) g.clearWall(i);
            g.syncBodies();
        }
        Save save{};
        save.capture(g);
        bool shelf=x==25.5f;
        save.side=1;
        save.x=x;
        save.y=shelf ? 42.f : 45.f;
        save.z=25.5f;
        assert(save.valid() && (save.flags&Save::HasPosition));
        save.restore(g);
        assert(g.location==AreaMineA && g.entry==entry && !g.player.background);
        assert(save.history.destroyed[AreaMineA]==g.history.destroyed[AreaMineA]);
        assert(!std::memcmp(&save.progress,&g.progress,sizeof(save.progress)));
        auto expected=shelf ? Vec3{save.x,save.y,save.z} : r.doorway(entry);
        auto start=g.player.pos;
        assert(r.side==(shelf ? save.side : r.doors[entry].side));
        assert(std::hypot(start.x-expected.x,start.y-expected.y,start.z-expected.z)<.001f);
        for (int i=0;i<60;++i) g.tick({});
        assert(g.location==AreaMineA && !g.falls && g.player.grounded &&
               fabsf(g.player.pos.y-expected.y)<.001f);
    }
    g.newGame();
    std::puts("OK: previous mine wall saves return to both entrances, valid shelf retained");
}
void walkRunTiming() {
    begin(Village);
    auto& room=g.room();
    room.side=0;
    for (float move:{.5f,.51f,.55f,.6f,.65f,1.f,-.55f,-1.f}) {
        Player p{};
        p.pose(Idle);
        p.left=move<0;
        p.grounded=true;
        Input pad{};
        pad.move=move;
        for (int tick=1;tick<=32;++tick) {
            if (tick==30) pad.move=copysignf(.5f,move);
            p.pos={29.5f,20,27.5f};
            p.tick(room,pad,Tick);
            assert(p.grounded);
            bool running=fabsf(move)>.5f && tick>=13 && tick<=30;
            assert(p.clip==(running ? Run : Walk));
        }
    }
    g.newGame();
    std::puts("OK: walk/run animation threshold and timing");
}
void cameraTurns() {
    // Measured view-matrix directions in quarter turns, every 17 ms
    // from RotateRight. World starts on Front, Nature on Back.
    constexpr float sample[]={0,.00782f,.02528f,.05246f,.08816f,.13034f,.17671f,.22513f,
        .27389f,.32282f,.37214f,.42182f,.47156f,.52091f,.56927f,.61603f,.66058f,.70243f,
        .74119f,.77663f,.80861f,.83714f,.86231f,.88428f,.90326f,.91946f,.93313f,.94450f,
        .95393f,.96176f,.96826f,.97366f,.97814f,.98185f,.98494f,.98750f,.98962f,.99139f,
        .99285f,.99407f,.99508f,.99591f,.99661f,.99718f,.99766f};
    for (unsigned area:{World,Nature}) for (int dir:{-1,1}) {
        g.newGame();
        begin(area);
        for (int i=0;i<80;++i) g.tick({});
        assert(g.canRotate());
        int side=g.room().side;
        for (unsigned k=0;k<65;++k) {
            Input pad{};
            if (!k) pad.turn=dir;
            g.tick(pad);
            float a=dir*remainderf(g.drawAngle()-side,4.f);
            if (k<sizeof(sample)/sizeof(*sample)) assert(fabsf(a-sample[k])<.00002f);
            if (k>=51) assert(a==1);
            assert(g.turning()==(k<26));
            assert(int(g.room().side)==(k<26 ? side : (side+4+dir)%4));
        }
    }
    g.newGame();
    std::puts("OK: PC camera curve, left/right turns and collision handoff");
}
void startingHours() {
    unsigned changes=0,once=0;
    for (unsigned i=0;i<LocationCount;++i) {
        auto& r=g.levels[i];
        if (r.startHour()<0) {
            assert(!r.hourOnce());
            continue;
        }
        int hour=-1;
        switch (i) {
            case Village: hour=9; break;
            case World:
            case AreaVillageville3DEnd32:
            case AreaVillageville3DEnd64: hour=11; break;
            case IndustrialHub: hour=12; break;
            case AreaWaterfallAlt: hour=18; break;
            default: std::abort();
        }
        assert(hour==r.startHour() && r.hourOnce()==(i!=AreaWaterfallAlt));
        ++changes;
        once+=r.hourOnce();
        g.progress={};
        g.sun.hour=3.25;
        begin(i);
        assert(g.sun.hour==hour);
        g.sun.hour=7.125;
        g.reset(true);
        assert(g.sun.hour==7.125);
        g.progress.visit(i);
        begin(i);
        assert(g.sun.hour==(r.hourOnce() ? 7.125 : hour));
        if (i==IndustrialHub) {
            Save save{};
            save.capture(g);
            g.sun.hour=21;
            save.restore(g);
            assert(g.sun.hour==7.125);
        }
    }
    assert(changes==6 && once==5);
    std::puts("OK: six scripted entry times, five one-shot, respawn and saved hour preserved");
}

void graph() {
    unsigned queue[LocationCount]={World},end=1;
    reachable[World]=true;
    for (unsigned i=0;i<end;++i) {
        auto& r=g.levels[queue[i]];
        for (unsigned j=0;j<r.info.portals;++j) {
            unsigned next=r.doors[j].target;
            if (reachable[next]) continue;
            reachable[next]=true;
            queue[end++]=next;
        }
    }
    assert(end==140 && reachable[AreaCabinInteriorA] && reachable[AreaPyramid]);
    assert(!reachable[AreaWaterfallAlt] && !reachable[AreaZuHouseRuinGate]);
    assert(g.story.nodeCount==138);
    bool mapped[LocationCount]{};
    for (unsigned i=0;i<g.story.nodeCount;++i) {
        unsigned id=g.story.nodes[i].level;
        assert(id<LocationCount && reachable[id] && !mapped[id]);
        mapped[id]=true;
    }
    unsigned paths=0,steps=0,scripted=0;
    for (auto& r:g.levels) {
        for (unsigned j=0;j<r.info.motions;++j) {
            auto& m=r.motions[j];
            ++paths;
            scripted+=m.triggered();
            float t=m.offset;
            float prev=0;
            assert(m.sample(t,0)==0);
            for (unsigned k=0;k<m.count;++k) {
                ++steps;
                auto& s=m.steps[k];
                assert(fabsf(m.sample(t+s.before*.5f,0)-prev)<.001f);
                t+=s.before+s.seconds;
                assert(fabsf(m.sample(t+s.after*.5f,0)-s.lift)<.011f);
                t+=s.after;
                prev=s.lift;
            }
            if (m.end==0) {
                for (int k=0;k<23;++k) {
                    float dt=m.duration()*k/46;
                    assert(fabsf(m.sample(m.offset+dt,1)-m.sample(m.offset+m.duration()-dt,1))<.001f);
                }
            } else if (m.end==2) assert(m.sample(t+60,0)==prev);
        }
    }
    assert(paths==88 && steps==98 && scripted==35);
    std::printf("OK: %u resources, %u MapTree nodes, %u reachable levels, %u paths / %u segments\n",
                LocationCount,g.story.nodeCount,end,paths,steps);
}

// Track the very same return doorway on the quarter-scale vista and
// on the receiving room. Neither the old camera origin nor the view
// direction is generally shared by these two coordinate systems.
void farawayViews(const char* root) {
    auto* file=std::fopen((std::string(root)+"/vistas.bin").c_str(),"rb");
    distant::Index index;
    assert(index.read(file));
    std::vector<Vertex> vertices(distant::Page::Capacity);
    std::vector<uint8_t> pixels(distant::Page::Bytes);
    unsigned links=0,shots=0,wet=0;
    g.newGame();
    for (unsigned l=0;l<LocationCount;++l) {
        auto& r=g.levels[l];
        distant::Page page;
        if (index.has(l)) assert(index.load(file,l,page,vertices.data(),pixels.data()));
        for (unsigned j=0;j<r.info.portals;++j) {
            const auto& d=r.doors[j];
            if (!d.far()) continue;
            const auto* vista=page.forSide(d.side);
            assert(vista && vista->waterLocked()==d.waterLocked());
            ++links;
            wet+=d.waterLocked();
            const auto& next=g.levels[d.target];
            const auto& back=next.doors[next.entrance(d.targetDoor)];
            Vec3 mid{next.info.width/2,next.info.height/2,next.info.depth/2};
            float x=Room::across(back.side,mid);
            for (unsigned scale=Store::OriginalScale;scale<=Store::MaxScale;++scale) {
                g.flow.store.worldScale=scale;
                for (int lowered=0;lowered<=int(d.waterLocked());++lowered) {
                    begin(l,j);
                    g.history.waterOffset(lowered ? -4 : 0);
                    g.camera=r.point(d.center()+1,d.bottom+2,d.depth);
                    g.beginDoor(j);
                    auto& f=g.faraway;
                    assert(f.active() && f.zoom()==g.zoom());
                    auto start=vista->focus(g);
                    assert(r.across(start)==r.across(g.camera) && start.y==g.camera.y);
                    f.time=0;
                    auto focus=vista->focus(g);
                    auto screen=vista->center(focus,r.zoom(),g.history.waterOffset(),30);
                    float horizontal=r.across(screen)-r.across(focus)+(back.center()-x)/4;
                    float vertical=screen.y-focus.y+(back.bottom-mid.y)/4;
                    float headroom=.5f+4/next.fieldZoom(scale);
                    assert(fabsf(horizontal)<.0001f && fabsf(4*vertical+headroom)<.0001f);
                    f.time=Faraway::Reveal-.0001f;
                    float projected=f.zoom()/4;
                    f.time=Faraway::Reveal;
                    assert(fabsf(f.zoom()-projected)<.001f);
                    f.time=Faraway::Duration;
                    assert(fabsf(f.zoom()-next.fieldZoom(scale))<.0001f);
                    ++shots;
                }
            }
        }
    }
    std::fclose(file);
    assert(links==63 && wet>0);
    g.flow.store.worldScale=Store::DefaultScale;
    // v12 and v13 have no distant thumbnails. They must never show an
    // empty sky in place of a landscape.
    g.hasLandscapes=false;
    int lighthouse=g.levels[Nature].entrance(0);
    assert(lighthouse>=0 && g.levels[Nature].doors[lighthouse].target==Lighthouse);
    begin(Nature,lighthouse);
    g.beginDoor(lighthouse);
    g.simulate({},Tick);
    assert(!g.faraway.active() && g.fade>0);
    g.hasLandscapes=true;
    std::printf("OK: %u faraway doors, %u camera alignments across scales and tides\n",links,shots);
}

void doors() {
    g.newGame();
    // These are repeat crossings. First-visit dialogue locks and gates
    // are tested separately before opening them on the continuous route.
    g.progress.hints|=(1u<<BlackHoleHelp)|(1u<<Door32Help)|(1u<<Door64Help)|(1u<<FractalHelp);
    unsigned transitions=0,walls=0;
    for (unsigned l=0;l<LocationCount;++l) {
        auto& r=g.levels[l];
        g.progress.visit(l);
        for (unsigned j=0;j<r.info.portals;++j) {
            auto& d=r.doors[j];
            // Isolate crossing from gate requirements. These conditions
            // have separate negative and positive tests in the travel suite.
            g.progress.unlocked[l]|=1u<<j;
            g.progress.visit(d.target);
            if (l==AreaStargate) g.history.flags[l]|=Finale::GateFlag;
            begin(l,j);
            // Repeat visits assume destructible door covers are gone.
            // mine_checks exercises the closed and freshly opened states.
            if (r.sealed(d.side,d.center(),d.bottom+.5f,d.depth-.5f) ||
                r.sealed(d.side,d.center(),d.bottom+1.5f,d.depth-.5f)) {
                assert(!g.enabled(j));
                for (unsigned k=0;k<r.bodyCount;++k) {
                    unsigned actor=r.bodies[k].actor;
                    if (actor==Breakable || actor==TntWall || actor==PermanentWall) g.clearWall(k);
                }
                g.syncBodies();
            }
            if (d.inactive() && !d.gate()) g.machines.activated|=1u<<j;
            if (l==AreaCrypt && d.id==14) g.crypt.steps=3;
            if (l==AreaOwl && d.target==AreaBigOwl) g.progress.solved[l]|=1u<<30;
            g.player.pos=r.doorway(j);
            g.player.grounded=true;
            if (l==AreaSkull && d.target==AreaSkullB) {
                for (unsigned turns: {0u,3u,0x10003u}) {
                    g.history.turns[l]=turns;
                    g.resetMechanisms();
                    assert(!g.stonesAligned() && !g.enabled(j) && !g.open(j) && !g.useDoor(j));
                    g.lockDoor=false;
                }
                // Restore a saved orientation on each of the four stones.
                g.history.turns[l]=0x02010003u;
                g.resetMechanisms();
                assert(g.stonesAligned() && g.enabled(j) && g.open(j));
            }
            if ((l==AreaGlobe || l==AreaLibraryInterior || l==AreaPivotThree) && !j) {
                assert(!g.open(j) && !g.useDoor(j));
                g.history.turns[l]=l==AreaPivotThree ? 0x301 : 1;
                g.resetMechanisms();
                assert(g.open(j));
                g.lockDoor=false;
            }
            if (d.motion() && !d.passage()) {
                const auto& m=r.motions[d.motion()-1];
                assert(!g.open(j) && !g.useDoor(j));
                g.triggerPath(m.group);
                r.movePlatforms(g.motionTime+m.duration()*.5f);
                assert(!g.open(j) && !g.useDoor(j));
                g.triggerPath(m.group,true);
                r.movePlatforms(g.motionTime);
                assert(g.open(j));
                g.lockDoor=false;  // Release Up between the rejected and allowed attempts.
                ++walls;
            }
            if (g.player.door(r)!=int(j)) {
                std::fprintf(stderr,"Unselectable %s/%u at %.2f %.2f %.2f\n",sceneFiles[l],
                             d.id,g.player.pos.x,g.player.pos.y,g.player.pos.z);
                std::abort();
            }
            Input input{};
            input.climb=1;
            g.simulate(input,Tick);
            if (g.endingVillage()) {
                // The two reverse links in the cutscene villages are scenery.
                assert(g.location==l && g.cinematic() && g.phase==Playing);
                continue;
            }
            bool flew=false,arrived=false,faded=false;
            unsigned before=g.transitions;
            for (unsigned k=0;k<(d.far() ? 500u : 320u) && g.phase!=Playing;++k) {
                g.simulate({},Tick);
                faded|=g.fade>0;
                if (g.phase==Approaching || g.phase==Playing) continue;
                assert(g.faraway.active()==d.far());
                if (d.far()) {
                    assert(g.fade==0 && !g.canRotate());
                    if (g.phase==Leaving) {
                        assert(g.location==l && g.player.clip==EnterDoor);
                        flew|=g.faraway.landscape();
                    } else {
                        assert(flew && g.player.clip==ExitDoor && g.location==d.target);
                        assert(fabsf(g.camera.y-g.player.pos.y-.5f-4/g.zoom())<.001f);
                        arrived=true;
                    }
                }
            }
            assert(flew==d.far() && arrived==d.far() && faded!=d.far());
            assert(!g.faraway.active() && g.transitions==before+1);
            if (g.location!=d.target || g.phase!=Playing || g.entry>=g.room().info.portals ||
                g.room().doors[g.entry].id!=d.targetDoor) {
                std::fprintf(stderr,"Crossing %s/%u to %s/%u failed at %s phase %d\n",
                             sceneFiles[l],d.id,sceneFiles[d.target],d.targetDoor,
                             sceneFiles[g.location],g.phase);
                std::abort();
            }
            assert(std::isfinite(g.player.pos.x+g.player.pos.y+g.player.pos.z));
            ++transitions;
        }
    }
    assert(transitions==319 && walls==7);
    std::printf("OK: %u moving walls reject entry until the end of their path\n",walls);
    std::printf("OK: Up enters %u enabled door volumes, target room, volume and exit animation\n",transitions);
}

void passages() {
    unsigned count=0;
    for (unsigned l=0;l<LocationCount;++l) {
        auto& r=g.levels[l];
        for (unsigned j=0;j<r.info.portals;++j) {
            const auto& d=r.doors[j];
            if (!d.passage()) continue;
            g.newGame();
            begin(l,j);
            g.progress.visit(l);
            g.player.pos=r.doorway(j);
            g.player.grounded=true;
            const auto pos=g.player.pos;
            g.inventory.keys=10;
            assert(g.nearPassage(j) && !g.enabled(j) && !g.open(j) && !g.useDoor(j));
            g.progress.visit(d.target);
            assert(g.open(j));
            g.player.pos=r.point(d.center(),pos.y,d.gateDepth()-.75f);
            assert(!g.useDoor(j));
            g.player.pos=pos;
            g.player.background=true;
            assert(!g.useDoor(j));
            g.player.background=false;
            for (int k=0;k<60;++k) g.passageStep(Tick);
            assert(g.passage.glow>.9f && g.passage.lit && !g.passage.opening);
            assert(g.useDoor(j) && g.passage.opening);
            for (int k=0;k<60;++k) g.simulate({},Tick);
            float midway=fabsf(r.offsets[d.motion()]);
            assert(g.phase==Approaching && midway>.5f && midway<2 && !g.passage.glow);
            for (int k=0;k<60;++k) g.simulate({},Tick);
            assert(g.phase==Leaving && fabsf(r.offsets[d.motion()])==2);
            for (int k=0;k<100 && g.phase==Leaving;++k) g.simulate({},Tick);
            assert(g.location==d.target && g.passage.closing && g.passage.glow==1);
            auto& target=g.room();
            auto slot=target.doors[g.entry].motion();
            assert(slot && fabsf(target.offsets[slot])==2);
            for (int k=0;k<125;++k) g.simulate({},Tick);
            assert(g.location==d.target && g.phase==Playing && !g.passage.closing);
            assert(!target.offsets[slot] && !g.player.background);
            ++count;
        }
    }
    assert(count==20);
    std::printf("OK: %u secret entrances, discovery, depth, panel, glow and return\n",count);
}

void crypt() {
    g.newGame();
    begin(AreaCrypt);
    auto& r=g.room();
    int exit=r.entrance(14);
    assert(exit>=0 && !g.enabled(exit));
    auto through=[&](unsigned id) {
        const auto& d=r.passages[id-2];
        r.side=d.side;
        g.player.pos=r.doorway(d);
        g.player.grounded=true;
        g.player.background=false;
        g.lockDoor=false;
        assert(g.player.cryptDoor(r)==int(id)-2 && g.player.atDoor(r));
        Input in{};
        in.climb=1;
        g.simulate(in,Tick);
        assert(g.phase==Leaving || g.phase==Approaching);
        int target=g.crypt.to;
        assert(target!=int(id)-2);
        for (int k=0;k<200 && g.phase!=Playing;++k) g.simulate({},Tick);
        assert(g.phase==Playing);
        if (target>=0) {
            assert(g.location==AreaCrypt);
            assert(g.player.cryptDoor(r)==target);
            assert(r.side==r.passages[target].side);
        } else assert(g.location==AreaTreeOfDeath);
    };
    for (unsigned id=2;id<2+Room::CryptCount;++id) through(id);
    assert(!g.open(exit));
    through(12); through(36); through(14);
    assert(!g.crypt.steps && !g.open(exit));
    through(12); through(36); through(42);
    assert(g.crypt.steps==3 && g.open(exit));
    through(14);
    assert((g.progress.solved[AreaCrypt]&(1u<<31)) && !g.crypt.steps);
    std::puts("OK: 47 shuffled crypt entrances, wrong sequence reset and four-door solution");
}

void finishReward() {
    Input confirm{};
    confirm.jump=true;
    assert(g.busy());
    unsigned frames=0;
    while (g.busy() && frames<600) { g.adventureStep(confirm,Tick); ++frames; }
    assert(!g.busy() && frames>50);
}

void codes() {
    unsigned tests=0;
    for (unsigned l=0;l<LocationCount;++l) {
        if (!reachable[l]) continue;
        auto& r=g.levels[l];
        g.newGame();
        // Repeating the Zu fork pattern also spells the global achievement
        // across the boundary. Isolate volume/fork events in this pass.
        g.history.global|=WorldHistory::Achievement;
        begin(l);
        for (unsigned j=0;j<r.info.secrets;++j) {
            const auto& s=r.secrets[j];
            uint32_t bit=1u<<s.item;
            g.player.pos=mix(s.low,s.high,.5f);
            unsigned src=s.item<r.info.items ? r.items[s.item].source() : 0;
            bool rumbler=src==FromQR || src==FromFork;
            auto signal=[&](uint8_t code) {
                if (rumbler) g.noteTurn(code==16 ? -1 : 1);
                else g.checkSecret(code);
            };
            if (!rumbler) {
                unsigned side=0;
                for (;side<4;++side) {
                    r.side=side;
                    if (g.inPattern(s)) break;
                }
                assert(side<4);
            }
            if (s.sides) {
                auto valid=r.side;
                r.side=unsigned(__builtin_ctz(~s.sides&15));
                assert(!g.inPattern(s));
                r.side=valid;
            }
            g.checkSecret(64);
            for (unsigned k=0;k+1<s.length;++k) signal(s.code[k]);
            assert(!(g.progress.solved[l]&bit) && !g.puzzle.waiting);
            signal(s.code[s.length-1]);
            assert(g.puzzle.waiting && !(g.progress.solved[l]&bit));
            g.turnDir=1;
            g.secretStep(Tick);
            assert(!(g.progress.solved[l]&bit));
            g.turnDir=0;
            g.secretStep(Tick);
            assert(g.progress.solved[l]&bit);
            if (s.item<r.info.items) {
                assert(!g.available(s.item));
                for (int k=0;k<int(2/Tick);++k) g.secretStep(Tick);
                assert(!g.available(s.item));
                for (int k=0;k<5;++k) g.secretStep(Tick);
                // The monolith swaps its own model for the heart at two
                // seconds without the fork/QR white flash. Volume pickups
                // finish their reveal at 2.25 seconds.
                bool replacement=rumbler || src==FromRitual;
                assert(g.puzzle.exhibits[s.item].phase==
                       (replacement ? Game::Appearance::Replace : Game::Appearance::Reveal));
                assert(g.available(s.item)==replacement);
                assert((g.puzzle.flash>0)==rumbler);
                for (int k=0;k<35;++k) g.secretStep(Tick);
                assert(g.available(s.item) && !g.puzzle.exhibits[s.item].active());
            }
            unsigned event=g.event;
            for (unsigned k=0;k<s.length;++k) signal(s.code[k]);
            g.secretStep(Tick);
            if (g.event!=event)
                std::fprintf(stderr,"Duplicate or global pattern %s source %u bonus %u\n",
                             sceneFiles[l],s.source,g.puzzle.bonus);
            assert(g.event==event);
            ++tests;
        }
    }
    assert(tests>=25);
    std::printf("OK: %u volume and vibration sequences, partial input and duplicate rejection\n",tests);
}

// Use the packed rooms: the fork has two static contacts, while the QR
// cube carries a whole moving group. Reusing the room must reset both.
void rumblerContacts() {
    unsigned rooms=0;
    for (unsigned l=0;l<LocationCount;++l) {
        auto& r=g.levels[l];
        for (unsigned i=0;i<r.bodyCount;++i) {
            const auto& b=r.bodies[i];
            if (b.actor!=Fork && b.actor!=Qr) continue;
            ++rooms;
            assert(r.info.secrets==1);
            const auto& s=r.secrets[0];
            float top=b.pos.y+(b.actor==Qr ? 1.5f : 0.f);
            for (unsigned view=0;view<4;++view) {
                g.newGame();
                g.history.global|=WorldHistory::Achievement;
                g.progress.hints|=1u<<AntiFound;
                begin(l);
                r.side=view;
                auto& m=g.machines.poses[i];
                auto& p=g.player;
                float x=r.across(b.pos);
                auto* lip=r.supports().nearest(x,top-.001f);
                assert(!m.hidden && lip && lip->solid() && lip->y==top);
                p.pos=b.pos;
                p.pos.y=top;
                p.grounded=true;
                p.motion=lip->motion;
                g.markGround();
                if (view&1) p.hold(r,*lip,x,0);
                for (unsigned k=0;k<s.length;++k) g.noteTurn(s.code[k]==16 ? -1 : 1);
                for (int k=0;k<140;++k) g.tick({});
                assert(g.puzzle.exhibits[s.item].active() && !m.hidden && lip->solid());
                for (int k=0;k<20 && !m.hidden;++k) g.tick({});
                assert(m.hidden && !lip->active() && !p.motion && p.hanging<0);
                if (g.presenting()) assert(p.clip==Victory);
                for (unsigned side=0;side<4;++side) {
                    unsigned removed=0;
                    for (const auto& cell:r.supports(side))
                        if (!cell.shape() && !cell.active()) ++removed;
                    assert(removed==(b.actor==Qr ? 27u : 2u));
                }
                // A save made on the old invisible floor must not put
                // Gomez back there, even on the first frame after load.
                Save mid{};
                mid.capture(g);
                for (int k=0;k<500;++k) g.tick({});
                assert(p.grounded && p.pos.y==top-(b.actor==Qr ? 3.5f : 2.f) && !g.falls);
                mid.restore(g);
                assert(m.hidden && !lip->active() && p.pos.y<top);
                g.newGame();
                begin(l);
                assert(!m.hidden && lip->solid());
            }
        }
    }
    assert(rooms==5);
    std::puts("OK: four forks and moving QR cube, grips, landings and save reloads");
}

void inventory() {
    g.newGame();
    unsigned bits=0,whole=0,chests=0,inside=0,anti=0;
    for (unsigned l=0;l<LocationCount;++l) {
        if (!reachable[l]) continue;
        begin(l);
        auto& r=g.room();
        for (unsigned i=0;i<r.info.items;++i) {
            auto& item=r.items[i];
            if (item.kind==Chest) {
                ++chests;
                inside+=item.actor()==WholeCube;
                g.player.pos=item.pos;
                g.player.pos.y-=.46875f;
                g.player.grounded=true;
                g.player.background=false;
                r.side=(item.side+1)&3;
                assert(g.chest()!=int(i));
                r.side=item.side;
                assert(g.chest()==int(i));
                g.pending=0;
                Input interact{};
                interact.interact=true;
                assert(g.adventureStep(interact,Tick) && g.effect==Reward::Chest);
                finishReward();
                assert(g.chest()!=int(i));
            } else {
                // Check the save ledger separately from how a puzzle
                // becomes solvable. Never use these masks for a replay.
                bits+=item.kind==GoldBit;
                whole+=item.kind==WholeCube;
                if (item.kind==AntiCube) ++anti;
                if (!g.taken(i)) g.collect(i);
            }
            assert(g.taken(i) && !g.available(i));
        }
    }
    assert(bits==128 && whole==14 && inside==2 && chests==24 && anti==32);
    assert(g.inventory.bits==256 && g.inventory.anti==31);
    assert(g.inventory.maps==9 && g.inventory.mapMask==511);
    assert(g.inventory.artifacts==4 && g.inventory.artifactMask==15 && g.inventory.hearts==3);
    begin(World);
    constexpr uint8_t sequence[]={32,32,16,32,32,16,16,16};
    for (auto c:sequence) g.checkSecret(c);
    assert(g.puzzle.waitingBonus==WorldHistory::Achievement && !g.puzzle.bonus);
    g.player.grounded=true;
    g.player.background=true;
    g.secretStep(Tick);
    assert(!g.puzzle.bonus);
    g.player.background=false;
    g.secretStep(Tick);
    assert(g.puzzle.bonus==WorldHistory::Achievement && g.inventory.anti==31);
    assert(g.puzzle.exhibits[16].locked());
    for (int k=0;k<145;++k) g.secretStep(Tick);
    assert(!g.puzzle.exhibits[16].active());
    g.player.pos=g.puzzle.bonusPos;
    g.player.pos.y-=.46875f;
    g.checkItems();
    finishReward();
    assert(g.inventory.anti==32 && g.inventory.cubes()==64);
    for (auto c:sequence) g.checkSecret(c);
    assert(!g.puzzle.bonus);
    Save snap{};
    snap.capture(g);
    auto inv=g.inventory;
    snap.restore(g);
    assert(!std::memcmp(&inv,&g.inventory,sizeof(inv)));
    assert(g.inventory.cubes()==64 && g.doorCubes()==64);
    std::puts("OK: 128 bits, 14 loose + 2 chest cubes, 32 unique anti-cubes, 3 hearts, 9 maps, 4 artifacts and restore");
}

void legacy() {
    char folder[]="/tmp/fez-legacy-XXXXXX";
    assert(mkdtemp(folder));
    constexpr unsigned bytes=(3*MaxLevels+MaxLevels/32+1+13)*4;
    g.newGame();
    begin(Parlor);
    for (unsigned i=0;i<g.room().info.items;++i)
        if (g.room().items[i].kind==AntiCube) g.progress.collected[Parlor]|=1u<<i;
    g.recount();
    Save snap{};
    snap.capture(g);
    std::vector<uint8_t> data(16+bytes,0);
    std::memcpy(data.data(),"F3S2",4);
    data[4]=1;
    std::memcpy(data.data()+12,&snap,bytes);
    uint32_t sum=crc32(data.data(),data.size()-4);
    std::memcpy(data.data()+data.size()-4,&sum,4);
    auto path=std::string(folder)+"/slot1.a";
    auto* f=std::fopen(path.c_str(),"wb");
    assert(f && fwrite(data.data(),1,data.size(),f)==data.size() && !fclose(f));
    Store store{};
    store.load(folder);
    assert(store.slots[0].used() && !store.corrupt[0]);
    store.slots[0].restore(g);
    assert(g.location==Parlor && g.inventory.anti==1);
    begin(AreaZuHouseQr);
    for (unsigned i=0;i<g.room().info.items;++i)
        if (g.room().items[i].kind==AntiCube) assert(g.taken(i) && !g.available(i));
    assert(!std::remove(path.c_str()) && !rmdir(folder));
    std::puts("OK: F3S2 migration, preserved parlor QR and no duplicate in Zu");
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    std::setbuf(stdout,nullptr);
    load(argv[1]);
    graph();
    facadeContacts();
    farawayViews(argv[1]);
    doors();
    passages();
    crypt();
    codes();
    rumblerContacts();
    inventory();
    legacy();
    startingHours();
    walkRunTiming();
    cameraTurns();
    mineResume();
}
