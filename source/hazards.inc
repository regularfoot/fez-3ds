// Bombs propagate along the visible axes. Each newly reached column
// schedules another blast a quarter-second later. Partial wall groups
// rebuild together, while removing the last piece persists the opening.
namespace {
bool wallActor(unsigned kind) {
    return kind==Breakable || kind==PermanentWall || kind==TntWall;
}
bool explosive(unsigned kind) {
    return kind==Bomb || kind==BigBomb || kind==Tnt;
}
}

void Game::resetHazards() {
    auto& a=machines;
    const auto& r=room();
    a.injury=a.lightning=0;
    a.storm=4+a.chance()*2;
    a.flashes=0;
    a.flashAge=1;
    rain.count=rain.splashes=0;
    rain.remainder=rain.bolt=0;
    rain.seed=a.seed|1u;
    rain.distant=3+3*rain.unit();
    a.damage=Idle;
    a.fatal=false;
    int slot=0;
    for (unsigned j=0;j<r.bodyCount;++j) {
        const auto& b=r.bodies[j];
        if (!wallActor(b.actor)) continue;
        auto& m=a.poses[j];
        if (b.group!=-1) {
            for (unsigned i=0;i<j;++i)
                if (r.bodies[i].group==b.group && wallActor(r.bodies[i].actor)) {
                    m.slot=a.poses[i].slot;
                    break;
                }
        }
        if (m.slot<0 && (b.group!=-1 || b.actor==PermanentWall)) m.slot=slot++;
        if (m.slot>=0 && m.slot<32 && (history.destroyed[location]&(1u<<m.slot))) {
            m.hidden=true;
            m.enable(false);
        }
    }
}

void Game::clearWall(unsigned i) {
    auto& m=machines.poses[i];
    m.hidden=true;
    m.enable(false);
    if (m.slot<0 || m.slot>=32) return;
    bool complete=true;
    const auto& r=room();
    for (unsigned j=0;j<r.bodyCount;++j)
        if (wallActor(r.bodies[j].actor) && machines.poses[j].slot==m.slot && !machines.poses[j].disabled)
            complete=false;
    for (unsigned j=0;j<r.bodyCount;++j) {
        auto& other=machines.poses[j];
        if (wallActor(r.bodies[j].actor) && other.slot==m.slot && other.disabled)
            other.rebuild=complete ? -1 : 1.5f;
    }
    if (complete) {
        history.destroyed[location]|=1u<<m.slot;
        change();
    }
}

float Game::hurtOpacity() const {
    bool hurt=machines.injury && machines.damage==Hurt;
    if (!player.sinking && !hurt) return 1;
    float elapsed=player.sinking ? player.immersion : machines.injury;
    float t=bounded(elapsed/(player.sinking && !drowned ? 2.f : 1.25f));
    float phase=t*t*t*1.5f;
    return bounded(2*(sinf(phase*float(10*M_PI))+.5f-1.25f*phase));
}

float Game::deathFade() const {
    if (reloadFade>0) return bounded(reloadFade/1.5f);
    if (player.sinking && drowned) return bounded(player.immersion-1.25f);
    if (machines.fatal && machines.damage==Hurt) return bounded(machines.injury-1.25f);
    return 0;
}

void Game::injure(Clip action,bool repel) {
    auto& a=machines;
    if (a.injury || recovery>0 || phase!=Playing) return;
    if (a.hand.index>=0) {
        if (a.hand.phase!=Handling::Pushing) releaseBlock(false);
        a.hand={};
    }
    a.handle=a.rider=-1;
    a.turn=0;
    a.damage=action;
    a.injury=.0001f;
    a.fatal=submergedLanding();
    player.pose(action);
    player.hanging=player.climbing=-1;
    player.motion=0;
    player.speed=player.vertical=0;
    if (repel) {
        player.speed=(player.left ? 1 : -1)*.0625f/Tick;
        player.vertical=.0625f/Tick;
        player.grounded=false;
    }
}

