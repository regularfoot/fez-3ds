// Trile physics and the four object puzzles. All screen-space queries
// use the active projection. Positions stay in level space across turns.
namespace {
bool pickupBody(unsigned k) {
    return k==Box || k==SinkBox || k==SuckBlock || k==Vase || k==Bomb || k==BigBomb || k==Tnt;
}
bool lightBody(unsigned k) { return k==Bomb || k==Vase; }
bool plateBody(unsigned k) { return k==FloorSwitch || k==StickySwitch || k==WeightSwitch; }
bool letterRoom(unsigned l) { return l==AreaZuZuish; }
bool gridRoom(unsigned l) { return letterRoom(l) || l==AreaZuUnfold || l==AreaZuTetris; }
Vec3 puzzleCenter(unsigned l) {
    return letterRoom(l) ? Vec3{13.5f,57.5f,14.5f} :
           l==AreaZuUnfold ? Vec3{9,57.5f,11} : Vec3{14.5f,19.5f,13.5f};
}
int blockAt(const Room& r,const Platform& p) {
    return p.shape() ? int(r.shapes[p.shape()-1].body) : -1;
}
// Only solid faces stop the hands. In the block puzzles the target
// must share a depth row with the obstacle, even during a correction.
bool clearForItem(const Room& r,float lo,float hi,float low,float high,float depth,
                  int ignored,bool spatial) {
    for (const auto& p:r.supports().window(lo,hi,low,high))
        if (p.active() && !p.kind && p.hi>lo && p.lo<hi && p.y>low && p.bottom()<high &&
            (!spatial || fabsf(p.depth-depth)<p.halfDepth()+.495f) &&
            blockAt(r,p)!=ignored) return false;
    return true;
}

// Clamp the front edge before enabling the collider. Otherwise moveBlock
// starts inside the wall and cannot detect the first crossing.
float itemReach(const Room& r,float x,float y,float depth,int dir,float reach,
                int ignored,bool spatial) {
    float edge=x+dir*(reach+.5f);
    for (const auto& p:r.supports().window(fminf(x,edge),fmaxf(x,edge),y-.495f,y+.495f)) {
        if (!p.active() || p.kind || p.y<=y-.495f || p.bottom()>=y+.495f ||
            (spatial && fabsf(p.depth-depth)>=p.halfDepth()+.495f) || blockAt(r,p)==ignored) continue;
        float gap=dir>0 ? p.lo-x : x-p.hi;
        if (gap>=0) reach=fminf(reach,gap-.5f);
    }
    return reach;
}

bool makeDropRoom(const Room& r,Player& player,int held,bool spatial) {
    float x=r.across(player.pos),y=player.pos.y,z=r.depth(player.pos);
    int dir=player.left ? -1 : 1;
    constexpr float reach=Player::Radius+.5f;
    float dx=itemReach(r,x,y+.5f,z,dir,reach,held,spatial);
    float target=x+dir*dx;
    if (!clearForItem(r,target-.495f,target+.495f,y+.005f,y+.995f,z,held,spatial)) return false;
    if (dx==reach) return true;
    // Back up only by the overlap, with room for Gomez behind the object.
    float back=target-dir*reach;
    if (reach-dx>1.001f || !clearForItem(r,fminf(x,back)-Player::Radius+.005f,
        fmaxf(x,back)+Player::Radius-.005f,y+.005f,y+Player::Height-.005f,z,held,spatial)) return false;
    if (player.grounded) {
        bool supported=false;
        constexpr float feet[]={0,Player::Radius-.001f,-Player::Radius+.001f};
        for (float offset:feet) {
            auto* floor=r.supports().floorAt(back+offset,y-.001f,z,y);
            if (floor && fabsf(floor->y-y)<.035f) supported=true;
        }
        if (!supported) return false;
    }
    player.pos=r.point(back,y,z);
    return true;
}
}

void Game::resetBlocks() {
    auto& a=machines;
    auto& r=room();
    a.hand={};
    a.blockTime=0;
    a.blockSolved=a.plates=false;
    for (unsigned j=0;j<r.info.items;++j)
        if (r.items[j].source()==FromBlocks && (progress.solved[location]&(1u<<j))) a.blockSolved=true;
    if (location==AreaZu4Side && (history.flags[location]&512)) a.blockSolved=true;
    unsigned slot=0;
    for (unsigned i=0;i<r.bodyCount;++i) {
        const auto& b=r.bodies[i];
        auto& m=a.poses[i];
        if (pickupBody(b.actor)) {
            m.grounded=true;
            if (a.blockSolved) {
                m.hidden=true;
                m.enable(false);
            }
        }
        if (plateBody(b.actor)) {
            a.plates=true;
            m.slot=int(slot++);
            if (m.slot<16 && (history.switches[location]&(1u<<m.slot))) {
                m.stage=4;
                m.amount=.8125f;
                m.shift({0,-m.amount,0});
            }
        }
        if (b.actor==Raft) {
            // The grouped wood tiles occupy a single square layer. Only
            // the two sewer puzzles and the lava raft touch solid supports.
            if (r.info.liquid!=Sewer || location==AreaSewerPivot || location==AreaSewerTreasureTwo) {
                for (unsigned k=0;k<r.shapeCount;++k) {
                    const auto& s=r.shapes[k];
                    if (s.body==i)
                        m.raftRadius=fmaxf(m.raftRadius,fabsf(s.center.x-b.pos.x)+s.size.x*.5f);
                }
            }
            if (r.info.liquid!=Sewer) continue;
            m.floating=true;
            m.shift({0,r.water-.3125f-b.pos.y,0});
        }
    }
}

