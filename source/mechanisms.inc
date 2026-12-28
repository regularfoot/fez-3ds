// Shared by the simulator and diagnostic builds. In each room the render
// transform may be between two stops. Collision shapes are reconstructed
// from their original coordinates, never from a previous rounded AABB.
namespace {
constexpr float QuarterTurn=float(M_PI/2);
Vec3 aroundY(Vec3 p,Vec3 center,float radians) {
    float x=p.x-center.x,z=p.z-center.z;
    float c=cosf(radians),s=sinf(radians);
    return {center.x+x*c+z*s,p.y,center.z+z*c-x*s};
}
Vec3 axisTurn(Vec3 v,unsigned axis) {
    switch (axis) {
        case 1:return {v.y,-v.x,v.z};     // front, -Z
        case 2:return {v.x,v.z,-v.y};
        case 3:return {-v.y,v.x,v.z};
        case 4:return {v.x,-v.z,v.y};
        case 6:return {-v.z,v.y,v.x};
        default:return {v.z,v.y,-v.x};
    }
}
Vec3 spinAngle(unsigned axis,float t) {
    if (axis==5 || axis==6) return {0,axis==5 ? t : -t,0};
    return Room::unproject((axis+3)&3,0,0,-t);
}
float turnCurve(float u) {
    u=bounded(u);
    return u<.5f ? 8*u*u*u*u : 1-2*(1-u)*(1-u);
}
int byLeftEdge(const void* a,const void* b) {
    const auto& x=*static_cast<const Platform*>(a);
    const auto& y=*static_cast<const Platform*>(b);
    // Keep ties in the same order as the imported projection. Sorting
    // only by the left edge made a reloaded skull or moving wall select
    // a different support after turning it away and back.
    if (x.lo!=y.lo) return x.lo<y.lo ? -1 : 1;
    if (x.hi!=y.hi) return x.hi<y.hi ? -1 : 1;
    if (x.base!=y.base) return x.base<y.base ? -1 : 1;
    if (x.depth!=y.depth) return x.depth<y.depth ? -1 : 1;
    if (x.kind!=y.kind) return int(x.kind)-int(y.kind);
    if (x.surface!=y.surface) return int(x.surface)-int(y.surface);
    if (x.motion!=y.motion) return int(x.motion)-int(y.motion);
    if (x.height!=y.height) return int(x.height)-int(y.height);
    if (x.thickness!=y.thickness) return int(x.thickness)-int(y.thickness);
    return int(x.flags)-int(y.flags);
}
void sortContacts(Platform* list,unsigned count) {
    // Translation of a single crate only changes a few columns. For
    // large rotations switch to a bounded whole-projection sort.
    unsigned moved=0;
    for (unsigned i=1;i<count;++i) {
        if (byLeftEdge(list+i,list+i-1)>=0) continue;
        Platform p=list[i];
        unsigned j=i;
        do { list[j]=list[j-1]; --j; } while (j && byLeftEdge(list+j-1,&p)>0);
        list[j]=p;
        moved+=i-j;
        if (moved>count*2) {
            qsort(list,count,sizeof(Platform),byLeftEdge);
            break;
        }
    }
}

// Most of a tower stays sorted when a single floor turns. Merge the
// changed shapes in the same order used for a full projection sort.
void mergeTurn(Platform* list,unsigned count,const Room& room,const BodyPose* poses) {
    constexpr unsigned capacity=384;
    static Platform turns[capacity];
    unsigned n=0,kept=0;
    bool ordered=true;
    for (unsigned j=0;j<count;++j) {
        const auto& p=list[j];
        if (p.shape() && poses[room.shapes[p.shape()-1].body].dirty) {
            if (n==capacity) {
                for (unsigned k=0;k<n;++k) list[kept+k]=turns[k];
                sortContacts(list,count);
                return;
            }
            turns[n++]=p;
        } else {
            if (kept && byLeftEdge(list+kept-1,&p)>0) ordered=false;
            if (n) list[kept]=p;
            ++kept;
        }
    }
    if (!ordered) sortContacts(list,kept);
    qsort(turns,n,sizeof(Platform),byLeftEdge);
    while (n) {
        if (kept && byLeftEdge(list+kept-1,turns+n-1)>0) {
            --kept;
            list[kept+n]=list[kept];
        } else {
            --n;
            list[kept+n]=turns[n];
        }
    }
}
}