void Game::detonate(unsigned i) {
    const auto& r=room();
    auto& a=machines;
    const auto& b=r.bodies[i];
    auto& m=a.poses[i];
    bool large=b.actor==BigBomb;
    auto p=m.center(b);
    float x=r.across(p);
    playAt(b.actor==Tnt || b.actor==TntWall ? Fx::TntExplode : Fx::BombExplode,p);
    m.blast=0;
    m.fuse=-1;
    if (int(i)==a.hand.index ||
        hypotf(r.across(player.pos)-x,player.pos.y+Player::Height*.5f-p.y)<(large ? 3 : 1.5f))
        injure(Hurt);
    if (wallActor(b.actor)) clearWall(i);
    else {
        m.hidden=true;
        m.enable(false);
        m.rebuild=explosive(b.actor) ? .98f : -1;
    }
    float dx=player.pos.x-p.x,dy=player.pos.y-p.y,dz=player.pos.z-p.z;
    a.strength=(large ? .6f : .3f)*bounded(1-sqrtf(dx*dx+dy*dy+dz*dz)/15);
    a.shake=.75f;
    int range=large ? 2 : 1;
    for (int u=-range;u<=range;++u) for (int v=-range;v<=range;++v) {
        float col=x+u,y=p.y+v;
        float z=-1e6f;
        int target=-1;
        for (const auto& t:r.supports().contacts(col,col)) {
            if (!t.active() || col>=t.hi || t.bottom()>y || t.y<=y || t.front()<=z) continue;
            int k=blockAt(r,t);
            if (k>=0 && (a.poses[k].disabled || a.poses[k].fuse>=0)) continue;
            if (t.thin() && k<0) continue;
            target=k;
            z=t.front();
        }
        if (target<0) continue;
        const auto& other=r.bodies[target];
        if (wallActor(other.actor) || explosive(other.actor) || other.actor==Vase)
            a.poses[target].fuse=5.75f;
    }
}

bool Game::hazardStep(float dt,int support) {
    auto& a=machines;
    const auto& r=room();
    bool watchers=false;
    for (unsigned i=0;i<r.bodyCount;++i) {
        auto& m=a.poses[i];
        const auto& b=r.bodies[i];
        if (m.blast>=0 && (m.blast+=dt)>.98f) m.blast=-1;
        if (m.rebuild>=0 && (m.rebuild-=dt)<=0) {
            m.rebuild=-1;
            m.glitch=0;
            playAt(Fx::Respawn,b.pos,.68f);
            m.velocity={};
            m.shift({});
            m.hidden=false;
        }
        if (m.glitch>=0 && b.actor!=ClockHand) {
            m.glitch+=dt;
            if (b.actor==SuckBlock) {
                if (m.glitch>=2.5f) { m.hidden=true; m.glitch=-1; }
            } else if (m.glitch>=2.25f) {
                m.glitch=-1;
                m.enable(true);
                m.grounded=true;
                m.stage=0;
            }
        }
        if (m.fuse>=0) {
            if (m.fuse<=4 && m.fuse+dt>4 && (b.actor==Bomb || b.actor==BigBomb))
                playAt(Fx::BombCountdown,m.center(b));
            m.fuse+=dt;
            if (m.fuse>6) detonate(i);
        }
        if (b.actor==Crumbler && !m.disabled) {
            if (int(i)==support && !m.stage) {
                m.stage=1;
                playAt(Fx::CrumblerWarning,b.pos);
                m.time=0;
            }
            if (!m.stage) continue;
            m.time+=dt;
            if (m.time<.5f) {
                m.displacement={(a.chance()-.5f)*.08f,0,(a.chance()-.5f)*.08f};
            } else {
                playAt(Fx::CrumblerCrumble,b.pos);
                // All crumblers aligned in this projection fall together.
                for (unsigned j=0;j<r.bodyCount;++j) {
                    const auto& other=r.bodies[j];
                    if (other.actor!=Crumbler || fabsf(other.pos.y-b.pos.y)>.01f ||
                        fabsf(r.across(other.pos)-r.across(b.pos))>.01f) continue;
                    auto& q=a.poses[j];
                    q.hidden=true;
                    q.enable(false);
                    q.shift({});
                    q.rebuild=2;
                    if (int(j)==support) {
                        player.hanging=-1;
                        player.grounded=false;
                    }
                }
            }
        }
        watchers|=b.actor==Watcher;
    }
    if (watchers) watchStep(dt,support);
    if (location==AreaLava && !a.injury && !player.sinking) {
        float x=r.across(player.pos);
        for (const auto& p:r.supports().contacts(x-.27f,x+.27f)) {
            if (p.harmful() && p.hi>x-.27f && p.y>player.pos.y+.02f &&
                p.bottom()<player.pos.y+Player::Height-.02f &&
                fabsf(r.depth(player.pos)-p.depth)<p.halfDepth()+.5f) {
                injure(Hurt,true);
                break;
            }
        }
    }
    if (!a.injury) return false;
    a.injury+=dt;
    Clip clip=a.damage;
    if (clip==Hurt) {
        player.tick(r,{},dt);
        if (player.pos.y<r.minimumY-4) a.fatal=true;
    }
    player.pose(clip);
    player.timer=fminf(a.injury,r.length(clip)-.001f);
    player.frameIndex=r.atTime(clip,player.timer);
    if (a.injury>=(clip==CrushX ? 2.1f : clip==CrushY ? 1.75f : a.fatal ? 2.25f : 1.f)) {
        a.injury=0;
        if (a.fatal || clip!=Hurt) respawn(a.fatal && clip==Hurt);
        else player.pose(Idle);
    }
    return true;
}