void Game::moveBlock(unsigned i,float dt,int support) {
    auto& a=machines;
    const auto& r=room();
    const auto& b=r.bodies[i];
    auto& m=a.poses[i];
    if (m.hidden || m.disabled) return;
    if (b.actor==SuckBlock && (m.stage==2 || m.stage==3)) {
        socketStep(i,dt);
        return;
    }
    const bool bomb=b.actor==Bomb || b.actor==BigBomb;
    // The authored spawn is stable across turns until lifted or pushed.
    if (bomb && m.fuse<0 && m.grounded && !m.displacement.x && !m.displacement.y &&
        !m.displacement.z && !m.velocity.x && !m.velocity.y && !m.velocity.z) {
        m.floor=-1;
        return;
    }
    const Vec3 old=m.center(b);
    auto& v=m.velocity;
    float x=r.across(old),y=old.y,z=r.depth(old),vx=r.across(v);
    const bool raft=b.actor==Raft;
    if (raft) {
        // Buoyancy is shared by the whole group. The load sinks it by
        // four trixels, with the original 10% per-tick approach.
        m.amount+=((int(i)==support ? -.25f : 0)-m.amount)*.1f;
        m.time+=2*dt;
        float surface=r.water-.3125f+m.amount;
        if (y<=surface+.0625f || m.floating) {
            m.floating=true;
            float target=surface+.09375f*sinf(m.time);
            y+=fminf(.15f,fmaxf(-.15f,target-y));
            v.y=0;
        }
    }
    if (!m.floating) {
        v.y=fmaxf(-.4f/Tick,v.y-.4725f*dt/Tick);
        y+=v.y*dt;
    }
    float next=x+vx*dt;
    bool wasGrounded=m.grounded;
    m.floor=-1;
    m.grounded=false;
    float best=-1e6f,dist=1e6f;
    const Platform* ground=nullptr;
    unsigned facing=r.side;
    const float radius=raft ? m.raftRadius : .5f;
    if (radius) for (const auto& p:r.supports(facing).window(next-radius,next+radius,
            fminf(old.y,y)-.51f,fmaxf(old.y,y)+.51f)) {
        if (!p.solid() || p.hi<=next-radius+.001f || p.lo>=next+radius-.001f) continue;
        int other=blockAt(r,p);
        if (other==int(i)) continue;
        if (other>=0 && a.poses[other].disabled) continue;
        if (!p.kind && old.y-.499f<p.y && old.y+.499f>p.bottom()) {
            if (x<=p.lo-.499f && next>p.lo-.5f) { next=p.lo-.5f; vx=0; }
            if (x>=p.hi+.499f && next<p.hi+.5f) { next=p.hi+.5f; vx=0; }
        }
        if (next-radius+.001f>=p.hi || next+radius-.001f<=p.lo) continue;
        if ((v.y>0 || (raft && y>old.y)) && !p.kind && old.y+.5f<=p.bottom()+.001f && y+.5f>p.bottom()) {
            y=p.bottom()-.5f;
            v.y=0;
        }
        // Buoyant motion comes from the waterline, not velocity.y.
        // Never snap it to the hidden side of a ledge on the way up.
        if (raft && (y>old.y || p.y>old.y-.499f)) continue;
        if (p.y>old.y-.5f+.035f || p.y<y-.501f || v.y>0) continue;
        if (bomb && r.sealed(facing,fminf(p.hi-.001f,fmaxf(p.lo+.001f,next)),
                             p.y+.001f,p.depth)) continue;
        float depth=fabsf(p.depth-z);
        if (depth>p.halfDepth()+.49f && !r.supports().exposed(p,next)) continue;
        if (p.y>best || (p.y==best && depth<dist)) {
            best=p.y;
            dist=depth;
            ground=&p;
        }
    }
    if (ground) {
        if (b.actor==Vase && v.y< -4) {
            playAt(Fx::VaseBreak,m.center(b));
            m.hidden=true;
            m.enable(false);
            return;
        }
        // PickupsHost compares the incoming displacement per tick. The
        // small dust impact doubles the gain for a gently dropped heavy box.
        float impact=-v.y*Tick;
        if (!wasGrounded && !raft && impact>.05f) {
            float strength=bounded(impact/.2f);
            if (!lightBody(b.actor) && strength<=.5f) strength*=2;
            strength=fmaxf(.4f,strength);
            playAt(Fx::FloorHit,r.point(next,ground->y+.5f,z),strength,.3f-.6f*strength);
        }
        // The projected floor may be on the far side of a wall. It can
        // support the kitchen vase without pulling it through the facade.
        if (dist>ground->halfDepth()+radius-.01f &&
            !(b.actor==Vase && ground->depth>z && r.frontAt(next,y)>z+radius+.01f))
            z=ground->depth;
        if (raft) m.floating=false;
        y=ground->y+.5f;
        v.y=0;
        m.grounded=true;
        m.floor=blockAt(r,*ground);
        vx*=.85f;
        if (fabsf(vx)<.02f) vx=0;
    } else vx*=.9975f;
    if (!raft && y<r.minimumY-4) {
        m.place(b,b.pos);
        m.velocity={};
        m.grounded=false;
        return;
    }
    // A lit bomb keeps its projected trajectory, but must clear the
    // front of the scenery even before it acquires a landing surface.
    if ((b.actor==Bomb || b.actor==BigBomb) && m.fuse>=0) {
        for (const auto& wall:r.supports().window(next-.499f,next+.499f,y-.499f,y+.499f)) {
            if (!wall.active() || wall.maskOnly() || wall.thin() ||
                wall.hi<=next-.499f || wall.lo>=next+.499f ||
                wall.y<=y-.499f || wall.bottom()>=y+.499f) continue;
            int k=blockAt(r,wall);
            if (k>=0) {
                auto actor=r.bodies[k].actor;
                if (actor!=Breakable && actor!=PermanentWall && actor!=TntWall) continue;
            }
            z=fmaxf(z,wall.front()+.502f);
        }
    }
    Vec3 p=r.point(next,y,z);
    m.place(b,p);
    // The slot springs also accelerate along the hidden axis. Preserve
    // this component across floor contacts until the block reaches a slot.
    float cross=location==AreaZuTetris && m.grounded ? r.depth(v)*.85f : 0;
    v=r.point(vx,v.y,cross);
    if (int(i)==support) {
        player.pos.x+=p.x-old.x;
        player.pos.y+=p.y-old.y;
        player.pos.z+=p.z-old.z;
    }
    if (b.actor==SuckBlock) socketStep(i,dt);
}