void Game::syncBodies() {
    Room& r=room();
    bool changed=false,rotated=false;
    for (unsigned i=0;i<r.bodyCount;++i) {
        if (!machines.poses[i].dirty) continue;
        changed=true;
        rotated|=r.bodies[i].actor==RotatingGroup;
    }
    if (!changed) return;
    for (unsigned view=0;view<4;++view) {
        const auto& range=r.views[view];
        bool sort=false;
        const unsigned end=rotated ? r.movingRange[view+1] : r.rotatingStart[view];
        for (unsigned k=r.movingRange[view];k<end;++k) {
            auto& p=r.platforms[r.movable[k]];
            if (!p.shape()) continue;
            const auto& s=r.shapes[p.shape()-1];
            const auto& m=machines.poses[s.body];
            if (!m.dirty) continue;
            const auto& b=r.bodies[s.body];
            Vec3 v={s.center.x-b.pivot.x,s.center.y-b.pivot.y,s.center.z-b.pivot.z};
            Vec3 dims=b.actor==Watcher ? Vec3{31.f/32,31.f/32,31.f/32} : s.size;
            unsigned axis=b.actor==SpinBlock ? b.flags&7 : 5;
            unsigned q=b.actor==Bolt ? 0 : unsigned(m.quarter)&3;
            for (unsigned j=0;j<q;++j) {
                v=axisTurn(v,axis);
                dims=axisTurn(dims,axis);
            }
            Vec3 center={v.x+b.pivot.x+m.displacement.x,v.y+b.pivot.y+m.displacement.y,
                         v.z+b.pivot.z+m.displacement.z};
            float x=(view&1) ? -center.z : center.x;
            float z=(view&1) ? center.x : center.z;
            float w=fabsf(view&1 ? dims.z : dims.x);
            float d=fabsf(view&1 ? dims.x : dims.z);
            float h=fabsf(dims.y);
            if (view&2) { x=-x; z=-z; }
            sort|=p.lo!=x-w*.5f || p.hi!=x+w*.5f || p.depth!=z || p.base!=center.y+h*.5f ||
                  p.kind!=s.face[(view+(axis==5 ? 4-q : axis==6 ? q : 0))&3] ||
                  bool(p.flags&32768)!=m.disabled;
            p.lo=x-w*.5f;
            p.hi=x+w*.5f;
            p.depth=z;
            p.base=center.y+h*.5f;
            p.y=p.base+r.offsets[p.motion];
            p.height=uint8_t(roundf(h*16));
            p.thickness=uint16_t(roundf(d*32));
            p.kind=s.face[(view+(axis==5 ? 4-q : axis==6 ? q : 0))&3];
            p.setDisabled(m.disabled);
            if (bands.base==r.platforms.data+range.first)
                bands.expand(r.movable[k]-range.first,p);
            r.maxWidth=fmaxf(r.maxWidth,w);
        }
        if (sort) {
            // Moving groups often change height without passing a neighbour.
            // Static pairs remain ordered. Inspect only the two neighbours
            // of each moving contact before reordering a full projection.
            bool crossed=false;
            for (unsigned k=r.movingRange[view];k<end && !crossed;++k) {
                unsigned j=r.movable[k];
                const auto* p=r.platforms.data+j;
                crossed=(j>range.first && byLeftEdge(p,p-1)<0) ||
                        (j+1<range.first+range.count && byLeftEdge(p,p+1)>0);
            }
            if (!crossed) continue;
            if (bands.base==r.platforms.data+range.first) bands.base=nullptr;
            if (rotated && range.count>=1024)
                mergeTurn(r.platforms.data+range.first,range.count,r,&machines.poses[0]);
            else sortContacts(r.platforms.data+range.first,range.count);
            r.indexMovable(view);
        }
    }
    if (r.initialClimbs.data) {
        // Keep the index held by Gomez stable across turns. Transform
        // both ends of each grip from its original face, without drift.
        for (unsigned i=0;i<r.info.climbs;++i) {
            const auto& original=r.initialClimbs[i];
            if (original.body()<0) continue;
            const auto& m=machines.poses[original.body()];
            if (!m.dirty) continue;
            const auto& b=r.bodies[original.body()];
            Vec3 v=Room::unproject(original.side(),original.lo,original.bottom,original.depth);
            v.x-=b.pivot.x;
            v.z-=b.pivot.z;
            unsigned q=unsigned(m.quarter)&3;
            for (unsigned k=0;k<q;++k) v=axisTurn(v,5);
            v.x+=b.pivot.x+m.displacement.x;
            v.z+=b.pivot.z+m.displacement.z;
            auto& c=r.climbs[i];
            c.orient((original.side()+q)&3);
            float sign=c.side()&2 ? -1.f : 1.f;
            c.lo=sign*(c.side()&1 ? -v.z : v.x);
            c.hi=c.lo+original.hi-original.lo;
            c.depth=sign*(c.side()&1 ? v.x : v.z);
            c.bottom=original.bottom+m.displacement.y;
            c.top=original.top+m.displacement.y;
        }
    }
    bool cleared=false;
    for (unsigned i=0;i<r.bodyCount;++i) {
        auto& m=machines.poses[i];
        unsigned a=r.bodies[i].actor;
        if (m.dirty && m.disabled && (a==Breakable || a==PermanentWall || a==TntWall))
            cleared=true;
        m.dirty=false;
    }
    // A blast can remove the wall that kept Gomez on the rear plane.
    if (cleared && phase==Playing && !turning()) {
        player.determineBackground(r);
        if (player.grounded && player.climbing<0 && player.hanging<0 && !player.swimming())
            player.hugWalls(r);
        if (player.door(r)>=0) lockDoor=false;
    }
}

int Game::standingOn() const {
    const auto& r=room();
    if (player.climbing>=0) return r.climbs[player.climbing].body();
    bool grip=player.hanging>=0 || player.pulling();
    if (!r.shapeCount || (!player.grounded && !grip)) return -1;
    Vec3 point=grip ? player.hoistTo : player.pos;
    float x=r.across(point),z=r.depth(point);
    // Match the footprint used by Player::tick. A carried box widens
    // it enough to stand on a corner that bare feet would miss.
    const float radius=player.collisionRadius();
    int body=-1;
    float best=1e6f;
    for (const auto& p:r.supports().contacts(x-radius,x+radius)) {
        if (!p.shape() || !p.active() || fabsf(point.y-p.y)>.0125f ||
            fabsf(z-p.depth)>p.halfDepth()+.001f || p.hi<x-radius) continue;
        float score=fabsf(x-(p.hi+p.lo)*.5f)+fabsf(z-p.depth);
        if (score<best) {
            best=score;
            body=int(r.shapes[p.shape()-1].body);
        }
    }
    return body;
}

void Game::storeTurn(unsigned i) {
    auto& p=machines.poses[i];
    if (p.slot<0 || p.slot>=4) return;
    unsigned shift=8*p.slot;
    auto& saved=history.turns[location];
    saved=(saved & ~(255u<<shift))|((unsigned(p.quarter)&255u)<<shift);
    change();
}

void Game::settleWater() {
    auto& r=room();
    if (r.info.liquid==Dry) return;
    // In the original an entrance below the water line always leaves a
    // trile of air. Only ordinary water shares a delta between rooms.
    float y=player.pos.y+Player::Height*.5f;
    if (y<=r.water) {
        r.water=y-1;
        if (r.info.liquid==Water && (history.global&WorldHistory::WaterChanged))
            history.waterOffset(r.water-r.info.water);
    }
    if (location==AreaSewerStart) r.water=r.water>21.75f ? 24.5f : 19;
}

