// Scripted rewards, viewpoint patterns and the real-time clock tower.
// Included by adventure.cpp so both the native loop and host replays use
// exactly the same input history and collection rules.
void Game::awardCode(unsigned level,unsigned slot) {
    progress.solved[level]|=1u<<slot;
    progress.collected[level]|=1u<<slot;
}

void Game::markAliases(unsigned level,unsigned index) {
    if (level==AreaWatertowerSecret) history.global|=WorldHistory::MapCode;
    constexpr unsigned zu[]={Parlor,AreaZuHouseQr};
    constexpr unsigned sewer[]={AreaSewerQr,AreaZuThroneRuins,AreaZuHouseEmpty};
    auto resolve=[&](const unsigned* locations,unsigned size) {
        for (unsigned j=0;j<size;++j) {
            unsigned id=locations[j];
            const auto& r=levels[id];
            for (unsigned k=0;k<r.info.items;++k)
                if (r.items[k].kind==AntiCube) awardCode(id,k);
        }
    };
    if (levels[level].items[index].kind!=AntiCube) return;
    if (level==Parlor || level==AreaZuHouseQr) resolve(zu,2);
    if (level==AreaSewerQr || level==AreaZuThroneRuins || level==AreaZuHouseEmpty) resolve(sewer,3);
}

void Game::triggerPath(unsigned group,bool instant,bool reverse) {
    auto& r=room();
    for (unsigned j=0;j<r.info.motions;++j) {
        const auto& m=r.motions[j];
        if (m.group!=group || !m.triggered()) continue;
        if (instant) r.started[j]=-2;
        else if (r.started[j]==-1 || reverse!=r.reversing[j]) {
            // A reversal near the start of a level can seek further than
            // the level clock has run. Negative times are state sentinels.
            float run=r.started[j]<0 ? m.duration() :
                      fminf(m.duration(),motionTime-r.started[j]+r.seek[j]);
            r.seek[j]=m.duration()-run;
            r.started[j]=motionTime;
        }
        r.reversing[j]=reverse;
        if (m.persistent()) {
            if (reverse) history.moved[location]&=~(1u<<j);
            else history.moved[location]|=1u<<j;
        }
    }
}

static float clockAngle(unsigned index,float seconds) {
    constexpr float periods[]={60,3600,86400,604800};
    if (!index) seconds=roundf(seconds);
    return fmodf(seconds,periods[index])/periods[index]*float(2*M_PI);
}

bool Game::clockOpen(unsigned index) const {
    float a=index ? clockAngle(index,puzzle.age) : puzzle.red;
    return index ? fabsf(a-float(M_PI/2))<.125f : a>=1.1957964f && a<=1.6957964f;
}

void Game::resetPuzzle() {
    puzzle={};
    auto& r=room();
    for (unsigned j=0;j<r.info.motions;++j) {
        r.started[j]=(history.moved[location]&(1u<<j)) ? -2 : -1;
        r.reversing[j]=false;
        r.seek[j]=r.returnLift[j]=0;
    }
    if (location==RitualRoom && (progress.solved[location]&(1u<<16))) triggerPath(0,true);
    if (location==AreaClock) {
        puzzle.age=clockSeconds();
        puzzle.red=clockAngle(0,puzzle.age);
        for (unsigned i=0;i<r.info.items;++i)
            if (r.items[i].source()==FromClock && !taken(i)) puzzle.ticking=1;
    }
    r.movePlatforms(0);
    resetMechanisms();
    passage={};
    waterfall=inscription=-1;
    for (unsigned i=0;i<r.info.portals;++i)
        if (r.doors[i].passage()) passage.door=int(i);
    // Restore persistent volume switches without replaying the camera,
    // rumble, particles or the original animation.
    for (unsigned s=0;s<r.info.secrets;++s) {
        const auto& code=r.secrets[s];
        if (!(progress.solved[location]&(1u<<code.item))) {
            if (code.item<r.info.items && r.items[code.item].source()==FromFork) puzzle.fork=int(s);
            continue;
        }
        for (unsigned j=0;j<r.actionCount;++j) {
            const auto& a=r.actions[j];
            if (a.trigger!=6 || a.source!=code.source) continue;
            if (a.op==6) execute(a);
            if (a.op==9) waterfall=6.4f;
            if (a.op==10) inscription=a.x;
        }
    }
}