void Game::updatePlates(float dt,int support) {
    auto& a=machines;
    const auto& r=room();
    for (unsigned i=0;i<r.bodyCount;++i) {
        const auto& b=r.bodies[i];
        if (!plateBody(b.actor)) continue;
        auto& m=a.poses[i];
        if (m.stage==4 && b.actor!=FloorSwitch) continue;
        bool person=int(i)==support && player.grounded;
        bool pressed=person,full=person && player.carrying;
        for (unsigned j=0;j<r.bodyCount;++j) {
            const auto& box=a.poses[j];
            if (box.floor!=int(i) || box.disabled) continue;
            full|=pressed || !lightBody(r.bodies[j].actor);
            pressed=true;
        }
        m.time+=dt;
        float before=m.amount;
        if (!pressed && m.stage!=5 && m.stage && (m.stage<3 || b.actor==FloorSwitch)) {
            playAt(Fx::SwitchHalfRelease,b.pos);
            m.stage=5;
            m.time=0;
        }
        switch (m.stage) {
            case 0:
                if (pressed) { m.stage=1; m.time=0; }
                break;
            case 1:
                m.amount=.1875f*bounded(m.time/.15f);
                if (m.time>=.15f) { m.stage=2; playAt(Fx::SwitchHalfPress,b.pos); }
                break;
            case 2:
                if (full) { m.stage=3; m.time=0; }
                break;
            case 3: {
                float t=bounded(m.time/.45f);
                m.amount=.1875f+t*t*.625f;
                if (t==1) {
                    m.stage=4;
                    playAt(Fx::SwitchPress,b.pos);
                    if (b.actor==WeightSwitch && m.slot>=0 && m.slot<16)
                        history.switches[location]|=1u<<m.slot;
                    dispatch(1,b.id);
                    change();
                }
                break;
            }
            case 5:
                m.amount=fmaxf(0,m.amount-dt/.75f);
                if (!m.amount) m.stage=0;
                break;
        }
        if (m.amount==before) continue;
        float delta=before-m.amount;
        m.shift({0,-m.amount,0});
        if (person) player.pos.y+=delta;
        for (unsigned j=0;j<r.bodyCount;++j) {
            auto& box=a.poses[j];
            if (box.floor!=int(i) || box.disabled) continue;
            Vec3 pos=box.displacement;
            pos.y+=delta;
            box.shift(pos);
            if (support==int(j)) player.pos.y+=delta;
        }
    }
}

