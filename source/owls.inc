int Game::owlIndex() const {
    switch (location) {
        case Waterfall: case AreaWaterfallAlt: return 0;
        case AreaVisitor: return 1;
        case AreaPivotOne: return 2;
        case AreaTree: return 3;
        default: return -1;
    }
}

void Game::resetOwls() {
    owlAnimation=owlCall=ghost=-1;
    ghostOpacity=0;
    roostCount=0;
    for (auto& o:owls) o={};
    const auto& r=room();
    unsigned previous=(history.flags[AreaOwl]>>10)&7;
    for (unsigned i=0;i<r.info.sprites;++i) {
        const auto& s=r.sprites[i];
        if (s.ghost()) ghost=int(i);
        if (s.type==EffectSprite && s.id==17) owlAnimation=int(i);
        if (s.type==EffectSprite && s.id==18) owlCall=int(i);
        if (!s.owl()) continue;
        unsigned index=location==AreaOwl ? s.npc() : 0;
        auto& o=owls[index];
        o.sprite=int(i);
        o.pos=s.pos;
        o.clip=s.idle;
        o.call=3+machines.chance()*8;
        if (location==AreaOwl && index<previous && index<owlCount()) {
            o.phase=OwlState::Perched;
            ++roostCount;
        }
    }
}

float Game::npcOpacity(unsigned i) const {
    const auto& s=room().sprites[i];
    if (s.animal() && patrols[s.patrol()-1].action==NpcClips::Gone) return 0;
    if (s.owl()) return owlState(s).phase==OwlState::Hidden ? 0 : 1;
    if (s.ghost()) return fmaxf(ghostOpacity,machines.lightning);
    return 1;
}

void Game::openRoost() {
    if (location!=AreaOwl || owlCount()<4 || (progress.solved[AreaOwl]&(1u<<30))) return;
    progress.solved[AreaOwl]|=1u<<30;
    dispatch(7,0);
    feedback(Reward::Secret,room().info.focus);
    change();
}

void Game::finishOwl(unsigned i) {
    int index=owlIndex();
    if (index<0 || (history.global&(16u<<index))) return;
    history.global|=16u<<index;
    progress.solved[location]|=1u<<29;
    auto& o=owls[0];
    o.phase=OwlState::Departing;
    o.age=o.speed=0;
    o.clip=room().sprites[owlAnimation].walk;
    o.left=room().across(player.pos)>room().across(room().sprites[i].pos);
    o.heading=room().point(o.left ? -1 : 1,0,0);
    playAt(Fx::BirdTakeOff,o.pos);
    change();
}

void Game::updateOwls(float dt) {
    if (ghost>=0) {
        bool talk=page>=0 && speaker==ghost;
        ghostOpacity=fminf(.5f,fmaxf(0,ghostOpacity+(talk ? 1 : -1)*.01f*dt/Tick));
    }
    if (owlAnimation<0 || owlCall<0 || phase!=Playing || cinematic()) return;
    const auto& r=room();
    const auto& poses=r.sprites[owlAnimation];
    const auto& idle=r.sprites[owlCall];
    bool roost=location==AreaOwl;
    int index=owlIndex();
    if (!roost && index<0) return;
    bool night=sun.hour>=20 || sun.hour<=4;
    if (roost && roostCount==4) openRoost();
    for (auto& o:owls) {
        if (o.sprite<0) continue;
        const auto& s=r.sprites[o.sprite];
        bool active=roost ? s.npc()<owlCount() : night && !(history.global&(16u<<index));
        auto action=[&](OwlState::Phase next,unsigned clip) {
            o.phase=next;
            o.clip=clip;
            o.age=0;
        };
        if (speaker==o.sprite && page>=0) {
            o.age+=dt;
            continue;
        }
        if (o.phase==OwlState::Hidden) {
            if (!active) continue;
            action(OwlState::FlyingIn,poses.idle);
            float dy=fmaxf(0,camera.y+7.5f/zoom()-s.pos.y);
            o.left=r.across({s.dx,0,s.dz})<0;
            o.heading=r.point(o.left ? -1 : 1,0,0);
            o.pos={s.pos.x-dy*1.5029511f*o.heading.x,s.pos.y+dy,s.pos.z-dy*1.5029511f*o.heading.z};
            o.speed=0;
        } else if (!active && o.phase!=OwlState::Departing && o.phase!=OwlState::FlyingOut) {
            action(OwlState::Departing,poses.walk);
            o.speed=0;
            o.heading=r.point(o.left ? -1 : 1,0,0);
            playAt(Fx::BirdTakeOff,o.pos);
        }
        float old=o.age;
        o.age+=dt;
        if (o.phase==OwlState::Departing && o.age>=r.length(o.clip)) {
            action(OwlState::FlyingOut,poses.idle);
            old=0;
        }
        if (o.phase==OwlState::FlyingIn || o.phase==OwlState::FlyingOut) {
            bool back=o.phase==OwlState::FlyingIn;
            float duration=r.length(o.clip);
            float phaseStep=o.age/duration;
            o.speed+=(1-o.speed)/30;
            float flap=1-fmodf(phaseStep+.75f,1);
            float dx=4*dt*o.speed*(.6f+.4f*flap);
            o.pos.x+=dx*o.heading.x;
            o.pos.z+=dx*o.heading.z;
            o.pos.y+=(back ? -3 : 3)*dt*o.speed*(.4f+.6f*flap);
            if (int(old/duration)!=int(phaseStep)) playAt(Fx::BirdFly,o.pos);
            if (back && o.pos.y<=s.pos.y) {
                o.pos=s.pos;
                action(OwlState::Landing,poses.talk);
                if (roost) {
                    ++roostCount;
                    auto& flags=history.flags[AreaOwl];
                    flags=(flags&~(7u<<10))|(roostCount<<10);
                    if (roostCount==4) openRoost();
                    change();
                }
            } else if (!back && (fabsf(r.across(o.pos)-r.across(camera))>12.5f/zoom()+1 ||
                       o.pos.y>camera.y+7.5f/zoom()+1)) {
                o.pos=s.pos;
                action(OwlState::Hidden,s.idle);
            }
        } else if (o.phase==OwlState::Perched) {
            o.left=r.across(o.pos)>r.across(player.pos);
            if ((o.call-=dt)<=0) {
                o.call=3+machines.chance()*8;
                action(OwlState::Calling,idle.idle);
                playAt(Fx::OwlHoot,o.pos);
            }
        } else if ((o.phase==OwlState::Calling || o.phase==OwlState::Landing) &&
                   o.age>=r.length(o.clip)) action(OwlState::Perched,s.idle);
    }
}