Vec3 Game::spawnCenter(Vec3 p) const {
    // SpawnTrileAt places the treasure just ahead of the visible surface,
    // then clamps the whole unit cube inside the authored level.
    const auto& r=room();
    float x=r.across(p),depth=r.frontAt(x,p.y);
    if (depth>-999)
        p=r.point(x,p.y,depth+1.5f+(r.side<2 ? .5f : -.5f));
    auto clamp=[](float c,float size) { return fmaxf(.5f,fminf(size-.5f,c)); };
    return {clamp(p.x,r.info.width),clamp(p.y,r.info.height),clamp(p.z,r.info.depth)};
}

void Game::startAppearance(unsigned i,Appearance::Phase mode,bool flash) {
    auto& x=puzzle.exhibits[i];
    x={mode,0,flash};
    Vec3 at=i==16 ? puzzle.bonusPos :
            (puzzle.moved&(1u<<i)) ? puzzle.positions[i] : room().itemPos(i);
    playAt(Fx::Respawn,at);
}

void Game::signalStep(float dt) {
    auto& a=puzzle;
    if (a.fork<0) return;
    auto& r=room();
    const auto& code=r.secrets[a.fork];
    if ((progress.solved[location]&(1u<<code.item)) || (a.waiting&(1u<<a.fork))) {
        a.volume=a.pan=0;
        a.music=1;
        a.fork=-1;
        return;
    }
    // A fork alternates 250 ms pulses and 400 ms gaps. The last signal
    // is followed by three gaps. Continue the beat across camera turns.
    auto tone=[&]() { return a.signal>=0 && a.signal<2*code.length && !(a.signal&1); };
    a.signalTime+=dt;
    while (a.signalTime>=(tone() ? .25f : .4f)) {
        a.signalTime-=tone() ? .25f : .4f;
        a.signal=(a.signal+1)%(2*code.length+2);
    }
    Vec3 center=r.itemPos(code.item);
    float x=bounded((fabsf(r.across(player.pos)-r.across(center))-.5f)/3);
    float y=bounded((fabsf(player.pos.y+Player::Height*.5f-center.y)-2)/3);
    float gain=bounded(1-hypotf(x,y));
    if (tone()) {
        a.pan=code.code[a.signal/2]==16 ? -1 : 1;
        a.volume=gain;
        a.music=1-gain*.8f;
    } else {
        float t=a.signalTime/.4f;
        a.volume*=fmaxf(1-t*t*t*t,.75f);
        a.music=1-gain*.6f-a.volume*.2f;
    }
}

bool Game::inPattern(const Secret& s) const {
    auto p=player.pos;
    p.y+=Player::Height*.5f;
    // The two pads around the monolith require real 3D containment.
    if (location==RitualRoom && (s.source==1 || s.source==2))
        return Volume{s.low,s.high}.inside(p);
    return projectedVolume(s.low,s.high,s.sides);
}

bool Game::projectedVolume(Vec3 low,Vec3 high,unsigned sides) const {
    const auto& r=room();
    if (sides && !(sides&(1u<<r.side))) return false;
    auto p=player.pos;
    p.y+=Player::Height*.5f;
    if (player.pulling()) p.y+=.5f;
    if (p.y<low.y || p.y>high.y) return false;
    auto x=r.across(p),lo=r.across(low),hi=r.across(high);
    if (x<fminf(lo,hi) || x>fmaxf(lo,hi)) return false;
    // Test the same projection as the player. A foreground block may
    // occlude a volume, including from the reverse side of a thin wall.
    float sign=player.background ? -1.f : 1.f;
    float front=fmaxf(sign*r.depth(low),sign*r.depth(high));
    const auto& support=r.collision(player.background);
    const auto* solid=support.nearest(sign*x,p.y);
    return !solid || solid->front()<front-.25f;
}

void Game::noteTurn(int direction) {
    if (direction!=1 && direction!=-1) return;
    auto& r=room();
    if (!r.info.secrets) return;
    auto& seq=puzzle.turns;
    memmove(seq,seq+1,sizeof(seq)-1);
    seq[sizeof(seq)-1]=direction>0 ? 32 : 16;
    for (unsigned j=0;j<r.info.secrets;++j) {
        const auto& s=r.secrets[j];
        if (s.item>=r.info.items || (progress.solved[location]&(1u<<s.item))) continue;
        auto src=r.items[s.item].source();
        if (src!=FromFork && src!=FromQR) continue;
        if (!memcmp(seq+sizeof(seq)-s.length,s.code,s.length)) {
            puzzle.waiting|=1u<<j;
            memset(seq,0,sizeof(seq));
            break;
        }
    }
}