void Game::releaseBlock(bool toss) {
    auto& h=machines.hand;
    if (h.index>=0 && !h.released) {
        auto& m=machines.poses[h.index];
        m.enable(true);
        m.grounded=false;
        float speed=.08f/Tick;
        m.velocity=toss ? room().point(player.speed*.5f+(player.left ? -speed : speed),
                                       player.vertical*.5f+speed,0) : Vec3{};
        h.released=true;
    }
    player.carrying=0;
}

void Game::carryStep(float dt) {
    auto& h=machines.hand;
    if (h.phase!=Handling::Holding || h.index<0) return;
    if (player.swimming() || player.sinking) { releaseBlock(false); h={}; return; }
    const auto& r=room();
    const auto& b=r.bodies[h.index];
    bool light=lightBody(b.actor);
    Clip leap=light ? CarryJump : CarryHeavyJump;
    bool flight=!player.grounded || player.windup>0;
    bool jump=flight || (player.clip==leap && player.timer<r.length(leap));
    bool walk=!jump && (enteringTunnel || fabsf(player.speed)>.12f);
    Clip clip=jump ? leap : light ? (walk ? CarryWalk : Carry) : (walk ? CarryHeavyWalk : CarryHeavy);
    player.pose(clip);
    player.timer+=dt*(jump ? 1.f : 1.2f);
    float t=player.timer;
    if (jump) {
        // Both carry jumps use eight equal cels. Hold the rise until the
        // apex and reserve the last two light cels (one heavy) for landing.
        float length=r.length(clip),land=length*(light ? .75f : .875f);
        if (!flight) t=fmaxf(t,land);
        else if (player.vertical<0) t=fminf(land-.001f,fmaxf(length*.5f,t));
        else t=fminf(t,length*.499f);
        player.timer=t;
        t=fminf(t,length-.001f);
    }
    unsigned frame=player.frameIndex=r.atTime(clip,t);
    // The animation's trixel offsets belong to the object, not Gomez.
    constexpr int walkY[][8]={{0,2,3,2,-1,2,3,2},{-1,-3,-2,0,-1,-3,-2,0}};
    constexpr int jumpX[][8]={{1,0,1,1,1,1,1,1},{-1,0,0,0,0,0,-1,-1}};
    constexpr int jumpY[][8]={{-3,3,2,-2,0,2,-3,-2},{-3,3,2,0,0,3,3,-3}};
    unsigned k=light ? 0 : 1;
    float dx=jump ? float(jumpX[k][frame&7]) : light ? 1 : 0;
    float dy=jump ? (light ? -5 : -10)+jumpY[k][frame&7] :
             walk ? (light ? -5 : -7)+walkY[k][frame&7] : light ? -5 : -10;
    auto& m=machines.poses[h.index];
    Vec3 point=r.point(r.across(player.pos)+(player.left ? -dx : dx)/16.f,
                       player.pos.y+(light ? 1.499f : 1.6865f)+dy/16.f,r.depth(player.pos));
    m.place(b,point);
}

