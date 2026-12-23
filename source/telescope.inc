// The fourth field spells the trigger sequence as big-endian ASCII.
// The gap after each symbol is part of its duration, even for zero.
int Game::Telescope::signal() const {
    constexpr char text[]="RTLTLTRTRTLT";
    if (index<0 || index>=int(sizeof(text)-1)*8) return 2;
    return (text[index/8]>>(7-index%8))&1;
}

void Game::Telescope::advance(float dt) {
    // Advance once per simulation tick, independent of eye count and
    // whether the renderer is skipping frames during a replay.
    if (direction!=3) return;
    remaining-=dt;
    if (remaining<=0) {
        if (++index>98) index=-1;
        remaining=signal()==0 ? .5f : .75f;
    }
}

bool Game::telescopeStep(Input in,float dt) {
    auto& t=scope;
    auto& r=room();
    if (!t.active()) {
        if (!in.interact || !player.grounded || cinematic() || turning() ||
            sight.active || machines.locked() || player.carrying || nav.closing>0) return false;
        const auto& optic=r.sprites[r.eyepiece];
        unsigned body=unsigned(optic.dx);
        const auto& m=machines.poses[body];
        if (r.side!=((unsigned(m.quarter)+3)&3)) return false;
        auto at=aroundY(optic.pos,r.bodies[body].pivot,m.angle.y);
        if (fabsf(r.across(at)-r.across(player.pos))>=.5f ||
            fabsf(player.pos.y+Player::Height*.5f-at.y)>=.5f) return false;
        t={};
        t.direction=r.side;
        t.phase=Telescope::Opening;
        queuedTurn=0;
        preview={};
        player.pose(GrabTomb);
        playAt(Fx::TurnAway,player.pos);
    } else {
        t.age+=dt;
        if (t.phase==Telescope::Release) {
            if (t.age>=r.length(LetGoTomb)) {
                player.pose(Idle);
                t={};
                return true;
            }
        } else if (t.phase==Telescope::Closing) {
            t.fade-=2*dt;
            if (t.fade<0) {
                t.phase=Telescope::Release;
                t.fade=t.age=0;
                player.pose(LetGoTomb);
                playAt(Fx::TurnBack,player.pos);
            }
        } else {
            t.fade=fminf(.75f,t.fade+dt);
            if (t.fade>=.75f) t.phase=Telescope::Viewing;
            if (in.interact || in.back || in.map) {
                t.phase=Telescope::Closing;
                t.fade=.75f;
            }
        }
    }
    player.frameIndex=r.atTime(player.clip,fminf(t.age,r.length(player.clip)-.001f));
    if (t.visible()) t.advance(dt);
    return true;
}
