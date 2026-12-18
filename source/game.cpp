#include "room.hpp"

namespace fez {

bool Game::linked() const {
    for (unsigned i=0; i<LocationCount; ++i) {
        const auto& level=levels[i];
        const auto& h=level.info;
        if (level.lesserGate() && (!levels[level.warpTarget].hasGate() ||
                                   levels[level.warpTarget].lesserGate())) return false;
        if (i==Elders && h.location==i && !h.portals) continue;
        if (h.location!=i || !h.portals || h.target!=level.doors[0].target ||
            h.door!=level.doors[0].id || h.targetDoor!=level.doors[0].targetDoor) return false;
        for (unsigned j=0;j<h.portals;++j) {
            const auto& d=level.doors[j];
            const auto& destination=levels[d.target];
            int to=destination.entrance(d.targetDoor);
            if (to<0 || destination.doors[to].target!=i || destination.doors[to].targetDoor!=d.id)
                return false;
            bool supported=false;
            for (const auto& p:level.supports(d.side))
                if (p.solid() && d.bottom==p.y && d.center()>=p.lo && d.center()<p.hi) supported=true;
            if (!supported) return false;
        }
    }
    return true;
}

void Game::reset() {
    if (location==House || location==House3D || entry>=room().info.portals) entry=0;
    portal=entry;
    clearSceneState();
    room().side=room().info.portals ? room().doors[entry].side : room().front();
    player.reset(room());
    if (entry) player.pos=room().doorway(entry);
    phase=Playing;
    phaseTime=fade=turnTime=0;
    turnDir=queuedTurn=0;
    camera=room().info.focus;
    if (room().outside() && !room().fixed() && !room().pan() && entry)
        camera=room().point(room().across(player.pos),player.pos.y+1.5f,
                                                       room().depth(player.pos));
    lockDoor=room().outside();
    enter(Act::Free);
    markGround();
}

void Game::markGround() {
    safe=player.pos;
    safeSide=room().side;
    safeBackground=player.background;
    safeTime=0;
}

void Game::respawn() {
    ++falls;
    looking=false;
    if (location==Village || !room().outside()) {
        reset();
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
    motionTime+=dt;
    float was=r.offsets[player.motion];
    r.movePlatforms(motionTime);
    if (player.motion) {
        float delta=r.offsets[player.motion]-was;
        player.pos.y+=delta;
        player.hoistFrom.y+=delta;
        player.hoistTo.y+=delta;
    }
}

void Game::newGame() {
    progress={};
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
    player.pos=room().doorway(index);
    player.left=false;
    player.speed=player.vertical=0;
    player.pose(EnterDoor);
    phase=Leaving;
    phaseTime=0;
    lockDoor=true;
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
    if (flow.screen!=Screen::Play || phase!=Playing || !fez || page>=0) return false;
    if (act==Act::FirstTurn) return !turning();
    return !cinematic() && room().rotatable() && player.turnAllowed();
}

float Game::angle() const {
    if (effect==Reward::Chest) return room().side+4*lidStep();
    if (act==Act::DotSpiral) return tour.angle;
    float extra=act==Act::Matrix || act==Act::Shatter ? 4*ritual.orbit : 0;
    return room().side+cameraTurn(turnTime,turnDir)+extra;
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
    r.side=(int(r.side)+turnDir+4)%4;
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
        bool supported=false;
        float sign=p.background ? -1.f : 1.f;
        float u=sign*r.across(p.pos), depth=sign*r.depth(p.pos);
        auto plane=r.collision(p.background);
        for (const auto& tile:plane.contacts(u-Player::Radius,u+Player::Radius)) {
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
        if (!supported) { p.departure=p.pos.y; p.motion=0; p.pose(Jump); }
        else if (p.clip!=Idle) p.pose(Idle);
    }
}

bool Game::tryTunnel() {
    auto& r=room();
    auto& p=player;
    if (!fez || !p.grounded || !canRotate()) return false;
    for (unsigned i=0;i<r.info.tunnels;++i) {
        const auto& t=r.tunnels[i];
        if (!(t.mask&(1u<<r.side)) || p.pos.y<t.low.y-.01f || p.pos.y>=t.high.y) continue;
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
            p.pose(Walk);
            p.timer+=dt;
            p.frameIndex=r.atTime(Walk,p.timer);
            follow(dt);
            return;
        }
        p.pos=tunnelFrom;
        p.left=false;
        p.pose(Idle);
        turnDir=2;
        turnTime=0;
    }
    turnTime+=dt;
    p.pos=mix(tunnelFrom,tunnelTo,turnStep(turnTime,turnDir));
    if (turnTime>=.675f) {
        p.pos=tunnelTo;
        r.side=(r.side+2)&3;
        p.determineBackground(r);
        enteringTunnel=false;
        turnDir=0;
        turnTime=0;
        ++turns;
        markGround();
        change();
    }
    follow(dt);
}

void Game::follow(float dt,Input in) {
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
    float bottom=location==Village ? spawn.y : r.minimumY;
    float height=.5f+4.f/zoom();
    float u=r.across(player.pos),v=player.pos.y+height;
    // FollowGomez allows a three-trile window before scrolling horizontally.
    float x=fmaxf(u-1.5f,fminf(u+1.5f,r.across(camera)));
    Vec3 target=r.point(x,fmaxf(bottom+height,v),r.depth(player.pos));
    auto constrained=[&](Vec3 pos) {
        if (!r.pan()) return pos;
        const auto center=r.info.focus;
        float u=r.across(center);
        return r.point(u+(r.across(pos)-u)*r.info.panX,
                       center.y+(pos.y-center.y)*r.info.panY,r.depth(camera));
    };
    if (location==Village && !summoned()) target.z=r.info.focus.z;
    const float pixels=zoom()*(16.f/3);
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
}

// SkyHost accumulates horizontal travel separately from the four face
// offsets. A camera turn must not carry a layer across a whole level.
void Game::moveSky(float dt) {
    const auto& r=room();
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

void Game::tick(Input input, float dt) {
    if (flow.advance(*this,input,dt)) return;
    playTime+=dt;

    int last=page;
    bool menu=menuStep(input);
    if (!menu) simulate(input,dt);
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
    bool control=phase==Playing && !cinematic() && !turning() && !tour.visible;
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

void Game::simulate(Input input,float dt) {
    if (act==Act::Free) fieldBlend=bounded(fieldBlend+(effect==Reward::Chest ? -dt : dt)*1.6f);
    clock+=dt;
    // The sender and the letter are still moving as the camera path ends.
    if (mailAge>=0 && mailAge<insertAt+14.5f) mailAge+=dt;
    sun.advance(dt);
    tutorial.tick(dt);
    updateCollector(dt);
    if (act==Act::Delivery) { deliver(dt); return; }
    if (phase==Playing && !cinematic()) updateTips(dt,input);
    recovery=fmaxf(0,recovery-dt);
    if (!cinematic()) elapsed+=dt;
    if (phase==Playing) {
        if ((room().lesserGate() || warp.travelling) && warpStep(input,dt)) return;
        if (enteringTunnel) { crossTunnel(dt); return; }
        if (act==Act::Free) checkSecret(input.code);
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
        int at=player.door(room());
        if (!lockDoor && !input.jump && input.climb>.5f && at>=0) {
            useDoor(unsigned(at));
        } else if (!lockDoor && !input.jump && input.climb>.5f && fabsf(input.move)<.3f && tryTunnel()) {
            crossTunnel(dt);
            return;
        } else {
            player.tick(room(),input,dt);
            if (player.sinking) {
                if (player.immersion>=2.f) respawn();
            } else if (!player.swimming() && ((player.freeFall && player.grounded) ||
                       (!room().info.liquid && ((player.freeFall && player.departure-player.pos.y>13.f) ||
                                                 player.pos.y<room().minimumY-3.5f)))) respawn();
            else if (player.grounded && !player.motion && fabsf(player.speed)<.5f) {
                safeTime+=dt;
                if (safeTime>=.17f) markGround();
            } else safeTime=0;
            checkItems();
        }
    }
    if (phase==Approaching) approachDoor(dt);
    else if (phase!=Playing) {
        phaseTime+=dt;
        float duration=phase==Leaving ? 1.25f : room().length(ExitDoor);
        if (phaseTime>=duration) {
            phaseTime=0;
            if (phase==Leaving) {
                const Door dest=room().doors[portal];
                unsigned inherited=room().zoom();
                location=dest.target;
                room().previousZoom=inherited;
                clearSceneState();
                entry=portal=unsigned(room().entrance(dest.targetDoor));
                room().side=room().doors[entry].side;
                camera=room().info.focus;
                player=Player{};
                player.pos=room().doorway(entry);
                markGround();
                if (!room().pan() && !room().fixed() && room().outside() &&
                    (entry || location==Tower || location==Core || location>Elders)) {
                    camera=player.pos;
                    camera.y+=1.5f;
                }
                player.pose(ExitDoor);
                phase=Arriving;
                fade=1;
                // EnterDoor.DoLoad removes both ordinary door triles on
                // the receiving side. Returning here leaves the hole open.
                const auto& arrived=room().doors[entry];
                if (!arrived.lock && arrived.tiles()) progress.unlocked[location]|=1u<<entry;
                ++transitions;
                if (!known(location) && location==Village) {
                    sun.hour=9;
                    enter(Act::Delivery);
                    return;
                }
                if (!known(location) && location==World) sun.hour=11;
            } else {
                player.pose(Idle);
                phase=Playing;
                fade=0;
                if ((location==World && !dotDone) ||
                    (room().hasFlyover() && room().hiddenDot() && !known(location))) enter(Act::DotSpiral);
                visit();
            }
        } else {
            player.frameIndex=room().atTime(player.clip,phaseTime);
            float t=bounded(phaseTime/(phase==Leaving ? 1.25f : .9375f));
            fade=phase==Leaving ? t*t*t : (location==Village && !known(Village) ? 0 : 1-t*t*t);
        }
    }
    follow(dt,input);
}
} // namespace fez