bool Game::blockStep(Input input,float dt,int support) {
    const auto& r=room();
    auto& a=machines;
    auto& h=a.hand;
    if (support>=0 && r.bodies[support].actor==Spring && player.grounded) {
        player.departure=player.pos.y;
        player.launch(1);
        playAt(a.chance()<.5f ? Fx::BounceLow : Fx::BounceHigh,player.pos);
        player.vertical=.32f/Tick;
        player.sinceJump=.25f;
    }
    for (unsigned j=0;j<r.bodyCount;++j) {
        const auto& b=r.bodies[j];
        if (b.actor==Raft || pickupBody(b.actor)) moveBlock(j,dt,support);
    }
    if (a.plates) updatePlates(dt,support);
    if (gridRoom(location)) blockPuzzle(dt);
    if (h.phase==Handling::Holding) {
        // Puzzle blocks may overlap on screen while occupying separate rows.
        bool spatial=(gridRoom(location) || location==AreaZu4Side) && player.grounded;
        if (!input.interact || player.windup>0 || (player.background && !spatial)) return false;
        bool light=lightBody(r.bodies[h.index].actor);
        // The original updates facing before Throw/DropTrile. A weak
        // horizontal tilt between the two action thresholds does neither.
        if (fabsf(input.move)>.1f) player.left=input.move<0;
        bool down=input.climb<-.5f;
        bool toss=!down && (fabsf(input.move)>.5f || input.climb>.5f);
        if (!toss && (down || fabsf(input.move)<.25f)) {
            if (!makeDropRoom(r,player,h.index,spatial)) return false;
            player.speed=0;
            h.phase=Handling::Placing;
            playAt(light ? Fx::DropLightPickup : Fx::DropHeavyPickup,player.pos);
        } else if (toss && !player.background) {
            if (!light) player.speed=0;
            h.phase=Handling::Tossing;
            playAt(light ? Fx::ThrowLightPickup : Fx::ThrowHeavyPickup,player.pos);
        } else return false;
        h.time=0;
        if (h.phase==Handling::Tossing && player.clip==CarryHeavyJump && !light) {
            // PlayerAction.SyncAnimation starts ThrowHeavy from CarryHeavyJump
            // at EndStep * 3 / EndFrame. Convert that fractional frame to
            // seconds using the clip's actual (unequal) frame durations.
            unsigned count=r.count(ThrowHeavy);
            if (count>4) {
                for (unsigned j=0;j<3;++j) h.time+=r.frame(ThrowHeavy,j).seconds;
                h.time+=r.frame(ThrowHeavy,3).seconds*3.f/(count-1);
            }
        }
    }
    if (h.phase==Handling::None || h.phase==Handling::Pushing) {
        // Pushing is automatic when walking into a box. Let A interrupt it,
        // including the grounded ticks before the jump impulse.
        bool gripping=player.clip==Grab;
        if (player.background || !player.grounded || input.jump || player.windup>0 ||
            (!input.interact && !gripping && fabsf(input.move)<.25f)) {
            h={};
            return false;
        }
        int closest=-1;
        float distance=1.6f;
        for (unsigned j=0;j<r.bodyCount;++j) {
            const auto& b=r.bodies[j];
            const auto& m=a.poses[j];
            if (!pickupBody(b.actor) || m.disabled || m.hidden || !m.grounded ||
                (b.actor==SuckBlock && m.stage>=2)) continue;
            auto p=m.center(b);
            float dx=r.across(p)-r.across(player.pos);
            if (fabsf(dx)<.3f || fabsf(dx)>=distance || fabsf(p.y-player.pos.y-.5f)>.525f) continue;
            if (!input.interact && (dx*input.move<0 || fabsf(dx)>Player::Radius+.56f ||
                (gripping && (dx<0)!=player.left))) continue;
            if (fabsf(r.depth(player.pos)-r.depth(p))>.85f &&
                r.frontAt(r.across(p),p.y)>r.depth(p)+.51f) continue;
            distance=fabsf(dx);
            closest=int(j);
        }
        if (closest<0) { h={}; return false; }
        auto& m=a.poses[closest];
        const auto& b=r.bodies[closest];
        Vec3 p=m.center(b);
        int dir=r.across(p)<r.across(player.pos) ? -1 : 1;
        player.left=dir<0;
        bool stacked=false;
        for (unsigned j=0;j<r.bodyCount;++j) stacked|=a.poses[j].floor==closest;
        if (input.interact && !stacked) {
            float x=r.across(p),from=r.across(player.pos);
            bool spatial=gridRoom(location) || location==AreaZu4Side;
            // Check the approach and the upward sweep before disabling
            // the object. A refused lift must leave the pickup untouched.
            if (!clearForItem(r,x-.496f,x+.496f,p.y+.496f,p.y+1.496f,r.depth(p),closest,spatial) ||
                !clearForItem(r,fminf(x,from),fmaxf(x,from),player.pos.y+.005f,
                              player.pos.y+Player::Height-.005f,r.depth(p),closest,spatial)) {
                h={};
                return false;
            }
            h={};
            h.phase=Handling::Lifting;
            playAt(lightBody(b.actor) ? Fx::LiftLightPickup : Fx::LiftHeavyPickup,p);
            h.index=closest;
            m.enable(false);
            m.floor=-1;
            m.grounded=false;
            m.velocity={};
            if ((b.actor==Bomb || b.actor==BigBomb) && m.fuse<0) m.fuse=0;
            // Lift moves the pickup onto the player's row. Snapping the
            // player to the pickup can put the lift behind the facade.
            player.pos=r.point(r.across(p)-dir*.6875f,player.pos.y,r.depth(player.pos));
            player.carrying=lightBody(b.actor) ? 1 : 2;
            player.speed=0;
        } else {
            // A resting grip must not reserve the block in blockPuzzle.
            if (gripping && h.phase==Handling::None && !input.interact && fabsf(input.move)<.25f) {
                player.timer=fminf(player.timer+dt,r.length(Grab)-.001f);
                player.frameIndex=r.atTime(Grab,player.timer);
                return true;
            }
            if (h.index!=closest) {
                h.time=gripping ? player.timer : 0;
                if (!gripping) playAt(Fx::GrabPickup,p);
            }
            h.phase=Handling::Pushing;
            h.index=closest;
            h.time+=dt;
            float thrust=2.35f*input.move*(stacked ? .5f : 1);
            bool pushing=h.time>=r.length(Grab) && fabsf(input.move)>=.25f;
            if (pushing)
                m.velocity=r.point((r.across(m.velocity)+.15f*thrust)*.85f,0,0);
            player.speed=0;
            player.pos=r.point(r.across(p)-dir*(Player::Radius+.5f),player.pos.y,r.depth(p));
            player.pose(pushing ? Push : Grab);
            player.timer=pushing ? player.timer+dt : fminf(h.time,r.length(Grab)-.001f);
            player.frameIndex=r.atTime(player.clip,player.timer);
            return true;
        }
    }
    if (!h.busy()) return false;
    const auto& b=r.bodies[h.index];
    bool light=lightBody(b.actor),throwing=h.phase==Handling::Tossing,placing=h.phase==Handling::Placing;
    Clip clip=throwing ? (light ? Throw : ThrowHeavy) : placing ? (light ? DropTrile : DropHeavy) :
              light ? Lift : LiftHeavy;
    // Handling consumes the normal movement tick. Keep the existing jump
    // and collisions running under the throw/drop animation, even after
    // the object has left the hands. Do not start a second action here.
    if (((throwing || placing) && !player.grounded) || (throwing && light && player.speed!=0)) {
        Input air{};
        air.jumpHeld=input.jumpHeld;
        player.tick(r,air,dt);
        if (r.loops()) wrapHeight();
        if (player.swimming() || player.sinking || player.freeFall) {
            if (player.sinking) drowned=submergedLanding();
            if (player.freeFall) player.pose(AirPanic);
            if (!h.released) releaseBlock(false);
            h={};
            return true;
        }
    }
    h.time+=dt;
    player.pose(clip);
    player.timer=fminf(r.length(clip)-.001f,h.time);
    unsigned frame=player.frameIndex=r.atTime(clip,player.timer);
    auto& m=a.poses[h.index];
    int dir=player.left ? -1 : 1;
    if (!throwing) {
        constexpr int liftLight[][2]={{0,0},{0,0},{1,2},{4,9},{8,14},{9,14},{10,10},{10,11}};
        constexpr int liftHeavy[][2]={{0,0},{0,0},{0,0},{1,1},{2,3},{4,7},{7,12},{8,13},{10,9},{11,10}};
        unsigned last=light ? 7 : 9;
        // Drop reverses the first five light or eight heavy frames. Using
        // the entire lift leaves a vase nine trixels up and breaks it.
        unsigned index=placing ? r.count(clip)-1-frame : frame;
        if (index>last) index=last;
        auto& offset=light ? liftLight[index] : liftHeavy[index];
        float x=r.across(player.pos)+dir*((placing ? .8125f : .6875f)-offset[0]/16.f);
        m.place(b,r.point(x,player.pos.y+.5f+offset[1]/16.f,r.depth(player.pos)));
    } else if (!h.released) {
        constexpr int offsets[][4][2]={{{-1,-1},{1,2}},{{1,1},{1,0},{2,0},{7,4}}};
        unsigned last=light ? 1u : 3u;
        auto& offset=offsets[light ? 0 : 1][frame<last ? frame : last];
        float x=r.across(player.pos),z=r.depth(player.pos);
        float y=player.pos.y+((light ? 19 : 17)+offset[1])/16.f;
        float reach=((light ? 1 : 0)+offset[0])/16.f;
        reach=itemReach(r,x,y,z,dir,reach,h.index,false);
        m.place(b,r.point(x+dir*reach,y,z));
        if (frame>last) releaseBlock(true);
    }
    if (h.time>=r.length(clip)) {
        if (h.phase==Handling::Lifting) {
            h.phase=Handling::Holding;
            carryStep(0);
        } else {
            releaseBlock(throwing);
            h={};
            // After setting a heavy object down Gomez still grips it.
            // Release the hand here so gravity and puzzle sockets resume.
            if (player.grounded) player.pose(placing && !light ? Grab : Idle);
            else player.animate(r,{},0,false,false);
        }
    }
    return true;
}