void Game::crystals(unsigned milliseconds,bool initial) {
    auto& r=room();
    if (!r.cmy()) { crystalMs=0; return; }
    crystalMs+=milliseconds;
    int grip=player.hanging>=0 || player.pulling() ? standingOn() : -1;
    for (unsigned i=0;i<r.bodyCount;++i) {
        const auto& b=r.bodies[i];
        if (b.actor!=Crystal) continue;
        auto& m=machines.poses[i];
        unsigned stepTime=unsigned(uint64_t(crystalMs)*unsigned(b.params[0])%960000);
        unsigned step=stepTime/60000,next=(step+1)&15;
        bool on=b.flags&(1u<<step);
        if (!initial && on && m.disabled) {
            unsigned sample=(b.extra>>((b.flags&(1u<<(step+16))) ? 16 : 0))&65535u;
            if (sample) playAt(Fx(sample-1),b.pos);
        }
        if (!initial && !on && !m.disabled && grip==int(i)) {
            player.hanging=-1;
            player.grounded=false;
            player.pose(Idle);
        }
        m.enable(on);
        m.hidden=!on;
        // Flicker before the falling edge is visual only. Keep the
        // physical surface until the actual beat, even between flashes.
        if (on && !(b.flags&(1u<<next)) && stepTime%60000>27000) {
            unsigned phase=((stepTime%60000-27000)*6+16500)/33000;
            m.hidden=phase%3==0;
        }
    }
    syncBodies();
}

static void poseClock(BodyPose& m,unsigned k,float age,float red) {
    // All four art objects are offset from the same shaft. The two
    // side faces start on the opposite side of their orbit to the mesh.
    float theta=k ? clockAngle(k,age) : red;
    float c=1.45f*cosf(theta);
    m.angle={k==1 ? -theta : k==3 ? theta : 0,0,k==0 ? -theta : k==2 ? theta : 0};
    m.displacement={k==0 ? 1.125f-c : k==2 ? c-1.125f : 0,1.45f*sinf(theta),
                    k==1 ? 1.125f+c : k==3 ? -1.125f-c : 0};
}

void Game::orbitStep(float dt) {
    auto& r=room();
    auto& a=machines;
    // The slowest wheel makes one revolution in 16 pi seconds. All
    // others complete integral revolutions in the same interval.
    a.orbit=fmodf(a.orbit+dt,float(16*M_PI));
    for (unsigned i=0;i<r.bodyCount;++i) {
        const auto& b=r.bodies[i];
        if (b.actor!=Orrery) continue;
        auto& m=a.poses[i];
        float theta=a.orbit*b.params[0];
        m.angle.y=theta+b.params[3];
        if (!b.extra) continue;
        Vec3 center{b.params[1],b.pos.y,b.params[2]};
        auto p=aroundY(b.pos,center,theta);
        const auto& parent=a.poses[b.extra-1].displacement;
        m.displacement={p.x-b.pos.x+parent.x,0,p.z-b.pos.z+parent.z};
    }
}

// Moving contacts retain their source group. In existing F3DD files a
// stationary fork has no shape ID: its two unit cells are centred on the
// stem, with a top-only cap at the origin and a non-solid mask below it.
static bool rumblerCell(const Room& r,const Body& b,unsigned view,const Platform& p) {
    if (p.shape()) return false;
    if (p.motion) return r.motions[p.motion-1].group==unsigned(b.group);
    if (b.actor!=Fork || p.thin() || p.height!=16 || p.thickness!=32) return false;
    float x=Room::across(view,b.pos);
    return p.lo==x-.5f && p.hi==x+.5f && p.depth==Room::depth(view,b.pos) &&
           ((p.base==b.pos.y && p.kind==1) || (p.base==b.pos.y-1 && p.kind==2));
}

static void syncReplacement(Game& g,unsigned index,bool initial) {
    auto& r=g.room();
    const auto& b=r.bodies[index];
    auto& m=g.machines.poses[index];
    unsigned src=b.actor==Bell ? FromBell : b.actor==Fork ? FromFork : FromQR;
    unsigned j=0;
    while (j<r.info.items && r.items[j].source()!=src) ++j;
    if (j==r.info.items) return;
    const auto& show=g.puzzle.exhibits[j];
    m.glitch=show.active() ? show.age : -1;
    bool hidden=(g.progress.solved[g.location]&(1u<<j)) && !show.active();
    if (!initial && hidden==m.hidden) return;
    m.hidden=hidden;
    if (b.group<0) return;
    m.enable(!hidden);

    // Restore contacts too when a cached room is reused by an unsolved slot.
    // A pull-up has already released its tile index but still owns the lip.
    auto& player=g.player;
    bool grip=player.hanging>=0 || player.pulling();
    Vec3 at=grip ? player.hoistTo : player.pos;
    float x=r.across(at),z=r.depth(at);
    float radius=grip ? 0.f : player.collisionRadius();
    bool lost=false;
    for (unsigned view=0;view<4;++view) {
        const auto& range=r.views[view];
        for (unsigned k=range.first;k<range.first+range.count;++k) {
            auto& p=r.platforms[k];
            if (!rumblerCell(r,b,view,p)) continue;
            p.setDisabled(hidden);
            if (view==r.side && p.kind==1 && fabsf(at.y-p.y)<=.001f &&
                fabsf(z-p.depth)<=p.halfDepth()+.001f && x+radius>=p.lo && x-radius<=p.hi)
                lost=true;
        }
    }
    if (initial || !hidden || !lost || (!grip && !player.grounded)) return;
    // The anti-cube can be collected while hanging. Victory owns the pose
    // and resumes gravity itself once the presentation finishes.
    if (grip && !g.presenting()) player.detach({},false);
    else {
        player.hanging=-1;
        player.corner=0;
        player.grounded=false;
        player.motion=0;
        player.grace=player.groundDelta=0;
        player.departure=at.y;
    }
}

