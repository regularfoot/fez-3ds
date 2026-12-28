// Run the same scene probes on the host and in the standalone 3DS build.
#include "approach.hpp"
#include "mine_checks.inc"
#include "footing.hpp"
#include "handling_checks.inc"
#include "grip_checks.inc"
#include "motion_checks.inc"
#include "lower_checks.inc"
#include "item_checks.inc"
#include "landing_checks.inc"

// The straight pull frames already contain the rise. Use the actual bottom
// opaque row of the last cel to check contact independently of the anchor.
static bool straightPull(Game& g,const Platform& t,bool reverse) {
    auto& r=g.room();
    auto& p=g.player;
    Player saved=p;
    unsigned side=r.side;
    p=Player{};
    p.hold(r,t,(t.lo+t.hi)*.5f,0);
    if (reverse) {
        r.side^=2;
        p.rotateGrip(r);
    }
    Input in{};
    in.climb=1;
    bool ok=p.ledgeStep(r,in,Tick) && p.clip==(reverse ? PullFront : Hoist);
    float base=g.hero().y;
    unsigned frames=0;
    bool contact=false;
    for (unsigned tick=0;p.pulling() && tick<120;++tick) {
        if (fabsf(g.hero().y-base)>.0001f) ok=false;
        frames|=1u<<p.frameIndex;
        if (p.frameIndex+1==r.count(p.clip)) {
            const auto& cel=r.cel(p.clip,p.frameIndex);
            auto& f=cel.frame;
            const auto* src=gomez.pixels.data+cel.offset;
            int row=int(f.h)-1;
            for (;row>=0;--row) {
                unsigned x=0;
                while (x<f.w && !(gomez.palette[src[row*f.w+x]]&255)) ++x;
                if (x<f.w) break;
            }
            contact=row>=0 && fabsf(g.hero().y+(f.h-1-row)/16.f-t.y)<.0001f;
        }
        p.ledgeStep(r,{},Tick);
    }
    ok=ok && frames==127 && contact && p.grounded && p.clip==Idle &&
       fabsf(g.hero().y-t.y)<.0001f;
    p=saved;
    r.side=side;
    return ok;
}

