// RainHost uses one continuous system and short bursts on exposed triles.
// Simulate it in world space before either eye is submitted.
void RainSystem::splash(Vec3 at) {
    for (unsigned j=0;j<3 && splashes<Splashes;++j) {
        auto& p=spray[splashes++];
        p.pos={at.x+.3f*unit()-.15f,at.y,at.z+.3f*unit()-.15f};
        p.velocity={4*unit()-2,2+3*unit(),4*unit()-2};
        p.alpha=64+64*unit();
        p.age=0;
    }
}

void Game::rainStep(float dt) {
    auto& w=rain;
    const auto& r=room();
    bool stable=!turning() && !sight.active;
    float half=37.5f/fmaxf(zoom(),.01f);
    for (unsigned i=0;i<w.count;) {
        auto& p=w.drops[i];
        p.age+=dt;
        if (p.age>=.6f) { p=w.drops[--w.count]; continue; }
        p.pos.y-=50*dt;
        ++i;
    }
    for (unsigned i=0;i<w.splashes;) {
        auto& p=w.spray[i];
        p.age+=dt;
        if (p.age>=.275f) { p=w.spray[--w.splashes]; continue; }
        p.velocity.y-=.4f*dt/Tick;
        p.pos.x+=p.velocity.x*dt;
        p.pos.y+=p.velocity.y*dt;
        p.pos.z+=p.velocity.z*dt;
        ++i;
    }
    w.remainder+=60*dt;
    while (w.remainder>=1) {
        w.remainder-=1;
        for (unsigned i=0;i<10 && w.count<w.Drops;++i) {
            auto& p=w.drops[w.count++];
            p.pos={camera.x+60*w.unit()-30,camera.y+36*w.unit(),camera.z+60*w.unit()-30};
            p.age=0;
            p.length=3+3*w.unit();
            p.alpha=8+48*w.unit();
        }
    }
    if (stable && r.roofCount) {
        float center=r.across(camera);
        for (unsigned failed=0,placed=0;placed<3 && failed<25;) {
            const auto& roof=r.roofs[unsigned(w.unit()*r.roofCount)];
            Vec3 at=roof.contact();
            if (fabsf(r.across(at)-center)>half || fabsf(at.y-.5f-camera.y)>half*.6f) {
                ++failed;
                continue;
            }
            float u=w.unit(),v=w.unit();
            w.splash(roof.contact(u,v));
            ++placed;
        }
        if (w.unit()<.01f)
            w.splash({player.pos.x+Player::Radius*w.unit(),player.pos.y+Player::Height*1.125f,
                      player.pos.z+Player::Radius*w.unit()});
    }
    if (location==IndustrialCity) return;
    auto& a=machines;
    if (stable) {
        a.storm-=dt;
        w.distant-=dt;
    }
    auto thunder=[&](Fx sound,float pan,float gain) {
        sounds[soundSequence++%CueCapacity]={sound,0,pan,gain};
    };
    if (w.distant<=0) {
        w.distant=3+3*w.unit();
        auto sound=Fx(unsigned(Fx::ThunderDistant1)+unsigned(3*w.unit()));
        float pan=2*w.unit()-1;
        thunder(sound,pan,.75f+.25f*w.unit());
    }
    if (a.storm<=0) {
        a.storm=4+2*w.unit();
        a.flashes=w.unit()<.5f ? 1 : 2;
        a.flashRate=1.5f+2*w.unit();
        a.flashPower=.2f+.2f*w.unit();
        a.flashAge=-.2f;
        w.pan=2*w.unit()-1;
        w.right=r.point(1,0,0);
        float distance=(r.side&1 ? r.info.width : r.info.depth)*.5f;
        w.origin=r.point(r.across(camera)+w.pan*half,camera.y+20*w.unit()-10,r.depth(camera)-distance);
        thunder(Fx::ThunderRumble,w.pan,1);
    }
    a.lightning=w.bolt=0;
    if (a.flashAge>=.2f && !a.flashes) return;
    float t=bounded(a.flashAge/.2f);
    a.lightning=(1-t*t)*a.flashPower;
    a.flashAge+=dt*a.flashRate;
    if (a.flashes==1 && t*t>.5f) w.bolt=1;
    else if (!a.flashes && a.flashAge<0) w.bolt=-a.flashAge/.2f;
    if (a.flashAge>=.2f && a.flashes) {
        --a.flashes;
        a.flashAge=-.2f;
        a.flashRate=a.flashes ? 2+2*w.unit() : 1;
        a.flashPower=a.flashes ? .2f+.2f*w.unit() : 1;
        if (!a.flashes) thunder(Fx(unsigned(Fx::Thunder1)+unsigned(4*w.unit())),w.pan,1);
    }
}