void Game::socketStep(unsigned i,float dt) {
    auto& a=machines;
    const auto& r=room();
    auto& m=a.poses[i];
    const auto& b=r.bodies[i];
    if (m.stage==3 || m.hidden) return;
    if (m.stage==4 && (m.wait-=dt)>0) return;
    Vec3 p=m.center(b);
    if (m.stage==2) {
        const auto& slot=r.bodies[m.slot];
        m.wait+=dt;
        Vec3 center={slot.params[0],slot.params[1],slot.params[2]};
        Vec3 out=Room::unproject(slot.flags&3,0,0,1-bounded(m.wait/.5f));
        m.place(b,{center.x+out.x,center.y,center.z+out.z});
        if (m.wait<.5f) return;
        if (m.slot==int(i)) {
            unsigned accepted=0;
            for (unsigned j=0;j<r.bodyCount;++j)
                accepted+=r.bodies[j].actor==SuckBlock && a.poses[j].stage==3;
            playAt(Fx(unsigned(Fx::AcceptSuckBlock1)+(accepted&3)),p);
            m.stage=3;
            for (unsigned j=0;j<r.bodyCount;++j)
                if (r.bodies[j].actor==SuckBlock && a.poses[j].stage!=3) return;
            history.flags[location]|=512;
            a.blockSolved=true;
            dispatch(8,b.id);
            change();
        } else {
            m.stage=4;
            m.wait=.5f;
            // The incorrect piece is thrown back immediately. Suppress
            // re-entry during ejection without suspending its physics.
            m.velocity=Room::unproject(slot.flags&3,a.chance()<.5f ? -6 : 6,4.5f,0);
            m.grounded=false;
            a.strength=.1f;
            a.shake=.25f;
            playAt(Fx::Denied,m.center(b));
        }
        return;
    }
    m.stage=0;
    for (unsigned j=0;j<r.bodyCount;++j) {
        const auto& slot=r.bodies[j];
        if (slot.actor!=SuckBlock || (slot.flags&3)!=r.side || a.poses[j].stage==3) continue;
        Vec3 center={slot.params[0],slot.params[1],slot.params[2]};
        float dx=r.across(center)-r.across(p);
        if (fabsf(dx)>.875f || fabsf(center.y-p.y)>.6f) continue;
        m.slot=int(j);
        if (fabsf(dx)<.1f && fabsf(center.y-p.y)<.1f) {
            m.stage=2;
            m.wait=0;
            m.velocity={};
        } else {
            m.stage=1;
            m.velocity=r.point(r.across(m.velocity)+.25f*dt/Tick*dx/fmaxf(.1f,fabsf(dx)),0,0);
        }
        break;
    }
}