void Game::solvePattern(unsigned j) {
    const auto& r=room();
    const auto& s=r.secrets[j];
    unsigned i=s.item;
    if (progress.solved[location]&(1u<<i)) return;
    progress.solved[location]|=1u<<i;
    unsigned src=i<r.info.items ? r.items[i].source() : 0;
    bool replace=src==FromFork || src==FromQR;
    if (i<r.info.items) {
        Vec3 point=r.itemPos(i);
        if (src==FromRitual) {
            // GlitchOut captures the moving art object's actual centre.
            // A later reload uses the level's recovery volume instead.
            for (unsigned k=0;k<r.bodyCount;++k) if (r.bodies[k].actor==Monolith) {
                puzzle.positions[i]=machines.poses[k].center(r.bodies[k]);
                puzzle.moved|=1u<<i;
                break;
            }
            startAppearance(i,Appearance::Replace);
        } else if (replace) {
            if (src==FromFork) playAt(Fx::ForkActivate,point);
            startAppearance(i,Appearance::Replace,true);
        } else {
            point=spawnCenter(point);
            puzzle.positions[i]=point;
            puzzle.moved|=1u<<i;
            startAppearance(i,Appearance::Reveal);
        }
        feedback(Reward::Secret,point);
    }
    if (!replace) dispatch(6,s.source);
    change();
}

void Game::secretStep(float dt) {
    signalStep(dt);
    if (!turning()) {
        auto& a=puzzle;
        a.flash=fmaxf(0,a.flash-dt);
        for (auto& x:a.exhibits) if (x.active()) {
            float before=x.age;
            x.age+=dt;
            if (x.flash && before<=2 && x.age>2) a.flash=.4f;
            if (x.age>(x.incoming() ? 2.25f : 2.5f)) x={};
        }
        if (!queuedTurn) {
            for (unsigned j=0;j<room().info.secrets;++j) if (a.waiting&(1u<<j)) {
                a.waiting&=~(1u<<j);
                solvePattern(j);
            }
            if (a.waitingBonus && player.grounded && !player.background) {
                a.bonus=a.waitingBonus;
                a.waitingBonus=0;
                Vec3 point=player.pos;
                point.y+=2+Player::Height*.5f;
                a.bonusPos=spawnCenter(point);
                startAppearance(16,Appearance::Reveal);
                feedback(Reward::Secret,a.bonusPos);
            }
        }
    }
    if (waterfall>=0) waterfall+=dt;
    if (inscription>=0) inscription+=dt;
    if (location==AreaClock) {
        // The slow hand takes seven real days, including time away
        // from the game. Keep frame deltas out of the saved clock.
        puzzle.age=clockSeconds();
        float target=clockAngle(0,puzzle.age);
        puzzle.red+=remainderf(target-puzzle.red,float(2*M_PI))*.1f;
        // Keep the smoothed angle in the same interval as the pickup
        // window. Crossing twelve must not close every subsequent minute.
        if (puzzle.red<0) puzzle.red+=float(2*M_PI);
        if (puzzle.red>=float(2*M_PI)) puzzle.red-=float(2*M_PI);
        auto& r=room();
        bool active=false;
        for (unsigned i=0;i<r.info.items;++i) {
            const auto& item=r.items[i];
            if (item.source()!=FromClock || taken(i)) continue;
            active=true;
            if (turning()) continue;
            bool next=clockOpen(item.variant);
            if (next==bool(puzzle.clocks&(1u<<i))) continue;
            puzzle.clocks^=1u<<i;
            startAppearance(i,next ? Appearance::Reveal : Appearance::Vanish);
        }
        if (!active) puzzle.ticking=fmaxf(0,puzzle.ticking-dt);
    }
    if (location==BellTower) {
        puzzle.sinceHit+=dt;
        float damping=bounded(.995f-puzzle.sinceHit*.0025f);
        auto swing=[&](float& a,float& speed) {
            speed*=damping;
            a+=speed*.1f;
            speed-=a*.01f;
        };
        swing(puzzle.angle.x,puzzle.velocity.x);
        swing(puzzle.angle.z,puzzle.velocity.z);
    }
}

