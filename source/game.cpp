#include "room.hpp"
#include "audio.hpp"
#include <time.h>
#include <sys/time.h>

namespace fez {

bool Game::linked() const {
    for (unsigned i=0; i<LocationCount; ++i) {
        const auto& level=levels[i];
        const auto& h=level.info;
        if (level.lesserGate() && (!levels[level.warpTarget].hasGate() ||
                                   levels[level.warpTarget].lesserGate())) return false;
        for (unsigned j=0;j<h.tunnels;++j) {
            const auto& t=level.tunnels[j];
            if (!t.pipe()) continue;
            const auto& to=levels[t.destination()];
            unsigned exits=0;
            for (unsigned k=0;k<to.info.tunnels;++k)
                exits+=to.tunnels[k].pipe() && to.tunnels[k].destination()==i;
            if (exits!=1) return false;
        }
        if (level.standalone() && h.location==i && !h.portals) continue;
        if (h.location!=i || !h.portals || h.target!=level.doors[0].target ||
            h.door!=level.doors[0].id || h.targetDoor!=level.doors[0].targetDoor) return false;
        for (unsigned j=0;j<h.portals;++j) {
            const auto& d=level.doors[j];
            const auto& destination=levels[d.target];
            int to=destination.entrance(d.targetDoor);
            if (to<0) return false;
            // TREE and GRAVE_CABIN are joined by a one-way interior on
            // each side of the tree. Neither cabin is a dead end.
            unsigned back=i==AreaWaterfallAlt ? unsigned(Waterfall) : i;
            if (d.id==0) {
                if (i==AreaTree) back=AreaGraveCabin;
                if (i==AreaGraveCabin) back=AreaTree;
                if (i==AreaCabinInteriorA) back=AreaCabinInteriorB;
                if (i==AreaCabinInteriorB) back=AreaCabinInteriorA;
            }
            if (destination.doors[to].target!=back || destination.doors[to].targetDoor!=d.id) return false;
            bool supported=false;
            for (const auto& p:level.supports(d.side)) {
                if (!p.solid() || d.center()<p.lo || d.center()>=p.hi) continue;
                supported|=fabsf(d.bottom-p.base)<.001f;
                if (p.motion) {
                    const auto& m=level.motions[p.motion-1];
                    for (unsigned k=0;k<m.count;++k)
                        supported|=fabsf(d.bottom-p.base-m.steps[k].lift)<.001f;
                }
            }
            // The doorway only lines up after the two pivot walls turn.
            if (i==AreaPivotThree && d.id==1)
                for (const auto& p:level.supports((d.side+1)&3))
                    if (p.solid() && d.bottom==p.base && p.lo<=14.5f && p.hi>14.5f) supported=true;
            if (!supported) return false;
        }
    }
    return true;
}

void Game::reset(bool sameVisit) {
    if (location==House || location==House3D || endingHouse() || entry>=room().info.portals) entry=0;
    portal=entry;
    crypt={};
    clearSceneState(sameVisit);
    room().side=room().info.portals ? room().doors[entry].side : room().front();
    player.reset(room());
    if (entry) player.pos=room().doorway(entry);
    phase=Playing;
    phaseTime=fade=turnTime=0;
    turnDir=queuedTurn=0;
    camera=room().info.focus;
    if (room().outside() && (entry || (room().info.flags&(4|16)) || location==AreaMineWrap))
        camera=room().point(room().across(player.pos),player.pos.y+1.5f,
                                                       room().depth(player.pos));
    lockDoor=room().outside();
    enter(Act::Free);
    if (location==AreaHexRebuild) {
        room().side=1;
        player.pos={0,-Player::Height*.5f,0};
        camera={0,.125f,0};
    }
    markGround();
}

// A wall can push the player just outside a rotating body's depth while
// its projected top still supports his feet. Its phase resets on load.
static bool transientFloor(const Room& room,const Player& player) {
    if (!room.shapeCount) return false;
    auto plane=room.collision(player.background);
    float x=room.across(player.pos)*(player.background ? -1.f : 1.f);
    float depth=room.depth(player.pos)*(player.background ? -1.f : 1.f);
    for (const auto& p:plane.contacts(x-Player::Radius,x+Player::Radius)) {
        if (!p.shape() || !p.solid() || p.hi<x-Player::Radius ||
            fabsf(p.y-player.pos.y)>.0125f) continue;
        auto actor=room.bodies[room.shapes[p.shape()-1].body].actor;
        if ((actor==SpinBlock || actor==RotatingGroup) && plane.supportsFeet(p,x,depth))
            return true;
    }
    return false;
}

void Game::markGround() {
    safe=player.pos;
    safeSide=room().side;
    safeBackground=player.background;
    safeTime=0;
    if (!checkpoint.ready) rememberCheckpoint();
}

void Game::rememberCheckpoint() {
    checkpoint={safe,safeSide,safeBackground,true};
}

void Game::respawn(bool restart) {
    holes.captive=-1;
    if (machines.hand.index>=0) { releaseBlock(false); machines.hand={}; }
    machines.injury=0;
    ++falls;
    looking=false;
    if (restart && checkpoint.ready) {
        // A submerged last foothold cannot be used for a short respawn.
        // Recreate the visit at its entry or the scripted upper landing.
        auto anchor=checkpoint;
        reset(true);
        room().side=anchor.side;
        player.pos=anchor.pos;
        player.background=anchor.behind;
        player.pose(Idle);
        settleWater();
        entryActions();
        markGround();
        rememberCheckpoint();
        camera=anchor.pos;
        camera.y+=1.5f;
        reloadFade=1.5f;
        return;
    }
    if (location==Village || !room().outside()) {
        // A death is still the same visit, including any black holes.
        reset(true);
    } else {
        room().side=safeSide;
        player=Player{};
        player.pos=safe;
        player.background=safeBackground;
        player.pose(Idle);
        camera=safe;
        camera.y+=1.5f;
        turnDir=queuedTurn=0;
        lockDoor=true;
    }
    recovery=.42f;
}

void Game::moveEnvironment(float dt) {
    auto& r=room();
    if (!r.info.motions) return;
    float before=motionTime;
    motionTime+=dt;
    float was=r.offsets[player.motion];
    unsigned grip=player.climbing<0 ? 0 : r.climbs[player.climbing].motion();
    float held=r.offsets[grip];
    r.movePlatforms(motionTime,true);
    if (grip) player.pos.y+=r.offsets[grip]-held;
    // Watchers already carried their riders in watchStep. Their last
    // upward displacement also contributes momentum on release.
    float delta=player.motion ? r.offsets[player.motion]-was : machines.watchLift;
    player.releaseDelta=0;
    if (player.groundDelta>0 && delta==0 && player.hanging<0 && player.climbing<0 &&
        !player.pulling() && !player.swimming())
        player.releaseDelta=player.groundDelta;
    player.groundDelta=player.grounded ? delta : 0;
    if (player.motion) {
        player.pos.y+=delta;
        player.hoistFrom.y+=delta;
        player.hoistTo.y+=delta;
    }
    for (unsigned i=0;i<r.info.motions;++i) {
        const auto& m=r.motions[i];
        if (!m.piston() || motionTime<m.offset) continue;
        // A piston sounds once per stroke, after its start delay. Both
        // motion and the cue use the original segment times and offsets.
        float span=m.duration();
        float t=fmodf(motionTime-m.offset,span);
        float prev=before<m.offset || !before ? -dt : fmodf(before-m.offset,span);
        if (prev>t) prev-=span;
        float start=0;
        for (unsigned j=0;j<m.count;++j) {
            const auto& s=m.steps[j];
            float hit=start+s.before;
            start+=s.duration();
            if (!(prev<hit && hit<=t)) continue;
            Vec3 at{};
            unsigned count=0;
            for (unsigned k=0;k<r.rotatingStart[0];++k) {
                const auto& p=r.platforms[r.movable[k]];
                if (p.motion!=i+1) continue;
                at.x+=(p.lo+p.hi)*.5f;
                at.y+=p.y-p.height/32.f;
                at.z+=p.depth;
                ++count;
            }
            if (count) {
                at.x/=count; at.y/=count; at.z/=count;
                playAt(s.lift>=2 ? audio::Sound::Piston : audio::Sound::PistonSetBack,at);
            }
        }
    }
}

uint32_t Game::calendar() const {
    if (replayEpoch) return replayEpoch+uint32_t(playTime);
    const auto now=time(nullptr);
    return now>0 ? uint32_t(now) : 0;
}

float Game::clockSeconds() const {
    // The four faces share the same reading. Preserve sub-second motion
    // and take replays from the diagnostic clock, including lid closures.
    uint32_t now;
    float fraction=0;
    if (replayEpoch) {
        now=calendar();
        fraction=playTime-floorf(playTime);
    } else {
        struct timeval tv{};
        if (!gettimeofday(&tv,nullptr) && tv.tv_sec>0) {
            now=uint32_t(tv.tv_sec);
            fraction=float(tv.tv_usec)*.000001f;
        } else now=calendar();
    }
    return now>=history.created ? float((now-history.created)%604800)+fraction : 0;
}

void Game::newGame() {
    progress={};
    history={};
    history.created=replayEpoch ? replayEpoch : calendar();
    inventory={};
    collector={};
    location=House;
    entry=portal=0;
    elapsed=clock=playTime=0;
    dotLight={};
    transitions=falls=turns=event=0;
    sun={};
    mailRead=metElder=fez=dotDone=false;
    progress.visit(House);
    reset();
    change();
}

void Game::resume(bool tutorialDone) {
    levels[Village].side=levels[Village].front();
    location=House3D;
    fez=true;
    dotDone=tutorialDone;
    progress.visit(House3D);
    if (tutorialDone) progress.visit(World);
    reset();
    change();
}

void Game::beginDoor(unsigned index) {
    looking=false;
    tutorial.show(Label::None);
    portal=index;
    player.pos=crypt.from>=0 ? room().doorway(room().passages[crypt.from]) : room().doorway(index);
    player.left=false;
    player.speed=player.vertical=0;
    player.pose(EnterDoor);
    if (hasLandscapes && crypt.from<0 && room().doors[index].far()) {
        const auto& target=levels[room().doors[index].target];
        // Pull back to the authored framing to bring even off-screen
        // landmarks into view, then fly back to the chosen field scale.
        fade=0;
        faraway={zoom(),float(room().zoom()),target.fieldZoom(flow.store.worldScale)};
    }
    phase=Leaving;
    phaseTime=0;
    lockDoor=true;
}

bool Game::useCrypt() {
    int index=player.cryptDoor(room());
    if (index<0 || (index==14-2 && crypt.steps==3)) return false;
    // Each false door leads back into the crypt at another randomly
    // selected door. The sequence tracks the source, never the arrival.
    unsigned n=unsigned(machines.chance()*(Room::CryptCount-1));
    n%=Room::CryptCount-1;
    crypt.from=index;
    crypt.to=int(n)+(int(n)>=index);
    lockDoor=true;
    portal=0;
    looking=false;
    tutorial.show(Label::None);
    phaseTime=0;
    phase=Approaching;
    return true;
}

void Game::emergeCrypt() {
    static constexpr unsigned path[]={12,36,42};
    const auto& from=room().passages[crypt.from];
    const auto& to=room().passages[crypt.to];
    crypt.steps=crypt.steps<3 && from.id==path[crypt.steps] ? crypt.steps+1 : 0;
    crypt.from=crypt.to=-1;
    clearSceneState();
    entry=portal=0;
    room().side=to.side;
    player=Player{};
    player.pos=room().doorway(to);
    player.pose(ExitDoor);
    camera=player.pos;
    camera.y+=1.5f;
    markGround();
    phase=Arriving;
    fade=1;
    ++transitions;
}

// DefaultCameraManager.TransitionSpeed for normal gravity. A half turn
// has a 1.5 time multiplier. TotalStep is quadratic ease-out, while the
// view direction follows the three-point Vector3 spline.
static float turnStep(float time,int dir) {
    float u=1-bounded(time/(dir==2 ? .675f : .45f));
    return 1-u*u;
}

static float cameraTurn(float time,int dir) {
    if (!dir) return 0;
    float t=turnStep(time,dir);
    bool second=t>.5f;
    float s=2*(second ? 1-t : t), ss=s*s;
    float x=dir==2 ? 1 : .70710678f,z=dir==2 ? 0 : .70710678f;
    float b=.5f*s+ss*(2-1.5f*s);
    float c=.5f*ss*(s-1);
    float a=1-b-c;
    float angle=atan2f(b*x+(dir==2?0:c),a+b*z+(dir==2?-c:0))*float(2/M_PI);
    if (second) angle=(dir==2?2:1)-angle;
    return dir<0 ? -angle : angle;
}

bool Game::canRotate() const {
    if (sight.active) return false;
    if (flow.screen!=Screen::Play || phase!=Playing || !fez || page>=0) return false;
    if (act==Act::FirstTurn) return !turning();
    if (location==AreaZu4Side) {
        for (unsigned i=0;i<room().bodyCount;++i)
            if (room().bodies[i].actor==SuckBlock && machines.poses[i].stage==2) return false;
    }
    return !cinematic() && !machines.locked() && room().rotatable() && player.turnAllowed();
}

float Game::angle() const {
    if (effect==Reward::Chest) return room().side+4*lidStep();
    if (act==Act::DotSpiral) return tour.angle;
    float extra=act==Act::Matrix || act==Act::Shatter ? 4*ritual.orbit : 0;
    return room().side+cameraTurn(turnTime,turnDir)+extra+machines.turn;
}

float Game::drawAngle() const {
    // The scripted chest spin, Dot's orbit and mechanical motion each
    // have their own clock. Interpolate only ordinary camera turns.
    if (effect==Reward::Chest || act==Act::DotSpiral) return angle();
    float extra=act==Act::Matrix ? 4*ritual.orbit : act==Act::Shatter ? 4*ritual.faults.orbit : 0;
    return room().side+viewTurn+extra+machines.turn;
}

void Game::turn(int direction, float dt) {
    if (!turning()) {
        if (!direction && !queuedTurn) return;
        turnDir=direction ? direction : queuedTurn;
        looking=false;
        turnTime=0;
        queuedTurn=0;
    } else if (direction && act==Act::Free) queuedTurn=direction;
    turnTime+=dt;
    if (turnTime<.45f) return;
    auto& r=room();
    if (player.carrying && machines.hand.index>=0) {
        auto& m=machines.poses[machines.hand.index];
        m.quarter=(m.quarter+turnDir+4)&3;
        m.angle.y=float(M_PI/2)*m.quarter;
    }
    r.side=(int(r.side)+turnDir+4)%4;
    viewTurn-=turnDir;
    if (act==Act::Free) noteTurn(turnDir);
    ++turns;
    turnTime=0;
    turnDir=0;
    if (act==Act::FirstTurn) return;

    // Rotate the basis, not the player. A supported position must still use
    // its original block depth even if a different ledge is now in front.
    auto& p=player;
    p.speed=0;
    p.determineBackground(r);
    if (p.climbing>=0 || p.hanging>=0) p.rotateGrip(r);
    if (p.climbing<0 && p.hanging<0 && !p.swimming()) p.hugWalls(r);
    if (p.grounded) {
        float sign=p.background ? -1.f : 1.f;
        float u=sign*r.across(p.pos), depth=sign*r.depth(p.pos);
        auto plane=r.collision(p.background);
        bool supported=plane.rider(p.motion,u,p.pos.y,depth)!=nullptr;
        if (!supported) for (const auto& tile:plane.contacts(u-Player::Radius,u+Player::Radius)) {
            if (tile.solid() && fabsf(p.pos.y-tile.y)<.001f && u>=tile.lo-Player::Radius &&
                u<=tile.hi+Player::Radius && fabsf(tile.depth-depth)<=tile.halfDepth()+.25f &&
                plane.supportsFeet(tile,u,depth)) {
                supported=true;
                p.motion=tile.motion;
                p.surface=tile.surface;
                p.pos.y=tile.y;
                break;
            }
        }
        p.grounded=supported;
        if (!supported) { p.departure=p.pos.y; p.motion=0; }
        if (!p.carrying) p.pose(supported ? Idle : Jump);
    }
    // A buffered second turn can start before the next movement tick.
    // Re-anchor the held object and its pose in the new view immediately.
    if (p.carrying) carryStep(0);
}

#include "pipe.inc"

bool Game::tryTunnel() {
    auto& r=room();
    auto& p=player;
    if (!fez || !p.grounded || !canRotate()) return false;
    for (unsigned i=0;i<r.info.tunnels;++i) {
        const auto& t=r.tunnels[i];
        if (t.pipe() || !(t.mask&(1u<<r.side)) || p.pos.y<t.low.y-.01f || p.pos.y>=t.high.y) continue;
        const auto center=mix(t.low,t.high,.5f);
        float u=r.across(center);
        if (fabsf(r.across(p.pos)-u)>.5f*fabsf(r.across(t.high)-r.across(t.low))) continue;
        float d=r.depth(p.pos);
        if (d<r.depth(center)) continue;
        // NearestTrile(..., opposite view).Deep is the first supporting
        // block seen from the other mouth, along the original depth axis.
        float depth=-d;
        for (const auto& tile:r.supports((r.side+2)&3)) {
            if (!tile.solid() || -u<tile.lo || -u>=tile.hi || fabsf(tile.y-p.pos.y)>.05f) continue;
            depth=fmaxf(depth,tile.depth);
        }
        if (-depth>=r.depth(center)) continue;
        enteringTunnel=true;
        tunnelFrom=r.point(u,p.pos.y,d);
        tunnelTo=r.point(u,p.pos.y,-depth);
        lockDoor=true;
        looking=false;
        queuedTurn=0;
        p.motion=0;
        p.speed=p.vertical=0;
        p.grace=p.jumpQueue=0;
        return true;
    }
    return false;
}

void Game::crossTunnel(float dt) {
    auto& r=room();
    auto& p=player;
    if (!turning()) {
        float dx=r.across(tunnelFrom)-r.across(p.pos);
        if (fabsf(dx)>3*dt) {
            p.left=dx<0;
            p.pos=r.point(r.across(p.pos)+(p.left?-3:3)*dt,p.pos.y,r.depth(p.pos));
            if (p.carrying) carryStep(dt);
            else {
                p.pose(Walk);
                p.timer+=dt;
                p.frameIndex=r.atTime(Walk,p.timer);
            }
            follow(dt);
            return;
        }
        p.pos=tunnelFrom;
        p.left=false;
        if (!p.carrying) p.pose(Idle);
        turnDir=2;
        turnTime=0;
    }
    turnTime+=dt;
    p.pos=mix(tunnelFrom,tunnelTo,turnStep(turnTime,turnDir));
    if (turnTime>=.675f) {
        p.pos=tunnelTo;
        r.side=(r.side+2)&3;
        viewTurn-=2;
        p.determineBackground(r);
        enteringTunnel=false;
        turnDir=0;
        turnTime=0;
        ++turns;
        markGround();
        change();
    }
    // Update the held body after changing axes, including the exit tick.
    if (p.carrying) carryStep(dt);
    follow(dt);
}

static int fallCap(unsigned level) {
    switch (level) {
        case AreaIndustrialSuperspin: case AreaPivotOne: case AreaGraveTreasureA:
        case AreaWell2: case AreaTreeSky: case AreaFractal: case AreaMineA: case Tower: return 0;
        case AreaPivotTwo: return 7;
        case IndustrialHub: case AreaZuCityRuins: case AreaTelescope: case AreaGlobe: return 5;
        case AreaPivotThreeCave: return 40;
        case AreaZuBridge: return 22;
        case AreaLighthouseSpin: case AreaMineWrap: return 4;
        case AreaCodeMachine: return 3;
        case Core: return 10;
        case ZuCity: return 6;
        default: return -1;
    }
}

void Game::follow(float dt,Input in) {
    if (player.freeFall) {
        looking=false;
        float drop=player.departure-player.pos.y;
        int cap=fallCap(location);
        float pixels=pixelsPerUnit();
        if (drop<27 && (cap<0 || camera.y-120/pixels>cap+1)) {
            float target=player.pos.y+Player::Height*.5f-(drop-player.fallLimit(room()))*5/27;
            camera.y+=(target-camera.y)*fminf(1,dt*12);
        }
        // Even if a level cap stopped the pan, keep the full impact
        // on the LCD. The camera will stay here throughout Die.
        if (player.grounded) {
            float y=player.pos.y+.5f;
            camera.y=fmaxf(y-88/pixels,fminf(y+88/pixels,camera.y));
            const auto& r=room();
            float x=r.across(player.pos);
            camera=r.point(fmaxf(x-168/pixels,fminf(x+168/pixels,r.across(camera))),
                           camera.y,r.depth(camera));
        }
        return;
    }
    if (presenting()) {
        Vec3 center=effectPos;
        if (effect==Reward::Map) center.y=room().itemPos(acquired).y+.5f;
        else { center.x-=.5f; center.y-=.5f; center.z-=.5f; }
        camera=mix(camera,center,1-powf(.85f,dt/Tick));
        return;
    }
    if (returnView>0) {
        returnView=fmaxf(0,returnView-2*dt);
        camera=mix(camera,chestCamera,returnView ? 1-powf(.83f,dt/Tick) : 1);
        if (returnView>0) return;
    }
    if (effect==Reward::Chest) {
        Vec3 target=effectPos;
        target.y+=1.5f*opening();
        camera=mix(camera,target,fminf(1,dt*7));
        return;
    }
    if (act>=Act::Meeting && act<=Act::Shatter) { eldersCamera(); return; }
    if (act==Act::DotSpiral || act==Act::DotPan || act==Act::DotTour) return;
    const auto& r=room();
    if (r.fixed() || (!r.outside() && !r.pan())) { looking=false; return; }
    const auto& spawn=r.info.spawn;
    float bottom=r.loops() ? -r.info.height : location==Village ? spawn.y : r.minimumY;
    float height=.5f+4.f/zoom();
    float u=r.across(player.pos),v=player.pos.y+height;
    if (player.clip==Lower)
        v=player.hoistTo.y+height-.5f*Player::Height*bounded(player.timer/r.length(Lower));
    const float pixels=pixelsPerUnit();
    // At 1x the player can move 1.5 blocks (24 LCD pixels) either way.
    // Preserve that screen distance as the field zoom increases.
    float margin=1.5f;
    if (flow.store.worldScale>Store::MinScale && !r.pan() && !levelLocksZoom() && !filmCamera())
        margin=fminf(margin,24.f/pixels);
    float x=fmaxf(u-margin,fminf(u+margin,r.across(camera)));
    Vec3 target=r.point(x,fmaxf(bottom+height,v),r.depth(player.pos));
    auto constrained=[&](Vec3 pos) {
        if (!r.pan()) return pos;
        const auto center=r.info.focus;
        float u=r.across(center);
        return r.point(u+(r.across(pos)-u)*r.info.panX,
                       center.y+(pos.y-center.y)*r.info.panY,r.depth(camera));
    };
    if (location==Village && !summoned()) target.z=r.info.focus.z;
    const float limitX=.4f*400/pixels,limitY=.4f*240/pixels;
    const float layer=r.depth(target);
    if (act!=Act::Free || phase!=Playing || in.clampLook) looking=false;
    else if (!cinematic() && (in.lookX || in.lookY)) {
        if (!looking) stickyCenter=camera;
        looking=true;
        lookReturning=false;
        closest=10000;
        lookOrigin=player.pos;
        Vec3 point=r.point(u+in.lookX*limitX,player.pos.y+.5f+in.lookY*limitY,layer);
        stickyCenter=mix(stickyCenter,point,.05f);
        camera=constrained(stickyCenter);
        return;
    } else if (looking) {
        float dx=r.across(stickyCenter)-u,dy=stickyCenter.y-v;
        if (fabsf(u-r.across(lookOrigin))>.001f || fabsf(player.pos.y-lookOrigin.y)>.001f)
            lookReturning=true;
        if (lookReturning) {
            float distance=1+sqrtf(dx*dx+dy*dy);
            closest=fminf(distance,closest);
            if (fabsf(dx)>limitX || fabsf(dy)>limitY) closest=2.5f;
            if (closest<4) {
                float f=1/(closest*closest);
                stickyCenter=mix(stickyCenter,r.point(u,v,layer),f*f);
            }
            if (distance<=1.1f) looking=false;
        }
        camera=constrained(stickyCenter);
        return;
    }
    target=constrained(target);
    float horizontal=fminf(1,dt*6.5f);
    camera.x+=(target.x-camera.x)*horizontal;
    camera.z+=(target.z-camera.z)*horizontal;
    camera.y+=(target.y-camera.y)*fminf(1,dt*(player.grounded ? 7.f : 4.5f));
    if (location==AreaMineWrap || location==AreaPyramid)
        camera.y=fmaxf(player.pos.y+.5f-limitY,fminf(player.pos.y+.5f+limitY,camera.y));
    // At 2x a fast descent can leave the screen before free fall starts.
    if (r.outside() && !player.grounded && player.vertical<0 && !player.ignoreFall)
        camera.y=fminf(camera.y,player.pos.y+limitY);
}

// The continuous tower has one world state, even when both ends are
// visible. Move the fall origin and both camera anchors with the player.
void Game::wrapHeight() {
    auto& p=player;
    if (p.grounded) p.ignoreFall=false;
    if (p.freeFall) return;
    float height=room().info.height;
    float y=p.pos.y+.5f*Player::Height;
    float delta=y<0 ? height : y>height ? -height : 0;
    if (!delta) return;
    p.pos.y+=delta;
    p.departure+=delta;
    if (p.ignoreHeight!=-1000) p.ignoreHeight+=delta;
    if (delta<0) p.ignoreFall=true;
    camera.y+=delta;
    lookOrigin.y+=delta;
    stickyCenter.y+=delta;
}

// SkyHost accumulates horizontal travel separately from the four face
// offsets. A camera turn must not carry a layer across a whole level.
void Game::moveSky(float dt) {
    const auto& r=room();
    if (air.clouds.masks)
        air.clouds.tick(dt,r.info.width,r.info.depth,r.across(camera),camera.y,
                        (r.side&1) ? r.info.depth : r.info.width,drawAngle()+sight.yaw*float(2/M_PI),
                        !turning() && !enteringTunnel && !sight.active && effect!=Reward::Chest);
    if (!r.hasLayers()) return;
    skyWind+=dt*(260.f/360.f)*r.sky.wind*.025f;
    if (turning() || effect==Reward::Chest || enteringTunnel) {
        skyStable=0;
        return;
    }
    float position=r.across(camera)-r.across({r.info.width*.5f,0,r.info.depth*.5f});
    if (skyStable>.45f) skySide+=position-skyLast;
    skyLast=position;
    skyStable=fminf(skyStable+dt,1);
}

Vec3 Game::sightPoint() const {
    const auto& r=room();
    Vec3 head=player.pos;
    // FirstPersonView raises the centre by .3. The perspective follow
    // pass then moves it 7.5% towards the scripted four-pixel offset.
    // Use the level's original zoom even when the LCD magnifies a room.
    // ZU_CODE_LOOP is the only descending level in the imported game.
    float offset=(location==AreaZuCodeLoop ? -4.f : 4.f)/r.zoom();
    head.y+=Player::Height*.5f+.3f+.075f*(offset-.3f);
    // Door triggers are projected. Keep a foreground eye clear of the
    // physical door frame without moving Gomez to another depth layer.
    int door=player.door(r);
    if (door>=0 && !player.background) {
        float front=r.doors[door].gateDepth()+.502f;
        if (r.depth(head)<front) head=r.point(r.across(head),head.y,front);
    }
    return head;
}

// Looking through the glasses owns the controls, including the buttons
// which would normally jump, pause or operate a door. Time, weather and
// the platform under Gomez continue to advance.
bool Game::sightStep(Input in,float dt) {
    auto& s=sight;
    constexpr float duration=.45f;
    if (!s.active) {
        if (!(in.view || in.back) || !(history.global&WorldHistory::FirstPerson) ||
            !room().rotatable() || !canRotate() || turning() || nav.closing>0 ||
            !player.grounded || (player.clip!=Idle && !player.specialIdle() && !player.glancing()) ||
            player.carrying || ending.stage!=Finale::Off) return false;
        // B is also Talk/Read. Give it to the glasses only in free play
        // with no nearby prompt. ZL remains a dedicated shortcut.
        if (!in.view && (interaction()!=Silent || in.start || in.map || in.inventory ||
                         in.jump || in.interact || in.turn)) return false;
        s={};
        s.active=true;
        s.origin=camera;
        looking=lookReturning=false;
        preview.node=-1;
    } else if (!s.returning && (s.elapsed>=duration &&
                (in.view || in.back || in.map || in.start || in.jump))) {
        s.returning=true;
        s.elapsed=0;
        s.yaw=s.pitch=0;
    }
    if (!player.grounded || phase!=Playing || cinematic() || !room().rotatable()) {
        s={};
        return true;
    }
    s.elapsed=fminf(duration,s.elapsed+dt);
    float t=turnStep(s.elapsed,1);
    s.blend=s.returning ? 1-t : t;
    if (s.returning && s.elapsed>=duration) {
        camera=s.origin;
        s={};
        return true;
    }
    if (!s.returning && s.elapsed>=duration) {
        // Old 3DS has no C-stick. Allow the circle pad and D-pad to steer
        // the same camera while the player is stationary.
        bool stick=in.lookX!=0 || in.lookY!=0;
        float dx=stick ? in.lookX : in.move,dy=stick ? in.lookY : in.climb;
        if (dx!=0 || dy!=0) {
            // Rotate the camera's backward vector around its local right
            // and up axes, then slerp one tenth of the arc each tick.
            float a=.4f*dy,b=-.5f*dx;
            float cp=cosf(s.pitch),sp=sinf(s.pitch);
            float pitch=asinf(fmaxf(-.7f,fminf(.7f,sinf(s.pitch-a))));
            float side=sinf(b)*cosf(pitch-s.pitch);
            float back=cosf(b)*cosf(pitch-s.pitch);
            float up=sinf(pitch-s.pitch);
            float arc=acosf(fminf(1,back));
            float k=arc>.0001f ? sinf(arc*.1f)/sinf(arc) : .1f;
            back=cosf(arc*.1f);
            s.yaw=remainderf(s.yaw+atan2f(side*k,cp*back-sp*up*k),float(2*M_PI));
            s.pitch=asinf(fmaxf(-.625f,fminf(.7f,sp*back+cp*up*k)));
        }
    }
    return true;
}

bool Game::filmCamera() const {
    return act!=Act::Free || tour.visible || ending.controls() ||
        warp.travelling || flow.screen==Screen::Flight || flow.screen==Screen::Zoom;
}

void Game::tick(Input input, float dt) {
    const bool film=filmCamera();
    const unsigned before=location;
    const float previous=zoom();
    tickScene(player.clip==Die ? Input{} : input,dt);
    // Keep scene cuts and the title flight independent of the field zoom.
    // A second Dot line can arrive while we are still easing back to play.
    // The flyover starts after the door transition, when the new level
    // is already current. Its first frame must use the scripted zoom.
    if ((act==Act::DotSpiral && actTime==0) || location!=before ||
        flow.screen==Screen::Flight || flow.screen==Screen::Zoom)
        framingTime=0;
    else if (film!=filmCamera() && flow.screen==Screen::Play) {
        framingFrom=previous;
        framingTime=1;
    } else if (flow.screen==Screen::Play) framingTime=fmaxf(0,framingTime-dt*1.6f);
}

void Game::tickScene(Input input,float dt) {
    if ((sight.active || input.view || input.back) && sightStep(input,dt)) input={};
    if (flow.advance(*this,input,dt)) return;
    playTime+=dt;

    int last=page;
    bool menu=menuStep(input);
    if (!menu) {
        // The PC view matrix follows the previous simulation direction.
        // On this horizontal arc a spherical interpolation of directions
        // is exactly a linear step in the unwrapped angle. Keep the
        // remaining fraction through the collision basis switch.
        if (turnDir || viewTurn!=0) {
            float desired=cameraTurn(turnTime,turnDir);
            float reach=dt==Tick ? .17f : 1-powf(.83f,dt/Tick);
            viewTurn+=reach*(desired-viewTurn);
            if (fabsf(viewTurn-desired)<.001f*float(2/M_PI)) viewTurn=desired;
        }
        simulate(input,dt);
    }
    if (page!=last) {
        pageTime=0;
        promptAt=speech() ? speech()->promptDelay() : 0;
    }
    if (speech()) pageTime=fminf(60,pageTime+dt);
    if (menu) return;
    if (collector.flying) {
        Vec3 center=collectorPos();
        for (unsigned i=0;i<collector.flying;++i) collector.flight[i].sample(center);
    }
    moveSky(dt);
    updateGates(dt);
    updateDot(dt);
    updatePreview(dt);
    if (tour.visible || preview.visible() || (act==Act::Warp && actTime>12)) {
        float shift=turning() ? 1-turnStep(turnTime,turnDir) : 0;
        dotLight.step(dt,(2*shift-shift*shift)*turnDir);
    } else dotLight.count=0;
}

void Game::updatePreview(float dt) {
    auto& d=preview;
    const auto& r=room();
    const auto& p=player;
    int index=p.door(r),node=-1;
    bool control=!sight.active && phase==Playing && !cinematic() && !turning() && !tour.visible;
    // EnterDoor suppresses Dot until we leave the arrival volume.
    if (control && index<0) d.skip=false;
    bool eligible=p.clip==Idle || p.clip==Walk || p.clip==Run || p.clip==Teeter ||
                  p.glancing() || p.specialIdle() || p.landing;
    if (control && eligible && index>=0 && fez && dotDone) {
        const auto& door=r.doors[index];
        unsigned target=door.target;
        if (door.key() && !unlocked(index) && inventory.keys) node=-2;
        else if (!d.skip && open(index) && target!=location && known(target))
            for (unsigned i=0;i<story.nodeCount;++i) {
                const auto& n=story.nodes[i];
                if (n.level==target && n.w && n.h) { node=int(i); break; }
            }
    }
    bool hidden=!d.visible();
    d.node=node;
    if (!d.visible()) return;
    Vec3 origin=p.pos;
    origin.y+=Player::Height*.5f;
    if (hidden) d.center=origin;
    d.time+=dt;
    d.phase+=dt*(1+.5f*sinf(clock/3));
    Vec3 right=r.point(1,0,0);
    d.offset=mix(d.offset,r.point(p.left ? -1.5f : 1.5f,0,0),.05f);
    float x=1.25f*d.offset.x+.1f*cosf(d.phase)*right.x;
    float z=1.25f*d.offset.z+.1f*cosf(d.phase)*right.z;
    float y=Player::Height*.75f+.5f+.1f*sinf(2*d.phase);
    bool show=d.active();
    d.travel=bounded(d.travel+(show ? 20.f : -20.f)*dt/sqrtf(x*x+y*y+z*z));
    Vec3 target{origin.x+x,origin.y+y,origin.z+z};
    d.center=mix(d.center,mix(origin,target,d.travel),show ? .2f : .05f);
    float size=node>=0 ? 2.f : show ? 1.f : .75f;
    d.scale+=(size*d.travel-d.scale)*(show ? .1f : .075f);
    if (!d.visible()) { d.scale=0; d.offset={}; }
}

void Game::atmosphereStep(float dt) {
    const auto& r=room();
    if (r.info.liquid && !sight.active && r.water>camera.y-22.5f/fmaxf(.01f,zoom())-2) {
        air.water.tick(dt,r.toxic(),75.f/fmaxf(.01f,zoom()),camera.x,camera.z,angle());
    }
    if (r.waterfront()) {
        if (!sight.active)
            air.sunlight(dt,75.f/fmaxf(.01f,zoom()),(int(r.side)+turnDir)&3,location==Nature,act==Act::DotSpiral);
        return;
    }
    if (location!=IndustrialCity && location!=IndustrialHub) return;
    if (location==IndustrialCity) air.grid(dt);
    for (unsigned i=0;i<r.info.sprites;++i) {
        const auto& s=r.sprites[i];
        if (s.type!=Decoration) continue;
        unsigned index=s.id>>24;
        const auto& p=r.planes[index];
        if (!p.neon() || !air.toggle(index,dt)) continue;
        float half=37.5f/fmaxf(.01f,zoom());
        if (!sight.active) {
            if (fabsf(r.across(camera)-r.across(s.pos))>half+s.dx*.5f ||
                fabsf(camera.y-s.pos.y)>.6f*half+s.dz*.5f) continue;
            const auto* q=p.rotation;
            float facing=r.depth({2*(q[0]*q[2]+q[1]*q[3]),0,1-2*(q[0]*q[0]+q[1]*q[1])});
            if (!p.doubleSided() && !p.billboard() && !p.cross() && facing<=0) continue;
        }
        if (air.random()<.5f) {
            auto id=audio::Sound(unsigned(audio::Sound::Glitch1)+unsigned(air.random()*3));
            playAt(id,s.pos,air.random());
        }
    }
}

void Game::simulate(Input input,float dt) {
    // Only the active collision projection needs an index. Alternate
    // projections and arbitrarily large imports keep the full scan.
    auto plane=room().collision(player.background);
    room().bands=&bands;
    bands.select(plane.data,plane.size);
    if (act==Act::Free) fieldBlend=bounded(fieldBlend+(effect==Reward::Chest ? -dt : dt)*1.6f);
    clock+=dt;
    if (player.clip==Die) {
        player.timer+=dt;
        if (player.timer>=room().length(Die)) respawn();
        else player.frameIndex=room().atTime(Die,player.timer);
        return;
    }
    // The sender and the letter are still moving as the camera path ends.
    if (mailAge>=0 && mailAge<insertAt+14.5f) mailAge+=dt;
    sun.advance(dt);
    if (room().rainy()) rainStep(dt);
    atmosphereStep(dt);
    if (location==AreaTempleOfLove && heartStep(dt)) return;
    if (location==AreaOrrery && !sight.active) orbitStep(dt);
    if (location==AreaCodeMachine) codeDisplayStep(input.code,dt);
    if (room().cmy()) crystals(unsigned(dt*1000+.5f));
    tutorial.tick(dt);
    if (ending.stage!=Finale::Off && finaleStep(dt)) return;
    updateCollector(dt);
    passageStep(dt);
    if (!turning()) {
        updateOwls(dt);
        if (!sight.active && room().profileCount()) updateNpcs(dt);
    }
    if (act==Act::Delivery) { deliver(dt); return; }
    if (pendingSpeech) {
        storyStep({},dt);
        follow(dt);
        return;
    }
    if (phase==Playing && !cinematic()) updateTips(dt,input);
    recovery=fmaxf(0,recovery-dt);
    reloadFade=fmaxf(0,reloadFade-dt);
    const bool dotFlight=act==Act::DotPan || act==Act::DotTour || act==Act::DotSpiral;
    if (!cinematic() || dotFlight) elapsed+=dt;
    // The flyover skips mechanismStep. Advance only decorative rotation
    // (the village mill in current packs), leaving puzzle state frozen.
    if (dotFlight) {
        const auto& r=room();
        for (unsigned i=0;i<r.bodyCount;++i)
            if (r.bodies[i].actor==RotatingArt)
                machines.poses[i].rotateArt(r.bodies[i],dt);
    }
    if (phase==Playing) {
        if ((room().hasGate() || warp.travelling) && warpStep(input,dt)) return;
        if (enteringTunnel) { crossTunnel(dt); return; }
        if (room().info.tunnels && pipeStep(input,dt)) return;
        if (holes.enabled && stepHoles(dt)) { follow(dt); return; }
        if (location==AreaTelescope && telescopeStep(input,dt)) return;
        if (act==Act::Free) { secretStep(dt); checkSecret(input.code); }
        if (act==Act::Free && mechanismStep(input,dt)) {
            if (machines.rider<0) follow(dt);
            return;
        }
        if (turning() && act==Act::Free) {
            turn(page>=0 ? 0 : input.turn,dt);
            return;
        }
        if (adventureStep(input,dt)) {
            follow(dt);
            return;
        }
        if (storyStep(input,dt)) {
            if (act!=Act::Free && player.clip!=Idle) {
                Clip clip=player.clip;
                // Changing the ceremony phase does not restart a pose.
                // In particular the red trixels appear in the final LookUp
                // cel immediately after TinyChapeau disappears.
                if (clip==LookUp && (act==Act::HatFall || act==Act::Burst || act==Act::Yay))
                    player.frameIndex=room().count(LookUp)-1;
                else if (clip==LookUp || clip==Victory)
                    player.frameIndex=room().atTime(clip,fminf(actTime,room().length(clip)-.001f));
                else player.frameIndex=room().atTime(clip,clock);
            }
            follow(dt);
            return;
        }
        if ((input.turn || queuedTurn) && canRotate()) {
            turn(input.turn,dt);
            return;
        }
        queuedTurn=0;
        moveEnvironment(dt);
        if (input.climb<.35f) lockDoor=false;
        // EnterDoor excludes carry states and OpenDoor requires free
        // hands. EnterTunnel accepts a carried body in the same room.
        int at=player.carrying ? -1 : player.door(room());
        if (!player.carrying && location==AreaCrypt && !lockDoor && !input.jump && input.climb>.5f && useCrypt()) {
            approachDoor(dt);
            return;
        }
        if (!lockDoor && !input.jump && input.climb>.5f && at>=0) {
            useDoor(unsigned(at));
        } else if (!lockDoor && !input.jump && input.climb>.5f && fabsf(input.move)<.3f && tryTunnel()) {
            crossTunnel(dt);
            return;
        } else {
            if (player.jetpack && input.jumpHeld && player.carrying) {
                releaseBlock(false);
                machines.hand={};
            }
            bool wasSinking=player.sinking;
            player.tick(room(),input,dt);
            if (!wasSinking && player.sinking) drowned=submergedLanding();
            if (room().loops()) wrapHeight();
            if (player.carrying && player.freeFall) {
                releaseBlock(false);
                machines.hand={};
            } else if (player.carrying) carryStep(dt);
            if (player.sinking) {
                if (player.immersion>=(drowned ? 2.25f : 2.f)) respawn(drowned);
            } else if (!player.swimming() && player.freeFall) {
                safeTime=0;
                // This branch returns before the normal follow() below.
                follow(dt);
                if (player.grounded) {
                    player.speed=player.vertical=0;
                    player.pose(Die);
                } else {
                    int cap=fallCap(location);
                    // End caps are world heights. The last saved foothold
                    // can be several floors below a running takeoff.
                    if (player.departure-player.pos.y>36.f ||
                        (cap>=0 && player.pos.y+Player::Height*.5f<cap)) respawn();
                }
                return;
            } else if (!room().info.liquid && !room().loops() &&
                       (!room().outside() || player.ignoreFall) && player.pos.y<room().minimumY-3.5f) {
                respawn();
                return;
            } else if (player.grounded && !player.motion && standingOn()<0 && fabsf(player.speed)<.5f) {
                safeTime+=dt;
                if (safeTime>=.17f) {
                    if (transientFloor(room(),player)) safeTime=0;
                    else markGround();
                }
            } else safeTime=0;
            checkItems();
        }
    }
    if (phase==Approaching) approachDoor(dt);
    else if (phase!=Playing) {
        phaseTime+=dt;
        float duration=phase==Leaving ? Faraway::Enter : room().length(ExitDoor);
        if (faraway.active()) {
            if (phase==Leaving) duration+=Faraway::Reveal;
            faraway.time=phaseTime+(phase==Leaving ? -Faraway::Enter : Faraway::Reveal);
        }
        if (phaseTime>=duration) {
            phaseTime=0;
            if (phase==Leaving) {
                if (crypt.from>=0) {
                    emergeCrypt();
                    return;
                }
                const Door dest=room().doors[portal];
                if (location==AreaCrypt && dest.id==14 && crypt.steps==3)
                    progress.solved[AreaCrypt]|=1u<<31;
                crypt={};
                unsigned inherited=room().zoom();
                location=dest.target;
                room().previousZoom=inherited;
                auto flight=faraway;
                clearSceneState();
                faraway=flight;
                entry=portal=unsigned(room().entrance(dest.targetDoor));
                room().side=room().doors[entry].side;
                camera=room().info.focus;
                player=Player{};
                player.pos=room().doorway(entry);
                settleWater();
                entryActions();
                markGround();
                if (room().outside() &&
                    (entry || location==Tower || location==Core || location>Elders)) {
                    camera=player.pos;
                    camera.y+=1.5f;
                }
                player.pose(ExitDoor);
                phase=Arriving;
                if (faraway.active()) {
                    faraway.time=Faraway::Reveal;
                    camera=player.pos;
                    camera.y+=.5f+4/zoom();
                } else fade=1;
                // EnterDoor.DoLoad removes both ordinary door triles on
                // the receiving side. Returning here leaves the hole open.
                const auto& arrived=room().doors[entry];
                if (arrived.passage()) {
                    passage.closing=true;
                    passageStep(0);
                }
                if (!arrived.lock && arrived.tiles()) progress.unlocked[location]|=1u<<entry;
                ++transitions;
                if (!known(location) && location==Village) {
                    enter(Act::Delivery);
                    return;
                }
            } else {
                player.pose(Idle);
                phase=Playing;
                faraway={};
                fade=0;
                if ((location==World && !dotDone) ||
                    (room().hasFlyover() && room().hiddenDot() && !known(location))) enter(Act::DotSpiral);
                visit();
            }
        } else {
            if (faraway.landscape()) return; // Hold the final entrance pose.
            player.frameIndex=room().atTime(player.clip,phaseTime);
            if (!faraway.active()) {
                float t=bounded(phaseTime/(phase==Leaving ? Faraway::Enter : .9375f));
                fade=phase==Leaving ? t*t*t : (location==Village && !known(Village) ? 0 : 1-t*t*t);
            }
        }
    }
    // The projected doorway owns the framing throughout the flight.
    if (!faraway.active()) follow(dt,input);
}
} // namespace fez