bool Game::slotsMatch() const {
    const auto& r=room();
    bool letters=letterRoom(location),unfold=location==AreaZuUnfold;
    if (!gridRoom(location) || (unfold && r.side)) return false;
    constexpr int nets[][2]={{-2,0},{-3,-1},{-3,-5},{-4,-6}};
    constexpr unsigned glyphs[]={0,4,1,0,1,5,2,1};
    constexpr unsigned faces[]={2,0,1,0,1,2,2,2};
    unsigned netMasks[4]{},slots=0,count=0;
    Vec3 center=puzzleCenter(location);
    for (unsigned j=0;j<r.bodyCount;++j) {
        const auto& b=r.bodies[j];
        if (b.actor!=Box && b.actor!=SinkBox) continue;
        const auto& m=machines.poses[j];
        auto p=m.center(b);
        if (m.hidden || !m.grounded || m.disabled || machines.hand.index==int(j) ||
            fabsf(m.velocity.x)+fabsf(m.velocity.y)+fabsf(m.velocity.z)>.001f) return false;
        int layer=int(roundf(p.y-center.y));
        if (layer<0 || layer>1 || fabsf(p.y-center.y-layer)>.03125f) return false;
        ++count;
        if (letters) {
            if (layer!=0) return false;
            unsigned rank=0;
            for (unsigned k=0;k<r.bodyCount;++k) if (r.bodies[k].actor==Box &&
                r.across(machines.poses[k].center(r.bodies[k]))<r.across(p)) ++rank;
            // Instance.Phi stores a signed quarter-turn biased by two.
            unsigned face=(2-r.side-b.flags-unsigned(m.quarter))&3;
            if (rank>=8 || b.extra!=glyphs[rank] || face!=faces[rank]) return false;
            slots|=1u<<rank;
        } else if (unfold) {
            int x=int(roundf(p.x-center.x));
            if (fabsf(p.x-center.x-x)>.03125f) return false;
            for (unsigned k=0;k<4;++k) {
                int dx=x-nets[k][1-layer];
                if (dx>=0 && dx<3) netMasks[k]|=1u<<(dx+layer*3);
            }
        } else {
            int x=int(roundf((p.x-center.x)/1.75f)),z=int(roundf((p.z-center.z)/1.75f));
            if (hypotf(p.x-center.x-1.75f*x,p.z-center.z-1.75f*z)>.1f) return false;
            if (x== -1 && z==0) slots|=1u<<layer;
            else if (!layer) {
                if (x==0 && z== -1) slots|=4;
                if (x==1 && z==1) slots|=8;
                if (x==0 && z==1) slots|=16;
                if (x==1 && z== -1) slots|=32;
            }
        }
    }
    if (letters) return count==8 && slots==255;
    if (unfold) {
        for (auto mask:netMasks) if (count==6 && mask==63) return true;
        return false;
    }
    return count==4 && (slots==15 || slots==51);
}

