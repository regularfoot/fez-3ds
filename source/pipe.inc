// A pipe is a pair of authored volumes. Its direction is determined by
// the floor or ceiling contact, independent of the current camera face.
bool Game::pipeStep(Input in,float dt) {
    using P=PipeRide;
    auto& p=player;
    auto& r=room();
    bool down=in.climb<-.5f;
    bool pressed=down && !pipe.pressed;
    pipe.pressed=down;
    if (pipe.phase==P::Off) {
        if (pipe.landing && p.grounded && !p.motion && !p.sinking) {
            pipe.landing=false;
            markGround();
            change();
        }
        bool descend=pressed && p.grounded;
        bool ascend=in.climb>.5f && !p.grounded && p.ceiling;
        if ((!descend && !ascend) || in.jump || cinematic() || turning() ||
            p.carrying || p.pulling() || p.climbing>=0 || p.hanging>=0) return false;
        for (unsigned i=0;i<r.info.tunnels;++i) {
            const auto& t=r.tunnels[i];
            if (!t.pipe() || !(t.mask&(1u<<r.side))) continue;
            auto at=t.center();
            float y=p.pos.y+Player::Height*.5f;
            float dx=fabsf(r.across(at)-r.across(p.pos));
            if (y<t.low.y || y>t.high.y ||
                dx>fabsf(r.across(t.high)-r.across(t.low))*.5f) continue;
            pipe.phase=P::Intake;
            pipe.target=t.destination();
            pipe.descending=descend;
            pipe.setLip(t);
            pipe.time=0;
            if (ascend) p.pos=r.point(r.across(p.pos),p.pos.y,r.depth(at));
            p.speed=p.vertical=p.windup=p.jumpQueue=p.groundDelta=p.releaseDelta=0;
            p.motion=0;
            p.ceiling=p.grounded=false;
            p.pose(Idle);
            queuedTurn=0;
            lockDoor=true;
            looking=false;
            playAt(audio::Sound::PipeDown,p.pos);
            break;
        }
        if (pipe.phase==P::Off) return false;
    }
    const bool incoming=pipe.phase==P::Intake || pipe.phase==P::FadeOut;
    const bool fading=pipe.phase==P::FadeIn || pipe.phase==P::FadeOut;
    float speed=pipe.phase==P::Exit ? .875f : .75f;
    if (pipe.descending) speed*=incoming ? -1.f : -1.1f;
    p.pos.y+=dt*speed;
    pipe.time+=dt;
    p.timer+=dt;
    p.frameIndex=r.atTime(Idle,p.timer);
    if (fading) {
        float t=bounded(pipe.time/1.25f);
        if (!incoming) t=1-t;
        pipe.black=t*t*t;
        if (pipe.time<=1.25f) return true;
    } else {
        bool clear=pipe.phase==P::Exit && !pipe.descending;
        if (clear) {
            float x=r.across(p.pos);
            for (float dx=-Player::Radius+.001f;dx<Player::Radius;dx+=2*(Player::Radius-.001f)) {
                if (r.supports().nearest(x+dx,p.pos.y+.001f) ||
                    r.supports().nearest(x+dx,p.pos.y+Player::Height-.001f)) clear=false;
            }
        }
        if (!clear && pipe.time<=.75f) return true;
    }
    pipe.time=0;
    if (pipe.phase==P::Intake) pipe.phase=P::FadeOut;
    else if (pipe.phase==P::FadeOut) {
        unsigned origin=location,side=r.side,zoom=r.zoom(),dest=pipe.target;
        bool descending=pipe.descending;
        location=dest;
        entry=portal=0;
        clearSceneState();
        auto& next=room();
        next.side=side;
        next.previousZoom=zoom;
        pipe.phase=P::FadeIn;
        pipe.descending=descending;
        Vec3 center{};
        for (unsigned i=0;i<next.info.tunnels;++i) {
            const auto& t=next.tunnels[i];
            if (t.pipe() && t.destination()==origin) {
                center=t.center();
                pipe.setLip(t);
            }
        }
        p=Player{};
        p.pose(Idle);
        p.pos=center;
        p.pos.y+=(descending ? 1.25f : -1.25f)-Player::Height*.5f;
        p.grounded=false;
        camera=center;
        camera.y+=1;
        parkRails(16);
        pipe.arrived=true;
        pipe.pressed=down;
        pipe.black=1;
        settleWater();
        ++transitions;
        visit();
        playAt(audio::Sound::PipeUp,p.pos);
    } else if (pipe.phase==P::FadeIn) pipe.phase=P::Exit;
    else {
        if (!pipe.descending) {
            p.pos.y+=.5f;
            p.vertical=-1/Tick;
        }
        p.departure=p.pos.y;
        p.pose(Idle);
        pipe.phase=P::Off;
        pipe.black=0;
        pipe.landing=true;
    }
    return true;
}