void Game::resetMechanisms() {
    auto& r=room();
    auto& a=machines;
    a.handle=a.rider=-1;
    a.orbit=a.watchLift=0;
    a.turn=a.shake=a.strength=a.waterSpeed=0;
    a.activated=a.disabled=a.regions=0;
    a.checkpoint=false;
    unsigned water=history.flags[location]&511;
    if (r.info.liquid==Water) {
        // Old controller saves recorded the wheel locally.
        unsigned wheel=history.flags[AreaWaterWheel]&511;
        if (wheel && !(history.global&WorldHistory::WaterChanged))
            history.waterOffset(float(wheel)-1-levels[AreaWaterWheel].info.water);
        r.water=r.info.water+history.waterOffset();
    } else {
        r.water=water ? float(water)-1 : r.info.water;
        if (water && r.info.liquid==Sewer) r.water+=(history.flags[location]>>24)/256.f;
    }
    for (unsigned k=0;k<r.actionCount;++k) a.timers[k]=-1;
    unsigned slot=0;
    for (unsigned i=0;i<r.bodyCount;++i) {
        auto& m=a.poses[i];
        m={};
        m.dirty=true;
        const auto& b=r.bodies[i];
        if (b.actor==Pivot || b.actor==Bookcase || b.actor==Bolt ||
            b.actor==Valve || b.actor==Tombstone) {
            if (slot<4) {
                m.slot=int(slot);
                m.quarter=int8_t(history.turns[location]>>(slot*8));
                ++slot;
                m.angle.y=QuarterTurn*(m.quarter%4);
            }
        }
        if (b.actor==Bolt) {
            m.quarter=int(fminf(b.params[1],fmaxf(b.params[0],float(m.quarter))));
            m.displacement.y=float(m.quarter);
            m.angle.y=QuarterTurn*(m.quarter%4);
        }
        if (b.actor==SpinBlock || b.actor==RotatingGroup)
            m.time=-b.params[1]-((b.actor==RotatingGroup && b.params[1]) ? .375f : 0);
        if (b.actor==Geyser) m.time=-b.params[0];
        if (b.actor==Fork || b.actor==Qr || b.actor==Bell) syncReplacement(*this,i,true);
        if (b.actor==ClockHand) {
            poseClock(m,b.flags,puzzle.age,puzzle.red);
            for (unsigned j=0;j<r.info.items;++j)
                if (r.items[j].source()==FromClock && r.items[j].variant==b.flags) m.hidden=taken(j);
        }
    }
    resetBlocks();
    resetHazards();
    parkRails(entry);
    crystals(0,true);
    syncBodies();
}

void Game::execute(const ScriptAction& action) {
    auto& r=room();
    auto& a=machines;
    switch (action.op) {
        case 1: triggerPath(action.target,false,action.x!=0); break;
        case 2:
            for (unsigned i=0;i<r.bodyCount;++i) {
                const auto& b=r.bodies[i];
                if (b.actor!=RotatingGroup || b.id!=action.target) continue;
                auto& p=a.poses[i];
                p.spin=int(action.x);
                p.time=0;
            }
            break;
        case 3: {
            a.waterTarget=action.y;
            a.waterSpeed=fabsf(action.x);
            // RaiseWater ends when its script expires, even if the absolute
            // limit is still far away. Earlier v14 packs left z unused.
            float seconds=action.z;
            if (!seconds && (action.trigger==2 || action.trigger==3)) {
                switch (location) {
                    case AreaSewerStart: case AreaSewerPivot: seconds=3; break;
                    case AreaSewerPillars: seconds=2; break;
                    case AreaWaterWheel: case AreaSewerHub: case AreaSewerToLava: seconds=1; break;
                }
            }
            if (seconds>0) {
                float travel=a.waterSpeed*seconds;
                a.waterTarget=fmaxf(r.water-travel,fminf(action.y,r.water+travel));
            }
            break;
        }
        case 4:
            for (unsigned i=0;i<r.bodyCount;++i)
                if (r.bodies[i].group==int(action.target)) {
                    auto& m=a.poses[i];
                    m.enable(false);
                    m.glitch=0;
                    playAt(Fx::Respawn,m.center(r.bodies[i]));
                }
            break;
        case 5:
            // ResolvePuzzle is a level condition, independent of the
            // collectible on the far side of the passage. All triggers
            // of a multi-block script share the same solution.
            if (!(progress.solved[location]&(1u<<30))) {
                progress.solved[location]|=1u<<30;
                if (location==Arch) hint(ArchHelp);
                feedback(Reward::Secret,r.info.focus);
                change();
            }
            break;
        case 6:
            for (unsigned i=0;i<r.info.portals;++i)
                if (r.doors[i].id==action.target) {
                    if (action.x) { a.activated|=1u<<i; a.disabled&=~(1u<<i); }
                    else { a.disabled|=1u<<i; a.activated&=~(1u<<i); }
                }
            break;
        case 7:
            if (!turning() && room().rotatable() && room().side!=unsigned(action.x)) {
                unsigned n=(unsigned(action.x)-r.side)&3;
                turn(n==3 ? -1 : int(n),0);
            }
            break;
        case 8: a.strength=action.x; a.shake=action.y; break;
        case 9:
            if (waterfall<0 && r.cascade.data) {
                waterfall=0;
                for (unsigned j=0;j<r.info.sprites;++j) {
                    const auto& s=r.sprites[j];
                    if (s.type==Decoration && (s.id&65535)==action.target)
                        playAt(Fx::BigWaterfallOpening,s.pos);
                }
            }
            break;
        case 10: inscription=0; break;
        case ScriptAction::Checkpoint:
            a.checkpoint=true;
            break;
        case ScriptAction::SetWaterHeight:
            if (r.water!=action.x) {
                a.waterTarget=action.x;
                a.waterSpeed=1.2f;
            }
            break;
        case ScriptAction::MoveNutToEnd:
        case ScriptAction::MoveNutToHeight:
            for (unsigned i=0;i<r.bodyCount;++i) {
                const auto& b=r.bodies[i];
                if (b.actor!=Bolt || b.id!=action.target) continue;
                auto& m=a.poses[i];
                if (action.op==ScriptAction::MoveNutToEnd) {
                    m.quarter=int(roundf(b.params[2]));
                    m.shift({0,b.params[2],0});
                    break;
                }
                if (m.stage==3 || a.handle>=0 || (player.grounded && standingOn()==int(i))) break;
                // The script names the integer trile below the centre.
                float offset=action.x+.5f-b.pivot.y;
                float delta=offset-m.displacement.y;
                if (fabsf(delta)<1) break;
                m.stage=3;
                m.amount=offset;
                m.time=0;
                break;
            }
            break;
    }
}

