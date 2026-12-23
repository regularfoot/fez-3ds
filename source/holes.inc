// The volume is a box in world space. As in the volume controller, the
// collision ray runs through the whole projection, even behind scenery.
bool Game::mandatoryHoles() const {
    return location==AreaNuzuAbandonedB || location==AreaStargateRuins ||
           location==AreaWallInteriorHole;
}

void Game::resetHoles() {
    holes={};
    if (!story.holeCount(location)) return;
    auto& h=holes;
    // One random sample per visit, independent of how long we spent
    // drawing the last room. Rendering noise and puzzles use other streams.
    if (!holeSeed) holeSeed=(replayEpoch ? replayEpoch : calendar())|1u;
    h.seed=holeSeed;
    float roll=h.chance();
    holeSeed=h.seed;
    h.seed^=0x9e3779b9u*(location+1);
    if (!h.seed) h.seed=1;
    auto cubes=doorCubes();
    float chance=(cubes>32 ? 32 : cubes)/64.f;
    h.enabled=mandatoryHoles() || (known(location) && roll<chance);
}

int Game::intersectHole() const {
    if (!holes.enabled) return -1;
    const auto& r=room();
    const float sign=player.background ? -1.f : 1.f;
    const float x=sign*r.across(player.pos);
    const float y=player.pos.y+Player::Height*.5f+(player.pulling() ? .5f : 0.f);
    auto plane=r.collision(player.background);
    for (unsigned j=0;j<story.holeCount(location);++j) {
        const auto& v=story.holes[story.firstHole[location]+j];
        const float a=sign*r.across(v.low),b=sign*r.across(v.high);
        if (x<fminf(a,b) || x>fmaxf(a,b) || y<v.low.y-.3f || y>v.high.y+.3f) continue;
        const float front=fmaxf(sign*r.depth(v.low),sign*r.depth(v.high));
        bool blocked=false;
        for (const auto& p:plane.contacts(x,x)) {
            if (!p.active() || x>=p.hi || y>=p.y || y<p.bottom() ||
                (p.thin() && location==AreaPivotTwo)) continue;
            if (p.front()>=front-.25f) { blocked=true; break; }
        }
        if (!blocked) return int(j);
    }
    return -1;
}

bool Game::stepHoles(float dt) {
    auto& h=holes;
    const auto& r=room();
    if (turning() || sight.active) return false;
    const auto* group=story.holes+story.firstHole[location];
    float volume=0;
    for (unsigned j=0;j<story.holeCount(location);++j) {
        const auto& v=group[j];
        const auto pos=v.center();
        auto& fx=h.image[j];
        float dx=fabsf(r.across(camera)-r.across(pos))-.5f*fabsf(r.across(v.high)-r.across(v.low));
        float dy=fabsf(camera.y-pos.y)-.5f*(v.high.y-v.low.y);
        float zoom=r.fieldZoom(flow.store.worldScale);
        if (dx*zoom>37.5f || dy*zoom>22.5f) continue;
        if (act==Act::Free && !cinematic() && !player.carrying && !machines.locked() &&
            !player.freeFall && !player.sinking && !player.swimming()) hint(BlackHoleHelp);
        float x=r.across(player.pos)-r.across(pos),y=player.pos.y-pos.y;
        fx.age+=dt*.5f;
        // The original samples each colour separately during the first
        // two seconds. Generate one mask per tick, common to both eyes.
        fx.visible=7;
        if (fx.age<1) for (unsigned c=0;c<3;++c)
            if (h.chance()>=fx.age) fx.visible&=~(1u<<c);
        if (fx.visible&1) volume=fmaxf(volume,bounded(1-(sqrtf(x*x+y*y)-4)/28));
        bool glitch=h.chance()<(h.captive==int(j) ? .2f : dt*.5f);
        if (glitch && fx.age>1) {
            playAt(Fx(unsigned(Fx::Glitch1)+h.seed%3),pos);
            fx.mirror=uint8_t(h.seed&3);
        }
        float extent=3.f/16*(glitch ? h.chance()*16 : 1);
        for (auto& offset:fx.offset)
            offset={(h.chance()-.5f)*extent,(h.chance()-.5f)*extent,(h.chance()-.5f)*extent};
    }
    h.buzz=volume;
    if (h.captive<0) {
        if (cinematic() || recovery>0 || machines.locked() || player.sinking) return false;
        int j=intersectHole();
        if (j<0) return false;
        if (player.carrying) releaseBlock(false);
        machines.hand={};
        h.captive=j;
        h.time=0;
        const auto& v=group[j];
        float front=fmaxf(r.depth(v.low),r.depth(v.high));
        player.pos=r.point(r.across(player.pos),player.pos.y,front+.25f);
        player.grounded=player.jetpack=player.freeFall=false;
        player.climbing=player.hanging=-1;
        player.speed=player.vertical=player.windup=0;
        player.motion=0;
        player.pose(SuckedIn);
        playAt(Fx::SuckedIn,player.pos);
    }
    const auto& v=group[h.captive];
    auto center=v.center();
    float size=fabsf(r.depth(v.high)-r.depth(v.low));
    Vec3 target=r.point(r.across(center)+(player.left ? -.375f : .375f),
                        center.y-.25f-Player::Height*.5f,r.depth(center)+size+.6f);
    player.pos=mix(player.pos,target,.025f);
    h.time+=dt;
    player.timer=h.time;
    if (h.time>=r.length(SuckedIn)) respawn();
    else player.frameIndex=r.atTime(SuckedIn,h.time);
    return true;
}