void Game::blockPuzzle(float dt) {
    auto& a=machines;
    const auto& r=room();
    if (a.blockSolved) return;
    auto center=puzzleCenter(location);
    bool tetris=location==AreaZuTetris,unfold=location==AreaZuUnfold,letters=letterRoom(location);
    if (unfold && r.side && !a.blockTime) return;
    if (!a.blockTime) {
        // On the Tetris floor each row must be visible from either axis.
        // Settle recently moved pieces first. A tower and Gomez's footing
        // stay together even if another piece shares the same depth.
        int support=tetris || letters ? standingOn() : -1;
        unsigned order[256],count=0;
        for (unsigned i=0;i<r.bodyCount;++i) {
            if (r.bodies[i].actor!=Box && r.bodies[i].actor!=SinkBox) continue;
            auto& m=a.poses[i];
            if (tetris && !m.grounded) m.time=elapsed;
            unsigned pos=count++;
            while (tetris && pos && a.poses[order[pos-1]].time<m.time) {
                order[pos]=order[pos-1];
                --pos;
            }
            order[pos]=i;
        }
        for (unsigned n=0;n<count;++n) {
            unsigned i=order[n];
            const auto& b=r.bodies[i];
            auto& m=a.poses[i];
            Vec3 p=m.center(b);
            if (!m.grounded || m.disabled || p.y<center.y-.01f || p.y>center.y+1.5f ||
                (a.hand.index>=0 && (a.hand.index==int(i) || a.hand.index==m.floor))) continue;
            if (unfold && !(p.z>9.5f || p.x>=11 || p.x<=6)) continue;
            float pitch=tetris ? 1.75f : 1;
            float extent=tetris ? 3 : letters ? 8 : 7;
            auto grid=[&](float v,float origin) {
                return origin+pitch*fmaxf(-extent,fminf(extent,roundf((v-origin)/pitch)));
            };
            float x=grid(p.x,center.x);
            float z=unfold ? p.z : grid(p.z,center.z);
            float dx=x-p.x,dz=z-p.z;
            float d=hypotf(dx,dz);
            if (d<1/64.f) {
                if (unfold) z=center.z+(p.y<center.y+.5f ? 1.f : 0.f);
                m.place(b,{x,p.y,z});
                m.velocity.x=m.velocity.z=0;
            } else {
                float force=.25f*dt/Tick/fmaxf(d,.1f);
                m.velocity.x+=dx*force;
                m.velocity.z+=dz*force;
                // The unprojected depth coordinate also snaps to its grid.
                Vec3 slide=r.point(0,0,r.depth(m.velocity)*dt);
                m.place(b,{p.x+slide.x,p.y,p.z+slide.z});
            }
            if ((!tetris && !letters) || d>.1f || p.y>center.y+.1f || support==int(i)) continue;
            p=m.center(b);
            bool tower=false;
            for (unsigned j=0;j<count;++j) tower|=a.poses[order[j]].floor==int(i);
            if (tower) continue;
            auto clear=[&](float depth,float padding) {
                for (unsigned j=0;j<count;++j) {
                    unsigned k=order[j];
                    if (k==i) continue;
                    auto q=a.poses[k].center(r.bodies[k]);
                    if (fabsf(q.y-p.y)<.001f && fabsf(r.depth(q)-depth)<padding) return false;
                }
                return true;
            };
            if (clear(r.depth(p),pitch)) continue;
            // Keep the search order in world space even on the rear faces.
            auto axis=r.point(0,0,1);
            if (letters) {
                // In the writing room separate two symbols at the same
                // depth using the alternating odd offsets of the puzzle.
                constexpr int rows[]={-1,1,-3,3,-5,5,-7,7};
                for (int row:rows) {
                    float depth=r.depth(center)+row*(axis.x+axis.z);
                    if (!clear(depth,1)) continue;
                    m.place(b,r.point(r.across(p),p.y,depth));
                    m.velocity=r.point(r.across(m.velocity),m.velocity.y,0);
                    break;
                }
                continue;
            }
            float side=(r.depth(p)-r.depth(center))*(axis.x+axis.z)<0 ? -1.f : 1.f;
            constexpr int rows[]={0,1,-1,2,-2};
            for (int row:rows) {
                float depth=r.depth(center)+row*side*(axis.x+axis.z)*pitch;
                if (!clear(depth,.9f*pitch)) continue;
                m.place(b,r.point(r.across(p),p.y,depth));
                m.velocity=r.point(r.across(m.velocity),m.velocity.y,0);
                break;
            }
        }
        if (a.hand.phase!=Handling::None || !slotsMatch()) return;
    }
    a.blockTime+=dt;
    float delay=tetris ? 1.f : 0;
    for (unsigned j=0;j<r.bodyCount;++j) {
        const auto& b=r.bodies[j];
        if (b.actor!=Box && b.actor!=SinkBox) continue;
        auto& m=a.poses[j];
        Vec3 p=m.center(b);
        if (tetris) {
            float t=bounded(a.blockTime);
            float scale=1.75f-.75f*t*t*t;
            auto collapse=[&](float x,float origin) {
                return fabsf(x-origin)>.5f ? origin+copysignf(scale,x-origin) : origin;
            };
            m.place(b,{collapse(p.x,center.x),p.y,collapse(p.z,center.z)});
        }
        m.enable(false);
        m.hidden=a.blockTime>=delay+2.5f;
    }
    if (a.blockTime<delay+2) return;
    for (unsigned j=0;j<r.info.items;++j) if (r.items[j].source()==FromBlocks) {
        if (!(progress.solved[location]&(1u<<j))) {
            progress.solved[location]|=1u<<j;
            if (letters) puzzle.flash=.4f;
            feedback(Reward::Secret,r.itemPos(j));
            change();
        }
    }
    if (a.blockTime>=delay+2.5f) a.blockSolved=true;
}