void Game::dispatch(unsigned trigger,unsigned source) {
    const auto& r=room();
    for (unsigned i=0;i<r.actionCount;++i) {
        const auto& a=r.actions[i];
        if (a.trigger==trigger && a.source==source) {
            // In ARCH the camera turn and the trip to the wall block
            // StartPath and Shake. Release them when Dot arrives.
            if (location==Arch && (pending&(1u<<ArchHelp)) && (a.op==1 || a.op==8)) continue;
            if (a.delay==0) execute(a);
            else machines.timers[i]=a.delay;
        }
    }
}

// The return door in each shaft starts the lift at the upper stop.
// A journal opened away from that door should keep the saved platform.
void Game::entryActions() {
    const auto& r=room();
    if (entry>=r.info.portals || !r.actionCount) return;
    const auto& d=r.doors[entry];
    float u=r.across(player.pos),y=player.pos.y+Player::Height*.5f;
    if (r.side!=d.side || u<d.left || u>d.right || y<d.bottom || y>d.top) return;
    dispatch(ScriptAction::StartInside,d.id);
    syncBodies();
}

void Game::scriptRegions() {
    auto& a=machines;
    auto& r=room();
    unsigned active=0;
    for (unsigned i=0;i<r.regionCount();++i) {
        const auto& v=r.regions[i];
        if (!projectedVolume(v.low,v.high,v.sides)) continue;
        active|=1u<<i;
        if (!(a.regions&(1u<<i))) dispatch(ScriptAction::EnterRegion,v.source);
    }
    a.regions=active;
    // The checkpoint waits for a safe landing, independently of the
    // two-second delay before the second RaiseWater command.
    if (a.checkpoint && player.grounded && !player.motion && standingOn()<0 &&
        !player.sinking && !player.swimming() && !player.freeFall) {
        if (location==AreaLava && r.water<50) r.water=132;
        markGround();
        rememberCheckpoint();
        a.checkpoint=false;
        change();
    }
}

void Game::moveNut(unsigned i,float dt) {
    auto& m=machines.poses[i];
    float delta=m.amount-m.quarter;
    m.time+=dt;
    float t=bounded(m.time*2/fabsf(delta));
    float s=sineEase(t);
    m.shift({0,m.quarter+delta*s,0});
    m.angle.y=QuarterTurn*nearbyintf(delta*.5f)*s;
    if (t==1) {
        m.quarter=int(roundf(m.amount));
        m.time=m.amount=0;
        m.stage=0;
    }
}

void Game::spinBody(unsigned i,float dt,int support) {
    auto& r=room();
    const auto& b=r.bodies[i];
    auto& a=machines;
    auto& m=a.poses[i];
    bool block=b.actor==SpinBlock;
    if ((block && (b.flags&256)) || (!block && !m.spin && (b.flags&2))) return;
    unsigned axis=block ? b.flags&7 : 5;
    m.time+=dt;
    if (!m.spin) {
        float period=b.params[0]-(block ? .6f : 0);
        if (m.time<period) return;
        m.time-=period;
        if (block) {
            unsigned shapes=0;
            for (unsigned j=0;j<r.shapeCount;++j) shapes+=r.shapes[j].body==i;
            playAt(axis>=5 ? Fx::RotatoSpinBlock : shapes>4 ? Fx::LargeSpinBlock : Fx::SmallSpinBlock,b.pos);
        }
        m.spin=block ? 1 : (b.flags&1 ? 1 : -1)*(b.flags&4 ? 2 : 1);
    }
    if (block && m.time<.1f) {
        float back=-.1f*sinf(m.time*float(2.5*M_PI));
        m.angle=spinAngle(axis,QuarterTurn*(m.quarter+back));
        return;
    }
    float duration=block ? .5f : .75f*abs(m.spin);
    float t=bounded((m.time-(block ? .1f : 0))/duration);
    float eased=turnCurve(t/.75f);
    if (axis<5) {
        float x=t<.75f ? t/.75f : 1+.015f*sinf((t-.75f)*float(8*M_PI));
        eased=x*x*x*x*x;
        if (support==int(i)) {
            auto right=Room::unproject(axis-1,1,0,0);
            player.speed+=r.across(right)*eased*.1f/Tick;
            if (eased>.25f) {
                player.pos.y-=.01f;
                player.grounded=false;
                player.hanging=-1;
                if (player.pulling()) player.pose(Idle);
            }
        }
        m.enable(eased<=.25f || t==1);
    }
    float rotation=m.spin*(block ? eased*1.1f-.1f : eased);
    m.angle=spinAngle(axis,(m.quarter+rotation)*QuarterTurn);
    bool held=player.hanging>=0 || player.climbing>=0 || player.pulling();
    if (axis>=5 && support==int(i) && a.rider<0 && a.handle<0 && !turning() &&
        eased>0 && eased<.5f && (block || held ||
        fabsf(player.pos.y-b.extra/16.f)<.01f)) {
        if (!block && (b.flags&8) && held) {
            player.hanging=player.climbing=-1;
            player.grounded=false;
            player.regrab=.28f;
            player.pose(Idle);
        } else {
            a.rider=int(i);
            a.riderStart=player.pos;
            a.cameraStart=camera;
            queuedTurn=0;
        }
    }
    if (a.rider==int(i)) {
        a.turn=axis==6 ? -rotation : rotation;
        player.pos=aroundY(a.riderStart,b.pivot,QuarterTurn*a.turn);
        camera={a.cameraStart.x+player.pos.x-a.riderStart.x,a.cameraStart.y,
                a.cameraStart.z+player.pos.z-a.riderStart.z};
    }
    if (t==1) {
        if (a.rider==int(i)) {
            int steps=axis==6 ? -m.spin : m.spin;
            r.side=(r.side+unsigned(steps))&3;
            if (held) {
                player.gripSide=(player.gripSide+unsigned(steps))&3;
                if (player.hanging>=0 || player.pulling()) {
                    player.hoistFrom=aroundY(player.hoistFrom,b.pivot,steps*QuarterTurn);
                    player.hoistTo=aroundY(player.hoistTo,b.pivot,steps*QuarterTurn);
                }
            }
            a.rider=-1;
            a.turn=0;
            ++turns;
        } else if (axis>=5 && support==int(i) && held) {
            // A late grab after the halfway point does not make Gomez
            // a rider. The strip changes face now. Keeping its old axis
            // would interpret the new depth as the old world coordinate.
            player.detach({},false);
        }
        m.quarter=(m.quarter+m.spin+4)&3;
        m.angle=spinAngle(axis,QuarterTurn*m.quarter);
        m.dirty=true;
        m.time-=block ? .6f : duration;
        m.spin=0;
    }
}