void Game::watchStep(float dt,int support) {
    auto& a=machines;
    const auto& r=room();
    float x=r.across(player.pos),y=player.pos.y+Player::Height*.5f;
    // A watcher looks even without a partner. Its sight spans the whole
    // depth of the scene but the nearer trile hides a recessed watcher.
    auto visible=[&](unsigned i) {
        const auto& p=r.bodies[i].pos;
        auto* face=r.supports().nearest(r.across(p),p.y);
        return face && face->shape() && r.shapes[face->shape()-1].body==i;
    };
    float sign=r.side==1 || r.side==2 ? -1.f : 1.f;
    float half=Player::Height*.5f;
    for (unsigned i=0;i<r.bodyCount;++i) {
        const auto& b=r.bodies[i];
        if (b.actor!=Watcher) continue;
        auto& m=a.poses[i];
        float rate=.25f,amount=1.f/16;
        if (!m.stage) {
            float dx=sign*(x-r.across(b.pos)),dy=y-b.pos.y;
            bool width=dx>=-.5f-Player::Radius && dx<=.4f+Player::Radius;
            bool height=dy>=-.45f-half && dy<=.4f+half;
            if (height && dx>=-8.5f-Player::Radius && dx<=8.4f+Player::Radius)
                m.velocity=r.point(dx<-.5f ? -sign : sign,0,0);
            else if (width && dy>=-8.45f-half && dy<=8.4f+half)
                m.velocity={0,dy<-.5f ? -1.f : 1.f,0};
            else { m.velocity={}; rate=.1f; }
        } else if (m.stage==2) rate=1;
        else if (m.stage==3) rate=0;
        else if (m.stage==4) { amount=-.5f/16; rate=.05f; }
        else if (m.stage==5) { amount=0; rate=.1f; }
        m.eyeOffset=mix(m.eyeOffset,{amount*m.velocity.x,amount*m.velocity.y,amount*m.velocity.z},rate);
    }
    // Both members must see the player from opposite directions.
    for (unsigned i=0;i<r.bodyCount;++i) {
        const auto& b=r.bodies[i];
        if (b.actor!=Watcher) continue;
        auto& m=a.poses[i];
        if (!m.stage && !a.injury && player.hanging<0 && visible(i)) {
            for (unsigned j=i+1;j<r.bodyCount;++j) {
                const auto& c=r.bodies[j];
                auto& n=a.poses[j];
                if (c.actor!=Watcher || n.stage || !visible(j)) continue;
                float horizontal=r.across(m.velocity);
                bool opposed=horizontal && horizontal==-r.across(n.velocity);
                bool vertical=m.velocity.y && m.velocity.y==-n.velocity.y;
                if (!opposed && !vertical) continue;
                float len=vertical ? c.pos.y-b.pos.y : r.across(c.pos)-r.across(b.pos);
                if (len*(vertical ? m.velocity.y : horizontal)<=2) continue;
                m.slot=int(j);
                n.slot=int(i);
                m.stage=n.stage=1;
                playAt(Fx::WatcherSee,b.pos);
                m.amount=n.amount=fminf(8,(fabsf(len)-31.f/32)*.5f);
                m.wait=n.wait=m.time=n.time=0;
                break;
            }
        }
        if (!m.stage || int(i)>m.slot || m.slot<0) continue;
        auto& n=a.poses[m.slot];
        const auto& c=r.bodies[m.slot];
        bool vertical=m.velocity.y!=0;
        constexpr float radius=31.f/64;
        // A pair shares the warning, but each body travels until it
        // actually collides or reaches the eight-trile range. Turning
        // during the warning can remove the other jaw from its path.
        auto step=[&](unsigned index,BodyPose& pose,const Body& body,bool audible) {
            Vec3 dir=pose.velocity;
            auto stage=[&](unsigned next) {
                pose.time=pose.wait=0;
                if (next==3 && audible) playAt(Fx::WatcherCollide,pose.center(body));
                pose.stage=next;
            };
            float old=pose.displacement.x*dir.x+pose.displacement.y*dir.y+pose.displacement.z*dir.z;
            float offset=old;
            pose.time+=dt;
            switch (pose.stage) {
                case 1:
                    offset=a.chance()*.03125f;
                    if (pose.time>=1) { offset=0; stage(2); }
                    break;
                case 2: {
                    pose.wait+=(15-pose.wait)*.025f;
                    offset+=pose.wait*dt;
                    bool hit=false;
                    auto p=pose.center(body);
                    float u=r.across(p),du=r.across(dir);
                    if (vertical || du) {
                        auto plane=r.supports();
                        float lo=u-radius+fminf(0,du*(offset-old));
                        float hi=u+radius+fmaxf(0,du*(offset-old));
                        for (const auto& tile:plane.contacts(lo,hi)) {
                            if (!tile.solid() || (tile.kind && dir.y>=0)) continue;
                            if (tile.shape()) {
                                unsigned owner=r.shapes[tile.shape()-1].body;
                                if (owner==index || owner==unsigned(pose.slot)) continue;
                            }
                            if (!vertical && (p.y+radius<=tile.bottom() || p.y-radius>=tile.y)) continue;
                            float gap=vertical ? (dir.y>0 ? tile.bottom()-p.y-radius : p.y-radius-tile.y)
                                               : (du>0 ? tile.lo-u-radius : u-radius-tile.hi);
                            if (gap<-.001f || old+gap>offset) continue;
                            if (!plane.exposed(tile,(fmaxf(tile.lo,lo)+fminf(tile.hi,hi))*.5f)) continue;
                            offset=old+fmaxf(0,gap);
                            hit=true;
                        }
                        float across=vertical ? fabsf(r.across(b.pos)-r.across(c.pos)) : fabsf(b.pos.y-c.pos.y);
                        // For opposing movements the swept contact is
                        // midway while both are free to travel.
                        if (across<2*radius && old<=pose.amount && offset>=pose.amount) {
                            offset=pose.amount;
                            hit=true;
                        }
                    }
                    if (hit || offset>=8) stage(3);
                    break;
                }
                case 3:
                    if (pose.time>1.5f) stage(4);
                    break;
                case 4:
                    pose.wait+=(2-pose.wait)*.025f;
                    offset=fmaxf(0,old-pose.wait*dt);
                    if (offset==0) stage(5);
                    break;
                case 5:

                    break;
            }
            Vec3 shift={dir.x*offset,dir.y*offset,dir.z*offset};
            if (support==int(index)) {
                Vec3 delta={shift.x-pose.displacement.x,shift.y-pose.displacement.y,
                            shift.z-pose.displacement.z};
                auto carry=[&](Vec3& at) { at.x+=delta.x; at.y+=delta.y; at.z+=delta.z; };
                carry(player.pos);
                carry(player.hoistTo);
                carry(player.hoistFrom);
                if (pose.stage==2 || pose.stage==4) a.watchLift=delta.y;
                x=r.across(player.pos);
                y=player.pos.y+Player::Height*.5f;
            }
            pose.shift(shift);
        };
        step(i,m,b,true);
        step(unsigned(m.slot),n,c,false);
        // Keep the faster member paired until both have withdrawn.
        if (m.stage==5 && n.stage==5 && m.time>.5f && n.time>.5f) m.stage=n.stage=0;
        if (m.stage!=2 && m.stage!=3) continue;
        if (!vertical && fabsf(r.across(m.velocity))<.5f) continue;
        auto p=m.center(b);
        auto q=n.center(c);
        float lo=vertical ? p.y : r.across(p),hi=vertical ? q.y : r.across(q);
        if (lo>hi) { float z=lo; lo=hi; hi=z; }
        float extent=vertical ? Player::Height*.5f : Player::Radius;
        float at=vertical ? y : x;
        // A camera turn can separate an attacking pair by many triles.
        // Crushing needs contact with BOTH jaws in the current view.
        if (at<lo-radius || at>hi+radius) continue;
        if (vertical) {
            if (fabsf(x-r.across(p))>=radius+Player::Radius ||
                fabsf(x-r.across(q))>=radius+Player::Radius) continue;
        } else if (fabsf(y-p.y)>=radius+half || fabsf(y-q.y)>=radius+half) continue;
        if (hi-lo<2*(radius+extent)) injure(vertical ? CrushY : CrushX);
        else {
            at=fminf(hi-radius-extent,fmaxf(lo+radius+extent,at));
            if (vertical) player.pos.y=at-extent;
            else player.pos=r.point(at,player.pos.y,r.depth(player.pos));
        }
    }
}