static int physicsChecks(Game& g,FILE* log) {
#ifdef FEZ_PHYSICS_TEST
    fprintf(log,"launch=%s application=%lu heap=%lu linear=%lu freeLinear=%lu\n",
            envIsHomebrew() ? "homebrew" : "installed",
            (unsigned long)osGetMemRegionSize(MEMREGION_APPLICATION),
            (unsigned long)envGetHeapSize(),(unsigned long)envGetLinearHeapSize(),
            (unsigned long)linearSpaceFree());
#endif
    unsigned jumps=0,misses=0,rooms=0;
    // Exposed edges underneath projections, narrow stairs and interior props.
    static constexpr struct {
        unsigned level,side;
        float x,y,depth;
    } contacts[]={
        {World,0,33.999f,26,35.5f}, {World,1,-37.001f,38,33.5f},
        {World,2,-38.001f,30,-34.5f}, {World,3,36.001f,26,-34.5f},
        {Waterfall,1,-13.999f,31,19.5f}, {AreaLava,2,-17.999f,41,-15.5f},
        {AreaNuzuDorm,1,-11.5f,1.4375f,9.875f},
        {AreaZuLibrary,0,24.6885f,38.125f,27.0625f},
        {Parlor2D,1,-1.9385f,1.625f,16.125f},
        {AreaLibraryInterior,3,26.251f,7.25f,-13.25f}
    };
    unsigned joints=0,visible=0,errorsAtWall=0,green=0;
    unsigned tested=0,shifted=0;
    unsigned pulls=0,pullErrors=0,flowerJumps=0,flowerErrors=0;
    for (unsigned l=0;l<LocationCount;++l) {
#ifdef __3DS__
        if (!aptMainLoop()) return -1;
        hidScanInput();
        if (hidKeysDown()&KEY_START) return -1;
        if (!(l%8)) storage::loading(94+3*l/LocationCount);
#endif
        g.newGame();
        g.location=l;
        g.entry=0;
        g.fez=g.dotDone=g.metElder=g.mailRead=true;
        g.flow.screen=Screen::Play;
        g.page=-1;
        g.pending=0;
        g.reset();
        auto& r=g.room();
        unsigned count=0;
        for (unsigned s=0;s<4;++s) {
            r.side=s;
            for (const auto& c:contacts) {
                if (l!=c.level || s!=c.side) continue;
                Player p{};
                ++tested;
                if (!landOn(r,p,c.x,c.y,c.depth) || fabsf(r.depth(p.pos)-c.depth)>.003f ||
                    !jumpInPlace(r,p) || !p.grounded || fabsf(p.pos.y-c.y)>.001f ||
                    fabsf(r.depth(p.pos)-c.depth)>.003f || fabsf(r.across(p.pos)-c.x)>.001f) {
                    ++shifted;
                    fprintf(log,"FAIL footing %s.%u x=%.4f y=%.4f z=%.4f end=%.4f,%.4f,%.4f\n",
                            sceneFiles[l],s,c.x,c.y,c.depth,r.across(p.pos),p.pos.y,r.depth(p.pos));
                }
            }
            auto plane=r.supports();
            // Look for internal joints independently of whether the lower
            // tile survived as a floor. A positive-only landing sweep would
            // silently accept the extra platform as a valid destination.
            auto brick=[](const Platform& t) {
                return (t.kind==1 || t.kind==2) && !t.motion && !t.shape() &&
                       !t.thin() && !t.maskOnly() && !t.harmful() && t.height==16 &&
                       t.thickness==32 && t.hi-t.lo==1 && t.active();
            };
            for (const auto& t:plane) {
                if (!brick(t)) continue;
                float x=t.lo+.5f;
                for (const auto& u:plane.contacts(x,x)) {
                    if (u.lo!=t.lo || u.depth!=t.depth || u.bottom()!=t.y ||
                        u.surface!=t.surface || !brick(u)) continue;
                    ++joints;
                    if (r.info.liquid==Sewer) ++green;
                    // An authored non-solid backdrop above a real ledge is
                    // legal. Two stacked solid tops must never survive.
                    bool bad=t.solid() && u.kind==1;
                    if (!t.solid() && plane.nearest(x,t.y-.001f)==&t) {
                        ++visible;
                        const float probes[]={t.lo+.001f,x,t.hi-.001f};
                        for (float probe:probes)
                            if (plane.nearest(probe,t.y-.001f)==&t &&
                                plane.floorAt(probe,t.y-.001f,t.depth,t.y)) bad=true;
                    }
                    if (bad && ++errorsAtWall<=12)
                        fprintf(log,"FAIL joint %s.%u x=%g y=%g depth=%g k=%u/%u mat=%u\n",
                                sceneFiles[l],s,x,t.y,t.depth,t.kind,u.kind,t.surface);
                    break;
                }
            }
            if (l==World && s==2) {
                // Jump from the clothesline towards the right end of the
                // flower ledge. A second lip seven triles behind it has
                // exactly the same projected position.
                constexpr float starts[]={-33.3f,-33.1f,-32.9f};
                for (float start:starts) {
                    Player p{};
                    p.pos=r.point(start,42,-28.5f);
                    p.grounded=p.left=true;
                    p.pose(Idle);
                    bool caught=false,ok=true;
                    for (int tick=0;tick<110;++tick) {
                        Input in{};
                        in.jump=tick==2;
                        in.jumpHeld=tick>=2 && tick<27;
                        in.move=!caught && tick>=2 && tick<=42 ? -1.f : 0.f;
                        in.climb=caught ? 1.f : 0.f;
                        p.tick(r,in,Tick);
                        if (p.hanging>=0) caught=true;
                        if (caught && (p.background || r.depth(p.pos)<-30)) ok=false;
                    }
                    ++flowerJumps;
                    if (!ok || !caught || !p.grounded || fabsf(p.pos.y-45)>.001f) {
                        ++flowerErrors;
                        fprintf(log,"FAIL flower ledge start=%g y=%g depth=%g\n",
                                start,p.pos.y,r.depth(p.pos));
                    }
                }
            }
            if (l==Village || l==World || l==Nature) {
                for (const auto& t:plane) {
                    if (!t.solid() || t.hi-t.lo<1 || t.motion || t.halfDepth()<=0) continue;
                    for (int reverse=0;reverse<2;++reverse) {
                        ++pulls;
                        if (!straightPull(g,t,reverse)) {
                            ++pullErrors;
                            fprintf(log,"FAIL pull %s.%u reverse=%d\n",sceneFiles[l],s,reverse);
                        }
                    }
                    break;
                }
            }
            // Sample a clear, static takeoff in each available projection.
            // Avoid submerged, moving, obstructed and narrow surfaces.
            for (const auto& p:plane) {
                if (!p.solid() || p.shape() || p.motion || p.thin() || p.harmful() ||
                    p.hi-p.lo<1 || (r.info.liquid!=Dry && p.y<=r.water)) continue;
                float x=(p.lo+p.hi)*.5f;
                if (plane.nearest(x,p.y-.01f)!=&p || plane.nearest(x,p.y+.01f) ||
                    plane.nearest(x,p.y+1.01f) || plane.nearest(x,p.y+2.01f)) continue;
                Player player{};
                player.pos=r.point(x,p.y,p.depth);
                player.grounded=true;
                player.pose(Idle);
                player.tick(r,{},Tick);
                if (!player.grounded || fabsf(player.pos.y-p.y)>.001f) continue;
                bool rose=false;
                // Allow a full arc even at one-quarter gravity (Pyramid).
                for (int frame=0;frame<240;++frame) {
                    Input in{};
                    in.jump=frame==0;
                    in.jumpHeld=frame<8;
                    player.tick(r,in,Tick);
                    rose|=player.pos.y>p.y+.01f;
                    if (player.grounded && rose) break;
                }
                ++count;
                if (!rose || !player.grounded || player.pos.y<p.y-.001f) {
                    ++misses;
                    fprintf(log,"FAIL jump %s side=%u x=%.3f y=%.3f z=%.3f end=%.3f rose=%d\n",
                        sceneFiles[l],s,x,p.y,p.depth,player.pos.y,rose);
                }
                break;
            }
        }
        jumps+=count;
        rooms+=count!=0;
        fprintf(log,"scene=%s jumps=%u\n",sceneFiles[l],count);
        if (!(l%16)) fflush(log);
    }
    fprintf(log,"scenes=%u withFloor=%u jumps=%u failed=%u\n",unsigned(LocationCount),rooms,jumps,misses);
    fflush(log);
    fprintf(log,"footing cases=%u failed=%u\n",tested,shifted);
    int failed=misses+(!jumps)+shifted+(tested!=sizeof contacts/sizeof *contacts);
    fprintf(log,"flower jumps=%u failed=%u\n",flowerJumps,flowerErrors);
    failed+=flowerErrors+(flowerJumps!=3);
    fprintf(log,"straight pulls=%u failed=%u\n",pulls,pullErrors);
    failed+=pullErrors+(!pulls);
    const auto tower=g.levels[AreaPyramid].supports(3);
    unsigned seams=0;
    constexpr float edges[]={20.01f,21.99f};
    constexpr int heights[]={92,111};
    for (float x:edges) {
        for (int y:heights) {
            const auto* wall=tower.nearest(x,y-.01f);
            seams+=!wall || wall->solid() || tower.floorAt(x,y-.01f,-20.5f,float(y));
        }
    }
    seams+=!tower.floorAt(24.5f,90.99f,-24.5f,91);
    auto& sewer=g.levels[AreaSewerHub];
    // Jump towards each suspended ladder from both edge-on views. A grip
    // must survive holding the same direction, and release on a new jump.
    unsigned ladderJumps=0,ladderErrors=0;
    for (unsigned i=0;i<sewer.info.climbs;++i) {
        const auto& c=sewer.climbs[i];
        if (c.vine()) continue;
        for (unsigned edge=1;edge<=3;edge+=2) {
            sewer.side=(c.side()+edge)&3;
            auto plane=sewer.supports();
            g.bands.select(plane.data,plane.size);
            float toward=edge==1 ? 1.f : -1.f;
            Vec3 at=Room::unproject(c.side(),(c.lo+c.hi)*.5f,c.bottom+.1f,c.depth);
            Player p{};
            p.pos=at;
            bool ok=p.nearbyClimb(sewer,0,-toward)<0 && p.nearbyClimb(sewer,0,0)<0 &&
                    p.nearbyClimb(sewer,1)==int(i);
            p.background=true;
            p.pos=sewer.point(sewer.across(at),at.y,sewer.depth(at)-2);
            ok=ok && p.nearbyClimb(sewer,0,toward)<0;
            p.background=false;
            p.pos=at;
            p.grounded=true;
            ok=ok && p.nearbyClimb(sewer,0,toward)<0;
            p.pos=sewer.point(sewer.across(at)-toward*.95f,at.y,sewer.depth(at));
            p.departure=p.pos.y;
            p.launch(1);
            Input in{};
            in.move=toward;
            in.jumpHeld=true;
            for (int tick=0;tick<22 && p.climbing<0;++tick) p.tick(sewer,in,Tick);
            for (int tick=0;tick<3;++tick) p.tick(sewer,in,Tick);
            ok=ok && p.climbing==int(i) && !p.grounded && p.clip==ClimbSide;
            float start=p.pos.y;
            in={};
            in.climb=1;
            p.tick(sewer,in,Tick);
            ok=ok && p.climbing==int(i) && p.pos.y>start;
            in={};
            in.jump=true;
            p.tick(sewer,in,Tick);
            ++ladderJumps;
            if (!ok || p.climbing>=0 || p.grounded || p.vertical<=0) {
                ++ladderErrors;
                fprintf(log,"FAIL sewer_hub ladder=%u side=%u y=%.3f\n",i,sewer.side,start);
            }
        }
    }
    fprintf(log,"side ladder jumps=%u failed=%u\n",ladderJumps,ladderErrors);
    failed+=ladderErrors+(ladderJumps!=4);
    sewer.side=0;
    auto front=sewer.supports();
    g.bands.select(front.data,front.size);
    for (int y=28;y<=30;++y) {
        Player p{};
        if (landOn(sewer,p,6.5f,float(y),11.5f)) {
            ++errorsAtWall;
            fprintf(log,"FAIL sewer_hub brick landing y=%d\n",y);
        }
    }
    // The old shortcut to door 3 latched onto a brick joint on tick 43.
    // Play its approach and require a real jump back to the original floor.
    testpad::arrival(g,AreaSewerHub,1);
    unsigned lastButton=0;
    bool grabbedWall=false;
    float high=g.player.pos.y;
    for (unsigned tick=0;tick<85;++tick) {
        unsigned key=tick<10 ? testpad::Left : tick<30 ? testpad::Left|testpad::A :
                     tick<45 ? testpad::Right : tick<65 ? testpad::Left|testpad::A : 0;
        g.tick(testpad::decode(key,lastButton));
        lastButton=key;
        high=fmaxf(high,g.player.pos.y);
        grabbedWall|=g.player.hanging>=0 || g.player.pulling();
    }
    bool clearWall=!grabbedWall && !g.falls && high>36 && g.player.grounded &&
                   fabsf(g.player.pos.y-34)<.001f;
    fprintf(log,"sewer_hub brick jump peak=%.3f floor=%.3f grabbed=%d failed=%d\n",
            high,g.player.pos.y,grabbedWall,!clearWall);
    failed+=!clearWall;
    fprintf(log,"pyramid contacts=5 failed=%u\n",seams);
    failed+=seams;
    fprintf(log,"joints=%u visible=%u sewer=%u failed=%u\n",joints,visible,green,errorsAtWall);
    failed+=errorsAtWall+(!visible)+(!green);
    // Turn the valve using the normal controller path. Keep X held until
    // the script expires and sample a floating group throughout the drain.
    g.newGame();
    g.location=AreaSewerStart;
    g.entry=0;
    g.fez=g.dotDone=g.metElder=g.mailRead=true;
    g.flow.screen=Screen::Play;
    g.page=-1;
    g.pending=0;
    g.reset();
    g.player.pose(Idle);
    g.lockDoor=false;
    auto& r=g.room();
    int valve=-1,raft=-1;
    for (unsigned j=0;j<r.bodyCount;++j) {
        if (valve<0 && r.bodies[j].actor==Valve) valve=j;
        if (raft<0 && r.bodies[j].actor==Raft) raft=j;
    }
    bool moving=false,settled=false;
    if (valve>=0 && raft>=0) {
        auto center=r.bodies[valve].pivot;
        g.player.pos=r.point(r.across(center),center.y-1.5f,r.depth(center)+1);
        g.player.grounded=true;
        r.water=24.5f;
        for (int k=0;k<290;++k) {
            Input input{};
            input.interactHeld=true;
            input.interact=k==0;
            input.turn=k==43 ? -1 : 0;
            g.tick(input);
            if (k==175) {
                float y=g.machines.poses[raft].center(r.bodies[raft]).y;
                moving=g.machines.handle==valve && r.water<24 && r.water>21.5f &&
                       fabsf(y-r.water+.3125f)<.1f;
                fprintf(log,"held water=%.3f raft=%.3f\n",r.water,y);
            }
        }
        settled=fabsf(r.water-21.5f)<.002f && g.machines.handle==valve;
    }
    fprintf(log,"valve moving=%d settled=%d final=%.3f\n",moving,settled,r.water);
    failed+=!moving || !settled;
    failed+=checks(g,log);
#ifdef FEZ_PHYSICS_TEST
#include "../build/approaches.inc"
    unsigned errors=0,ticks=0;
    constexpr unsigned count=sizeof(routes)/sizeof(*routes);
    for (unsigned i=0;i<count;++i) {
        if (!aptMainLoop()) return -1;
        hidScanInput();
        if (hidKeysDown()&KEY_START) return -1;
        if (!(i%16)) {
            storage::loading(97+3*i/count);
            fprintf(log,"route=%u/%u\n",i,count);
            fflush(log);
        }
        const auto& route=routes[i];
        const auto& level=g.levels[route.level];
        testpad::RouteProgress progress{route.level,viaRooms+route.via,route.steps};
        unsigned held=0;
        bool ok=route.entry<level.info.portals &&
                route.index<(route.goal=='i' ? level.info.items : level.info.portals);
        if (ok) {
            testpad::arrival(g,route.level,route.entry);
            ok=!testpad::reached(g,route.goal,route.index);
        }
        for (unsigned j=0;ok && j<route.count;++j) {
            const auto& move=moves[route.first+j];
            for (unsigned k=0;ok && k<move.ticks;++k) {
                g.tick(testpad::decode(move.mask,held));
                held=move.mask;
                ++ticks;
                ok=progress.advance(g);
            }
        }
        if (!ok || !progress.complete(g,route.level) || !testpad::reached(g,route.goal,route.index)) {
            fprintf(log,"diverged %s %c%u from %u at %.3f,%.3f,%.3f side %u\n",
                    sceneFiles[route.level],route.goal,route.index,route.entry,
                    g.player.pos.x,g.player.pos.y,g.player.pos.z,unsigned(g.room().side));
            ++errors;
        }
    }
    fprintf(log,"routes=%u ticks=%u diverged=%u\n",count,ticks,errors);
    failed+=errors;
#endif
    failed+=handlingChecks(g,log);
    failed+=gripChecks(g,log);
    failed+=motionChecks(g,log);
    failed+=lowerChecks(g,log);
    failed+=itemChecks(g,log);
    failed+=landingChecks(g,log);
    fprintf(log,"physics failed=%d\n",failed);
    return failed;
}