#include "rails.inc"

bool Game::mechanismStep(Input input,float dt) {
    auto& r=room();
    auto& a=machines;
    a.watchLift=0;
    if (a.shake>0) a.shake=fmaxf(0,a.shake-dt);
    for (unsigned i=0;i<r.actionCount;++i)
        if (a.timers[i]>=0 && (a.timers[i]-=dt)<=0) {
            a.timers[i]=-1;
            execute(r.actions[i]);
        }
    if (r.regionCount() && !turning() && !a.injury && !player.sinking) scriptRegions();
    if (a.waterSpeed>0) {
        float delta=a.waterTarget-r.water;
        float step=fminf(fabsf(delta),a.waterSpeed*dt);
        r.water+=copysignf(step,delta);
        if (step>=fabsf(delta)) {
            a.waterSpeed=0;
            r.water=a.waterTarget;
            // Save only a settled height. The upper byte of sewer flags
            // keeps partial triles, including the 24.5 start water line.
            if (r.info.liquid==Water) history.waterOffset(r.water-r.info.water);
            else {
                auto& flags=history.flags[location];
                unsigned units=unsigned(fmaxf(0,r.water)*256+.5f);
                flags=(flags&~511u) | (((units>>8)+1)&511);
                if (r.info.liquid==Sewer) flags=(flags&0xffffffu) | (units<<24);
            }
            change();
        }
    }
    if (!r.bodyCount && location!=AreaLava && !a.injury) return false;
    bool free=page<0 && !busy() && !turning() && !cinematic() && !puzzle.bellTime;
    bool locked=a.locked();
    int support=standingOn();
    if (free && hazardStep(dt,support)) { syncBodies(); return true; }
    int handle=-1;
    float closestDepth=-1e6f;
    for (unsigned i=0;i<r.bodyCount;++i) {
        const auto& b=r.bodies[i];
        auto& m=a.poses[i];
        switch (b.actor) {
            case Rail:
                if (!turning()) railStep(i,support==int(i),dt);
                break;
            case RotatingArt:
            case Monolith:
                m.hidden=false;
                if (b.actor==Monolith) {
                    m.hidden=!(progress.solved[location]&(1u<<16));
                    for (unsigned j=0;j<r.info.items;++j) if (r.items[j].source()==FromRitual) {
                        auto& show=puzzle.exhibits[j];
                        m.glitch=show.active() ? show.age : -1;
                        if ((progress.solved[location]&(1u<<j)) && !show.active()) m.hidden=true;
                    }
                    if (m.hidden) break;
                }
                m.rotateArt(b,dt);
                m.displacement.y=r.offsets[b.link];
                break;
            case ClockHand: {
                unsigned k=b.flags;
                // The hand vanishes as the camera presents the anti-cube,
                // even while the player and the nearby watchers are frozen.
                if (m.glitch>=0) {
                    m.glitch+=dt;
                    if (m.glitch>=2.5f) { m.hidden=true; m.glitch=-1; }
                    break;
                }
                if (!m.hidden) poseClock(m,k,puzzle.age,puzzle.red);
                break;
            }
            case Bell:
            case Fork:
            case Qr: {
                if (b.actor==Bell) {
                    // The hanger is 3.5 triles above the art-object origin.
                    m.angle=puzzle.angle;
                    m.angle.y=.0125f*bounded(1-puzzle.sinceHit/3)*sinf(puzzle.sinceHit*781.123f);
                }
                syncReplacement(*this,i,false);
                break;
            }
            case SpinBlock:
            case RotatingGroup:
                if (free || a.rider==int(i)) spinBody(i,dt,support);
                break;
            case Geyser: {
                if (!free || (m.time+=dt)<0) break;
                float pause=b.params[1],lift=b.params[2],apex=b.params[3];
                if (pause+lift<=0 || apex<=0) break;
                float t=fmodf(m.time,pause+lift);
                float rise=sqrtf(apex)/1.5f;
                float u=bounded(t/rise);
                float h=apex*(u<.5f ? 2*u*u : .5f+.5f*sinf((u-.5f)*float(M_PI)));
                if (t>=rise) h+=.09375f*sinf((t-rise)*4);
                if (t>=lift) h=fmaxf(0,apex-.5f*27.79f*(t-lift)*(t-lift));
                float dy=h-m.displacement.y;
                m.shift({0,h,0});
                if (support==int(i)) {
                    player.pos.y+=dy;
                    player.hoistFrom.y+=dy;
                    player.hoistTo.y+=dy;
                }
                break;
            }
            case OwlHead: {
                float target=angle()*QuarterTurn;
                float delta=remainderf(target-m.angle.y,float(2*M_PI));
                float amount=fabsf(delta)<.00025f ? delta : delta*.075f;
                m.angle.y+=amount;
                m.time+=dt;
                float strength=1-bounded(fabsf(amount)*10);
                rumble=fmaxf(rumble,fminf(.5f,1-strength*strength)*bounded(m.time));
                break;
            }
            case GiantSkull: {
                float target=stonesAligned() ? 0 : angle()*QuarterTurn;
                float delta=remainderf(target-m.angle.y,float(2*M_PI));
                float amount=fabsf(delta)<.0001f ? delta : delta*.05f;
                m.angle.y+=amount;
                if (int(i)==support) {
                    Vec3 before=player.pos;
                    player.pos=aroundY(player.pos,b.pivot,amount);
                    camera.x+=player.pos.x-before.x;
                    camera.z+=player.pos.z-before.z;
                }
                m.amount=fabsf(amount)*5;
                rumble=fmaxf(rumble,bounded(m.amount*25));
                int nearest=int(lroundf(m.angle.y/QuarterTurn));
                if (m.quarter!=nearest && fabsf(delta)<.005f) {
                    m.quarter=nearest;
                    m.dirty=true;
                }
                break;
            }
            case Timeswitch:
                if (m.amount>0 && a.handle!=int(i) && free) {
                    m.wait+=dt;
                    float speed=b.params[0]>.25f ? b.params[0] : 4;
                    m.amount=fmaxf(0,m.amount-bounded(m.wait*2)*2*dt/(speed-.25f));
                    windPost(i,m.amount);
                    if (m.amount==0) { playAt(Fx::TimeSwitchEndWindBack,b.pos); dispatch(5,b.id); }
                }
                [[fallthrough]];
            case Tombstone:
            case Bolt:
                if (b.actor==Bolt && m.stage==3) { moveNut(i,dt); break; }
                [[fallthrough]];
            case Valve: {
                if (!free || locked || !input.interact || !player.grounded || (b.flags&256)) break;
                float x=fabsf(r.across(player.pos)-r.across(b.pivot));
                float y=player.pos.y+Player::Height*.5f-(b.pivot.y+m.displacement.y-1);
                bool near=b.actor==Tombstone ? x<.9f && ((b.flags+m.quarter-r.side)&1)==0 :
                          !r.rotatable() ? x<1.5f : b.actor==Valve ? x<1 : x>.75f && x<1.75f;
                if (near && fabsf(y)<1 && r.depth(b.pivot)>closestDepth) {
                    handle=int(i);
                    closestDepth=r.depth(b.pivot);
                }
                break;
            }
            case Bookcase:
            case Pivot: {
                if (!free || locked || !input.interact || !player.grounded || (b.flags&256)) break;
                float x=r.across(player.pos)-r.across(b.pos);
                float z=player.pos.z-b.pos.z;
                float y=player.pos.y+Player::Height*.5f-b.pos.y;
                bool near=b.actor==Bookcase ?
                    !m.quarter && z<2.75f && z>-.25f && y< -3 && y> -4 && r.side==3 :
                    fabsf(x)>.75f && fabsf(x)<1.75f && fabsf(y+1.5f)<1;
                if (near && r.depth(b.pos)>closestDepth) {
                    handle=int(i);
                    closestDepth=r.depth(b.pos);
                }
                break;
            }
        }
    }
    if (handle>=0 && !a.locked()) {
        a.handle=handle;
        const auto& b=r.bodies[handle];
        auto& m=a.poses[handle];
        m.time=0;
        m.stage=0;
        player.speed=player.vertical=0;
        if (b.actor==Pivot || b.actor==Bookcase) {
            m.spin=b.actor==Bookcase || r.across(player.pos)>r.across(b.pos) ? 1 : -1;
            playAt(m.spin>0 ? Fx::PivotRight : Fx::PivotLeft,b.pos);
            player.pose(PushSpinFall);
        } else {
            if (b.actor!=Tombstone) playAt(Fx::GrabLever,b.pos);
            if (b.actor!=Tombstone)
                player.pos=r.point(r.across(player.pos),player.pos.y,r.depth(b.pivot)+1.5f);
            player.pose(GrabTomb);
        }
        queuedTurn=0;
    }
    if (a.handle>=0 && r.bodies[a.handle].actor!=Pivot && r.bodies[a.handle].actor!=Bookcase) {
        operateHandle(unsigned(a.handle),input,dt);
    } else if (a.handle>=0) {
        unsigned i=unsigned(a.handle);
        auto& m=a.poses[i];
        m.time+=dt;
        float t=bounded((m.time-.5f)/1.5f);
        float s=t<.8f ? t/.8f : 1+sinf((t-.8f)*float(20*M_PI))*.05f*(1-t);
        float before=m.angle.y;
        m.angle.y=QuarterTurn*(m.quarter+m.spin*s*s*s*s);
        // Keep supported crates attached throughout the swing and recoil.
        for (unsigned j=0;j<r.bodyCount;++j) {
            const auto& body=r.bodies[j];
            auto& cargo=a.poses[j];
            if (body.actor!=Raft || !cargo.grounded || cargo.floor!=int(i)) continue;
            float arc=m.angle.y-before;
            Vec3 pos=aroundY(cargo.center(body),r.bodies[i].pivot,arc);
            cargo.angle.y+=arc;
            if (t>=1) {
                cargo.quarter=(cargo.quarter+m.spin+4)&3;
                cargo.angle.y=QuarterTurn*cargo.quarter;
                pos.x=roundf(pos.x*16)/16;
                pos.z=roundf(pos.z*16)/16;
            }
            cargo.place(body,pos);
        }
        player.timer=fminf(r.length(PushSpinFall)-.001f,m.time);
        player.frameIndex=r.atTime(PushSpinFall,player.timer);
        if (t>=1) {
            m.quarter=(m.quarter+m.spin+4)&3;
            m.angle.y=QuarterTurn*m.quarter;
            m.dirty=true;
            m.spin=0;
            storeTurn(i);
            // Resolve contacts against the new orientation on this tick.
            syncBodies();
            a.handle=-1;
            player.pose(Idle);
        }
    }
    bool handling=false;
    if (free && a.handle<0 && a.rider<0) handling=blockStep(input,dt,support);
    else if (a.handle>=0 && r.bodies[a.handle].actor==Valve) {
        // A held valve owns the player's input, but buoyancy continues.
        for (unsigned j=0;j<r.bodyCount;++j)
            if (r.bodies[j].actor==Raft) moveBlock(j,dt,-1);
    }
    syncBodies();
    if (locked && !a.locked()) player.determineBackground(r);
    return handling || locked || a.locked();
}