bool Game::bellStep(Input in,float dt) {
    auto& r=room();
    unsigned i=0;
    while (i<r.info.items && r.items[i].source()!=FromBell) ++i;
    if (i==r.info.items) return false;
    bool solved=progress.solved[location]&(1u<<i);
    auto pos=r.items[i].pos;
    auto& b=puzzle;
    // BellHost queues up to ten presses, including presses while Gomez
    // turns away. The next hammer stroke has its own sound/impact clock.
    if (!solved && in.interact && player.grounded && !player.carrying &&
        page<0 && (b.bellTime || !cinematic()) &&
        fabsf(r.across(player.pos)-r.across(pos))<2 && fabsf(player.pos.y-pos.y+1)<1.5f &&
        b.stacked<10) ++b.stacked;
    if (!b.bellTime) {
        if (!b.stacked || solved) return false;
        --b.stacked;
        player.pose(GrabTomb);
        player.speed=0;
        b.strikeIn=fminf(.4f,r.length(GrabTomb))+.25f;
    } else if (b.stacked && !solved && !b.strikeIn && b.sinceHit>=.25f) {
        --b.stacked;
        b.strikeIn=.25f;
    }
    player.background=false;
    b.bellTime+=dt;
    player.timer+=dt;
    if (b.strikeIn>0 && (b.strikeIn-=dt)<=0) {
        b.strikeIn=0;
        player.pose(HitBell);
        player.timer=0;
        unsigned side=r.side;
        if (b.lastHit!=side) b.bellHits[side]=0;
        b.lastHit=side;
        ++b.bellHits[side];
        b.sinceHit=0;
        playAt(Fx(unsigned(Fx::BellHit1)+side),pos);
        auto force=r.point(0,0,.075f);
        b.velocity.x+=force.z;
        b.velocity.z-=force.x;
        constexpr unsigned required[]={1,6,3,10};
        if (!memcmp(b.bellHits,required,sizeof(required))) {
            progress.solved[location]|=1u<<i;
            b.stacked=0;
            startAppearance(i,Appearance::Replace);
            feedback(Reward::Secret,pos);
            change();
        }
    }
    if (player.timer>=r.length(player.clip)) {
        if (player.clip==GrabTomb) player.pose(HitBell);
        else if (player.clip==HitBell) player.pose(LetGoTomb);
        else if (player.clip==LetGoTomb) player.pose(Idle);
    }
    if (player.clip==Idle && !b.strikeIn && !b.stacked && b.sinceHit>=.25f)
        b.bellTime=0;
    player.frameIndex=r.atTime(player.clip,player.timer);
    return true;
}

void Game::checkSecret(uint8_t input) {
    if (!input || page>=0 || busy() || !fez || !dotDone || phase!=Playing) return;
    memmove(combination,combination+1,sizeof(combination)-1);
    combination[sizeof(combination)-1]=input;
    auto& local=puzzle.local;
    memmove(local,local+1,sizeof(local)-1);
    local[sizeof(local)-1]=input;
    const auto& r=room();
    for (unsigned j=0;j<r.info.secrets;++j) {
        const auto& s=r.secrets[j];
        if ((progress.solved[location]&(1u<<s.item)) || (puzzle.waiting&(1u<<j))) continue;
        unsigned src=s.item<r.info.items ? r.items[s.item].source() : 0;
        if (src==FromQR || src==FromFork) continue;
        if (src==FromRitual && !(progress.solved[location]&(1u<<16))) continue;
        if (!memcmp(local+sizeof(local)-s.length,s.code,s.length) && inPattern(s)) {
            puzzle.waiting|=1u<<j;
            memset(local,0,sizeof(local));
            break;
        }
    }
    // The flight code is available after either ending. It belongs to
    // this airborne action, not the player inventory or the save slot.
    constexpr uint8_t flight[]={1,1,1,1,64};
    if ((history.global&(WorldHistory::Finished32|WorldHistory::Finished64)) &&
        location!=Village && location!=Elders && location!=AreaVillageville3DEnd64 &&
        !memcmp(combination+sizeof(combination)-sizeof(flight),flight,sizeof(flight))) {
        memset(combination,0,sizeof(combination));
        player.jetpack=true;
    }
    // A global code awards a physical cube above the player. Losing it
    // by leaving the room must not mark the code as collected.
    if (puzzle.waitingBonus || puzzle.bonus || location==Elders) return;
    constexpr uint8_t achievement[]={32,32,16,32,32,16,16,16};
    constexpr uint8_t map[]={32,32,32,16,32,32,32,16};
    auto tail=combination+sizeof(combination)-8;
    if (!(history.global&WorldHistory::Achievement) && !memcmp(tail,achievement,8))
        puzzle.waitingBonus=WorldHistory::Achievement;
    if (!(history.global&WorldHistory::MapCode) && location!=AreaWatertowerSecret &&
        (inventory.mapMask&(1u<<8)) && !memcmp(tail,map,8))
        puzzle.waitingBonus=WorldHistory::MapCode;
}
