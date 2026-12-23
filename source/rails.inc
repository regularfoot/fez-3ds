// A rail body is followed by its immutable ordered edges. An unwired gap
// connects only when its two endpoints coincide in the current projection.
void Game::parkRails(unsigned entrance) {
    auto& r=room();
    bool found=false;
    for (unsigned i=0;i<r.bodyCount;++i) {
        const auto& b=r.bodies[i];
        if (b.actor!=Rail) continue;
        found=true;
        auto& m=machines.poses[i];
        bool end=entrance<=16 && (b.flags&(1u<<entrance));
        m={};
        m.dirty=true;
        m.slot=end ? int(b.extra)-1 : 0;
        m.spin=end ? -1 : 1;
        if (end) m.place(b,r.bodies[i+b.extra].pivot);
    }
    if (found) syncBodies();
}

void Game::railStep(unsigned i,bool rider,float dt) {
    auto& r=room();
    auto& m=machines.poses[i];
    const auto& b=r.bodies[i];
    Vec3 before=m.center(b);
    auto& p=player;
    if (!m.stage) {
        // The trigger occupies the single layer above the parked group.
        float y=p.pos.y+Player::Height*.5f-before.y;
        float half=b.params[r.side&1];
        if (!rider && (y<.5f || y>1.5f || fabsf(r.across(p.pos)-r.across(before))>half ||
                       p.background || !p.grounded)) return;
        m.stage=1;
        m.amount=1;
        playAt(audio::Sound::RailStart,before);
    }
    m.amount+=dt;
    if (m.wait>0 && (m.wait-=dt)<=0) playAt(audio::Sound::RailClunk,before,.1f);
    m.time+=dt;
    Vec3 center=before;
    for (unsigned step=0;step<=b.extra;++step) {
        auto pass=[&]() {
            return unsigned(m.slot)<b.extra && (r.bodies[i+1+m.slot].flags&(1u<<r.side));
        };
        if (!pass()) {
            m.spin=-m.spin;
            m.slot+=m.spin;
            if (!pass()) { m.time=0; break; }
        }
        const auto& edge=r.bodies[i+1+m.slot];
        float duration=edge.params[0];
        float fraction=duration ? bounded(m.time/duration) : 1.f;
        center=mix(edge.pos,edge.pivot,m.spin>0 ? fraction : 1-fraction);
        if (m.time+.000005f<duration) break;
        center=m.spin>0 ? edge.pivot : edge.pos;
        m.time=fmaxf(0,m.time-duration);
        if (m.amount<.1f) m.wait=.1f;
        else playAt(audio::Sound::RailClunk,center);
        m.amount=0;
        m.slot+=m.spin;
    }
    m.place(b,center);
    if (!rider) return;
    auto shift=[&](Vec3& v) {
        v.x+=center.x-before.x;
        v.y+=center.y-before.y;
        v.z+=center.z-before.z;
    };
    shift(p.pos);
    if (p.hanging>=0 || p.pulling()) {
        shift(p.hoistFrom);
        shift(p.hoistTo);
    }
}
