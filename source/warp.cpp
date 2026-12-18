#include "room.hpp"

namespace fez {

// The pivot of LESSER_GATEAO is at the bottom of the arch, 1.25 triles
// out from the aperture. The mask is centred on the aperture itself.
Vec3 LesserWarp::origin(Vec3 anchor,bool mask) const {
    const float step=rise(), tilt=step*float(M_PI/2);
    anchor.y+=step;
    if (mask) anchor.y-=1.25f*cosf(tilt);
    else {
        const float reach=1.25f*sinf(tilt);
        Vec3 offset=Room::unproject(side,reach*sinf(angle),0,reach*cosf(angle));
        anchor.x+=offset.x;
        anchor.z+=offset.z;
    }
    return anchor;
}

void LesserWarp::scatter(Vec3 anchor,float dt) {
    if (hidden()) fade=bounded(fade-dt);
    if (!fade || phase==Down || phase==Arriving) { count=0; return; }
    // PlaneParticleSystem uses FezMath.DoubleIter for acceleration.
    float accel=exp2f(dt*.375f*frequency);
    for (unsigned i=0;i<count;) {
        auto& p=particles[i];
        p.age+=dt;
        if (p.age>=6) { p=particles[--count]; continue; }
        p.vy*=accel;
        p.vz*=accel;
        p.pos.y+=p.vy*dt;
        p.pos.z+=p.vz*dt;
        ++i;
    }
    auto random=[&]() {
        seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
        return float(seed&65535)/65536;
    };
    emitAt-=dt;
    nextBatch-=dt;
    if (emitAt<=0 && count<200 && !hidden()) {
        auto& p=particles[count++];
        p.pos={anchor.x+4*random()-2,anchor.y+5.5f*random()-3.5f,anchor.z+4*random()-2};
        p.age=0;
        p.vy=(.5f+random()*.2f)*velocity;
        p.vz=(random()*.2f-.1f)*velocity;
        // DrawLights sets the base and variation before Particle.Initialize
        // samples each channel. Birth and death are both opaque black.
        float lit=(phase==Rising || phase==Lowering) ? rise() : 1;
        p.color={random()*lit,random()*lit,random()*lit};
        p.alpha=bounded(2*random());
        float interval=1/(5*frequency);
        emitAt=fmaxf(nextBatch,0)+random()*interval;
        nextBatch+=interval;
    }
}

void Game::arriveByWarp() {
    unsigned side=room().side, zoom=room().zoom();
    location=room().warpTarget;
    clearSceneState();
    entry=portal=0;
    auto& r=room();
    r.previousZoom=zoom;
    r.side=side;
    // DoLoad specifies a checkpoint one below the gate centre and two
    // towards the viewer. Respawn on the actual top of the receiving pad.
    float x=r.across(r.gateOrigin), depth=r.depth(r.gateOrigin)+2;
    float y=r.gateOrigin.y-1;
    const Platform* ground=nullptr;
    for (const auto& p:r.supports().contacts(x,x)) {
        if (x>=p.hi || !p.solid() || fabsf(depth-p.depth)>p.halfDepth() ||
            p.y>y || (ground && p.y<=ground->y)) continue;
        ground=&p;
    }
    player=Player{};
    if (ground) { y=ground->y; player.surface=ground->surface; }
    player.pos=r.point(x,y,depth);
    player.pose(Idle);
    camera=player.pos;
    camera.y+=1+Player::Height*.5f;
    looking=false;
    lockDoor=true;
    markGround();
    ++transitions;
    visit();
    warp.phase=LesserWarp::Arriving;
    warp.travelling=true;
    warp.black=1;
}

bool Game::warpStep(Input input,float dt) {
    using W=LesserWarp;
    auto& w=warp;
    const auto& r=room();
    const bool pressed=input.climb>.5f && !w.upHeld;
    w.upHeld=input.climb>.5f;
    w.clock+=dt;
    if (w.phase==W::Arriving) {
        w.time+=dt;
        float t=bounded(1-w.time/2.5f);
        w.black=t*t*t;
        if (w.time>2.5f) { w.travelling=false; w.phase=W::Down; }
        return true;
    }
    const auto anchor=r.gateOrigin;
    if (!w.travelling) {
        if (turning() || phase!=Playing || cinematic()) return false;
        bool near=fabsf(r.across(anchor)-r.across(player.pos))<3 &&
                  fabsf(anchor.y-player.pos.y)<4;
        for (unsigned i=0;i<r.info.items && near;++i)
            if (r.items[i].kind==WholeCube && !taken(i)) near=false;
        if (near && (w.phase==W::Down || w.phase==W::Lowering)) {
            if (w.phase==W::Down) {
                w.side=r.side;
                w.time=w.raised=0;
            }
            w.phase=W::Rising;
        } else if (!near && (w.phase==W::Spinning || w.phase==W::Rising)) {
            w.time=0;
            if (w.phase==W::Spinning) { w.side=r.side; w.phase=W::Braking; }
            else w.phase=W::Lowering;
        }
        if (near && player.grounded && pressed && !input.jump && !lockDoor) {
            w.travelling=true;
            w.phase=W::Accelerating;
            w.center=camera;
            w.time=0;
            player.pose(WarpPose);
            player.speed=player.vertical=player.windup=0;
            player.left=player.background=looking=false;
            queuedTurn=0;
        }
        if (w.phase==W::Down) return false;
    }
    if (w.hidden() && w.white>0) {
        w.whiteAge+=dt;
        w.white=bounded(1-w.whiteAge*w.whiteAge*w.whiteAge);
    }
    const bool spin=w.phase==W::Spinning;
    w.spinVolume=bounded(w.spinVolume+(spin ? dt : -dt));
    switch (w.phase) {
        case W::Rising:
            w.raised+=dt;
            if (w.raised>1.5f) w.phase=W::Spinning;
            break;
        case W::Spinning:
            w.raised=fminf(2,w.raised+dt);
            w.speed+=(.015f-w.speed)*.075f;
            w.angle=remainderf(w.angle+w.speed,float(2*M_PI));
            break;
        case W::Lowering:
            w.raised=fmaxf(0,w.raised-dt);
            if (!w.raised) w.phase=W::Down;
            break;
        case W::Accelerating: case W::Whiteout: {
            w.time+=dt;
            w.raised=fminf(2,w.raised+dt);
            w.speed=w.speed*1.01f+dt/50;
            w.angle+=w.speed;
            player.timer+=dt*w.time/4;
            player.frameIndex=r.atTime(WarpPose,player.timer);
            const float lift=15*powf(w.time/4.5f,10);
            camera=w.center;
            camera.y+=.4f*lift;
            auto target=r.point(r.across(anchor),anchor.y+w.rise()+lift,r.depth(anchor)+3);
            player.pos=mix(player.pos,target,.0375f);
            w.velocity*=1.01f;
            w.frequency*=1.0075f;
            if (w.time>4) {
                w.phase=W::Whiteout;
                w.white=powf(bounded((w.time-4)*2),3);
            }
            if (w.time>=4.5f) {
                w.time=0;
                w.phase=W::Braking;
            }
            break;
        }
        case W::Braking: {
            w.time+=dt;
            w.raised=2;
            float target=w.angle<float(M_PI) ? 0 : float(2*M_PI);
            w.speed=bounded(w.speed-1.f/120);
            w.angle+=w.speed;
            if (w.speed<.05f) w.angle+=(target-w.angle)*.05f;
            else w.angle=remainderf(w.angle,float(2*M_PI));
            if (w.time>2 || (!w.speed && fabsf(w.angle-target)<.1f)) {
                w.angle=0;
                w.time=0;
                w.phase=w.travelling ? W::Closing : W::Lowering;
            }
            break;
        }
        case W::Closing: {
            w.time+=dt;
            w.raised=2*bounded(1-w.time/1.75f);
            float t=bounded(w.time/2.5f);
            w.black=t*t*t;
            if (w.time>2.5f) { arriveByWarp(); return true; }
            break;
        }
        default: break;
    }
    if (w.hidden()) {
        auto target=r.point(r.across(anchor),anchor.y+w.rise(),r.depth(anchor)+3);
        player.pos=mix(player.pos,target,.025f);
    }
    float light=(1-r.info.diffuse*.5f)*.8f;
    if (w.phase==W::Accelerating) light=1;
    if (w.phase==W::Rising || w.phase==W::Lowering) light*=w.rise();
    w.intensity+=(light-w.intensity)*(w.phase==W::Lowering || w.phase==W::Braking ? 1.f : .01f);
    w.scatter(anchor,dt);
    return w.travelling;
}

} // namespace fez