bool Game::stonesAligned() const {
    int face=-1;
    unsigned aligned=0;
    for (unsigned j=0;j<room().bodyCount;++j) {
        const auto& b=room().bodies[j];
        if (b.actor!=Tombstone) continue;
        int orientation=(b.flags+machines.poses[j].quarter)&3;
        if (face<0) face=orientation;
        if (face==orientation) ++aligned;
    }
    return aligned==4;
}

void Game::windPost(unsigned i,float height) {
    const auto& r=room();
    const auto& p=r.bodies[i].pos;
    for (unsigned j=0;j<r.bodyCount;++j) {
        const auto& post=r.bodies[j];
        if (post.actor!=WindingPost || fabsf(post.pos.x-p.x)>.05f || fabsf(post.pos.z-p.z)>.05f) continue;
        auto& m=machines.poses[j];
        m.angle.y=4*QuarterTurn*height;
        m.displacement.y=height;
        break;
    }
}

void Game::operateHandle(unsigned i,Input in,float dt) {
    auto& r=room();
    auto& a=machines;
    const auto& b=r.bodies[i];
    auto& m=a.poses[i];
    bool bolt=b.actor==Bolt,timed=b.actor==Timeswitch,stone=b.actor==Tombstone;
    m.time+=dt;
    auto animate=[&](Clip clip,float t) {
        player.pose(clip);
        player.timer=fminf(r.length(clip)-.001f,t);
        player.frameIndex=r.atTime(clip,player.timer);
    };
    if (m.stage==0) {
        if (stone && m.time>=.4f && m.time-dt<.4f && m.wait==0 && in.interactHeld) {
            playAt(Fx::GrabLever,b.pos);
            m.wait=1;
        }
        animate(GrabTomb,m.time);
        if (m.time<fmaxf(.4f,r.length(GrabTomb))) return;
        if (!in.interactHeld || in.back || in.jump) {
            m.time=0;
            m.stage=2;
        } else if (in.turn && !(timed && in.turn<0)) {
            int dir=in.turn<0 ? -1 : 1;
            if (bolt && (m.quarter+dir<b.params[0] || m.quarter+dir>b.params[1])) return;
            m.time=0;
            m.stage=1;
            m.spin=dir;
            if (bolt) m.wait=m.angle.y;
            playAt(stone ? (dir>0 ? Fx::TombRotateRight : Fx::TombRotateLeft) :
                   bolt ? (dir>0 ? Fx::BoltScrew : Fx::BoltUnscrew) :
                   timed ? Fx::TimeSwitchWindUp : dir>0 ? Fx::ValveScrew : Fx::ValveUnscrew,b.pos);
            a.riderStart=r.point(r.across(player.pos),player.pos.y,r.depth(b.pivot)+(stone ? 1 : 2));
            if (timed) {
                if (m.amount==0) dispatch(4,b.id);
            } else if (b.actor==Valve) dispatch(dir>0 ? 2 : 3,b.id);
        }
    }
    if (m.stage==1) {
        float t=bounded(m.time/.75f);
        float s=!stone ? t : t<.95f ? t/.95f : 1+sinf((t-.95f)*float(80*M_PI))*.2f*(1-t);
        float step=m.spin*s;
        a.turn=step;
        m.angle.y=(bolt ? m.wait : QuarterTurn*m.quarter)+QuarterTurn*step;
        player.pos=aroundY(a.riderStart,b.pivot,QuarterTurn*step);
        if (bolt) {
            player.pos.y+=step;
            m.shift({0,m.quarter+step,0});
        }
        if (timed) windPost(i,fminf(2,m.amount+.5f*step));
        animate(TurnTomb,m.time);
        if (t==1) {
            r.side=(r.side+unsigned(m.spin))&3;
            ++turns;
            m.quarter+=m.spin;
            if (!bolt) m.quarter=(m.quarter+4)&3;
            if (!timed) storeTurn(i);
            else m.amount=fminf(2,m.amount+.5f*m.spin);
            m.spin=0;
            a.turn=0;
            m.stage=0;
            m.time=r.length(GrabTomb);
            animate(GrabTomb,m.time);
            if (stone && stonesAligned()) {
                constexpr uint32_t solved=1u<<30;
                if (!(progress.solved[location]&solved)) {
                    progress.solved[location]|=solved;
                    feedback(Reward::Secret,r.info.focus);
                }
                change();
            }
        }
    } else if (m.stage==2) {
        animate(LetGoTomb,m.time);
        if (m.time>=r.length(LetGoTomb)) {
            a.handle=-1;
            m.stage=0;
            m.wait=m.time=0;
            player.pose(Idle);
        }
    }
}
