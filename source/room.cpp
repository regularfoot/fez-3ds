#include "room.hpp"
#include <string.h>

namespace fez {

// FEZ velocities are per physics step. The port stores triles per second.
// Convert once, keeping the 17 ms fixed-step values for both rooms and sky.
constexpr float JumpImpulse=.15f*1.025f/Tick;
constexpr float Gravity=3.15f*.15f/Tick;
constexpr float JumpThrust=.6f*1.025f*.5f/Tick;
constexpr float Terminal=.4f/Tick;

GomezLibrary gomez;
bool GomezLibrary::load(const char* root) {
    char path[512];
    int n=snprintf(path,sizeof(path),"%s/gomez.bin",root);
    if (n<0 || unsigned(n)>=sizeof(path)) return false;
    FILE* f=fopen(path,"rb");
    if (!f) return false;
    struct Header { char magic[4]; uint32_t count,cells,bytes,colors; } h{};
    bool good=fread(&h,sizeof(h),1,f)==1 && !memcmp(h.magic,"FGM1",4) &&
        h.count==ClipCount && h.colors && h.colors<=256 && h.cells && h.bytes &&
        fread(palette,4,h.colors,f)==h.colors && fread(ranges,sizeof(ranges),1,f)==1 &&
        cels.read(f,h.cells) && pixels.read(f,h.bytes) && fgetc(f)==EOF;
    fclose(f);
    if (!good) return false;
    for (unsigned i=0;i<h.bytes;++i) if (pixels[i]>=h.colors) return false;
    for (unsigned i=0;i<h.cells;++i) {
        const auto& c=cels[i];
        const auto& a=c.frame;
        if (c.offset>=h.bytes || a.x || a.y || !a.w || !a.h || a.w>64 || a.h>64 ||
            a.w*a.h>int(h.bytes-c.offset) || !(a.seconds>0 && a.seconds<16)) return false;
    }
    for (unsigned b=0;b<2;++b) {
        for (unsigned k=0;k<ClipCount;++k) {
            auto r=ranges[b][k];
            if (r.begin>=h.cells || r.count>h.cells-r.begin || !r.count) return false;
            float seconds=0;
            for (unsigned j=0;j<r.count;++j) seconds+=cels[r.begin+j].frame.seconds;
            duration[b][k]=seconds;
        }
        if (ranges[b][Jump].count<8 || ranges[b][IdleSleep].count!=60) return false;
    }
    return true;
}

unsigned Room::atTime(Clip clip,float seconds) const {
    float t=fmodf(seconds,length(clip));
    auto n=count(clip);
    unsigned i=0;
    while (i+1<n && t>=frame(clip,i).seconds) {
        t-=frame(clip,i).seconds;
        ++i;
    }
    return i;
}

bool Room::read(FILE* f) {
    if (!f || fread(&info,sizeof(info),1,f)!=1 || memcmp(info.magic,"F3DA",4)
        || info.location>=LocationCount || info.target>=LocationCount || info.front>3 || !zoom() || zoom()>8
        || info.liquid>6 || !isfinite(info.water) || !(info.width>0 && info.depth>0)
        || !(info.panX>=0 && info.panX<=1 && info.panY>=0 && info.panY<=1)
        || (info.atlas!=512 && info.atlas!=1024) || !info.vertices || info.vertices>PageCount*PageSize
        || !info.indices || info.indices>1200000 || info.indices%3 || !info.platforms
        || !info.clips || ((info.location==Village || info.location==Elders) && info.clips<=Boot)
        || !info.batches || !(info.height>0)
        || (info.location==Elders ? info.portals!=0 : !info.portals ||
            !(info.doorLeft<info.doorRight) || !(info.doorBottom<info.doorTop))) return false;
    if (fread(views,sizeof(Projection),4,f)!=4 || !walls.read(f,info.walls)
        || !platforms.read(f,info.platforms) || !clips.read(f,info.clips)
        || !frames.read(f,info.frames) || !batches.read(f,info.batches)
        || !climbs.read(f,info.climbs) || !sprites.read(f,info.sprites)
        || !doors.read(f,info.portals) || !items.read(f,info.items)
        || !motions.read(f,info.motions) || !secrets.read(f,info.secrets)
        || !tunnels.read(f,info.tunnels)) return false;
    for (unsigned i=0;i<info.tunnels;++i) {
        const auto& t=tunnels[i];
        if (!t.mask || t.mask>15 || !(t.low.x<t.high.x && t.low.y<t.high.y && t.low.z<t.high.z))
            return false;
    }
    if (hasFlyover() && (fread(&flyover,sizeof(flyover),1,f)!=1 ||
                        !(flyover.y>0) || !isfinite(flyover.x+flyover.y+flyover.z))) return false;
    if (hasGate() && (fread(&gateOrigin,sizeof(gateOrigin),1,f)!=1 ||
                      fread(&warpTarget,sizeof(warpTarget),1,f)!=1 || warpTarget>=LocationCount ||
                      !isfinite(gateOrigin.x+gateOrigin.y+gateOrigin.z))) return false;
    sky={};
    if (hasLayers() && (fread(&sky,sizeof(sky),1,f)!=1 || sky.flags>3 || !sky.count || sky.count>4 ||
        !isfinite(sky.baseX+sky.wind+sky.baseHeight+sky.stepY+sky.stepX+
                  sky.scrollX+sky.scrollY+sky.spacing+sky.windParallax+sky.windDistance))) return false;
    meshOffset=ftell(f);
    if (meshOffset<0) return false;

    side=front();
    unsigned supportsRead=0, climbsRead=0;
    for (unsigned i=0; i<4; ++i) {
        const auto& v=views[i];
        if (v.first!=supportsRead || v.count>info.platforms-supportsRead ||
            v.climb!=climbsRead || v.climbs>info.climbs-climbsRead ||
            (bool(v.count)!=(rotatable() || i==side))) return false;
        supportsRead+=v.count;
        climbsRead+=v.climbs;
    }
    if (supportsRead!=info.platforms || climbsRead!=info.climbs) return false;
    for (unsigned i=0; i<info.frames; ++i) {
        const auto& a = frames[i];
        if (!a.w || !a.h || a.x+a.w>info.atlas || a.y+a.h>info.atlas ||
            !(a.seconds>0 && a.seconds<=10)) return false;
    }
    for (unsigned i=0; i<info.clips; ++i) {
        const auto& s = clips[i];
        if (!s.count || s.begin>=info.frames || s.count>info.frames-s.begin) return false;
        duration[i]=0;
        for (unsigned j=0; j<s.count; ++j) duration[i]+=frame(i, j).seconds;
    }
    unsigned first = 0;
    for (unsigned i=0; i<info.batches; ++i) {
        const auto& b = batches[i];
        if (b.start!=first || !b.count || b.count%3 || b.count>info.indices-first
            || b.page>=PageCount || b.page*PageSize>=info.vertices
            || (b.object>=Recess && b.object-Recess>=info.portals)
            || (b.object>=Lid && b.object<Recess &&
                (b.object-Lid>=info.items || items[b.object-Lid].kind!=Chest))
            || (b.object>0 && b.object<=16 && b.object>info.portals)
            || (b.object==LesserGate && !lesserGate())
            || (b.object>=Moving && b.object<GoldMesh && b.object-Moving>=info.motions)
            || (!b.mask && b.object!=Hexahedron && b.object<GoldMesh)
            || !(b.low.x<=b.high.x && b.low.y<=b.high.y && b.low.z<=b.high.z)) return false;
        first+=b.count;
    }
    if (first!=info.indices) return false;
    for (unsigned i=0;i<info.portals;++i) {
        const auto& d=doors[i];
        if (d.side>=4 || !views[d.side].count || d.target>=LocationCount ||
            !(d.left<d.right && d.bottom<d.top) || entrance(d.id)!=int(i)) return false;
    }
    for (unsigned i=0;i<info.items;++i)
        if (items[i].motion>info.motions ||
            (items[i].looseGold() ? items[i].side>15 || !items[i].side : items[i].side>3)) return false;
    for (unsigned i=0;i<info.motions;++i)
        if (!(motions[i].seconds>0)) return false;
    for (unsigned i=0;i<info.secrets;++i)
        if (secrets[i].item>=info.items || !secrets[i].length || secrets[i].length>16) return false;
    unsigned layers=0,gateSprites=0;
    for (unsigned i=0; i<info.sprites; ++i) {
        const auto& s = sprites[i];
        if (s.type>EffectSprite || s.idle>=info.clips || s.walk>=info.clips || s.talk>=info.clips) return false;
        if (s.type==Decoration && (s.id>>16)>info.motions) return false;
        if (s.type==EffectSprite && s.id>=12 && s.id<=14) gateSprites|=1u<<(s.id-12);
        if (s.type==SkyLayer && (s.id!=layers++ || !(s.pos.x>=1 && s.pos.x<=64 &&
            s.pos.y>=1 && s.pos.y<=64 && s.dx>=0 && s.dx<=1 && s.dz>=0 && s.dz<=1))) return false;
    }
    if (layers!=sky.count || (lesserGate() && gateSprites!=7)) return false;
    unsigned effects=info.location==Elders ? 12 : info.location==Village ? 2 : 0;
    if (info.sprites<effects) return false;
    for (unsigned i=0;i<effects;++i)
        if (sprites[i].type!=EffectSprite || sprites[i].id!=i) return false;
    minimumY=info.height;
    maxWidth=0;
    for (unsigned i=0; i<info.platforms; ++i) {
        const auto& p = platforms[i];
        if (!(p.lo<p.hi && isfinite(p.y+p.depth+p.lo+p.hi)) || !p.height || !p.thickness ||
            p.flags>7 || (p.maskOnly() && p.kind!=2) ||
            p.motion>info.motions || (p.kind>2 && p.kind!=4)) return false;
        if (p.solid()) minimumY=fminf(minimumY,p.y);
        maxWidth=fmaxf(maxWidth,p.hi-p.lo);
    }
    for (const auto& view:views)
        for (unsigned i=view.first+1;i<view.first+view.count;++i)
            if (platforms[i-1].lo>platforms[i].lo) return false;
    for (unsigned i=0; i<info.climbs; ++i) {
        const auto& c=climbs[i];
        if (!(c.lo<c.hi && c.bottom<c.top) || (c.actor!=1 && !c.vine())) return false;
    }
    return true;
}

const Frame& Room::frame(unsigned clip, unsigned number) const {
    return frames[clips[clip].begin + number % clips[clip].count];
}

unsigned Room::atTime(unsigned clip, float seconds) const {
    float t=fmodf(seconds, duration[clip]);
    unsigned i=0;
    while (i+1<clips[clip].count && t>=frame(clip,i).seconds) {
        t-=frame(clip,i).seconds;
        ++i;
    }
    return i;
}

int Room::entrance(unsigned volume) const {
    for (unsigned i=0;i<info.portals;++i)
        if (doors[i].id==volume) return int(i);
    return -1;
}

// The export sorts each camera projection by left edge. Keep movement
// queries proportional to the few columns swept by the feet, including
// the moving triles, instead of testing every tile in the level.
Supports Supports::contacts(float lo,float hi) const {
    auto range=*this;
    unsigned begin=0,end=range.size;
    float first=lo-maxWidth;
    while (begin<end) {
        unsigned i=(begin+end)/2;
        if (range.data[i].lo<first) begin=i+1;
        else end=i;
    }
    while (end<range.size && range.data[end].lo<=hi) ++end;
    return {range.data+begin,end-begin,maxWidth,rear};
}

const Platform* Supports::nearest(float x,float y) const {
    const Platform *deep=nullptr,*surface=nullptr;
    for (const auto& p:contacts(x,x)) {
        if (x>=p.hi || y>=p.y || y<p.bottom()) continue;
        auto& best=p.thin() ? surface : deep;
        if (!best || p.front()>best->front()) best=&p;
    }
    return deep ? deep : surface;
}

const Platform* Supports::floorAt(float x,float y,float depth,float previousY) const {
    // CollisionManager.CollidePoint tests ActualInstanceAt first for a
    // background entity. Only a missed landing uses the opposite ray.
    // In particular a non-solid face behind a roof cannot hide that roof
    // from a player whose feet are physically on it.
    if (rear) {
        for (const auto& p:contacts(x,x)) {
            if (x>=p.hi || !p.solid() || fabsf(p.depth-depth)>p.halfDepth() ||
                y<p.bottom() || y>=p.y || p.y>previousY+(p.motion ? .035f : .00001f)) continue;
            return &p;
        }
    }
    const auto* face=nearest(x,y);
    if (!face || !face->solid()) return nullptr;
    // Keep an actual floor under the same foot if the visible top
    // continues. If that layer ends, clamp to the nearest visible block.
    // Never choose a different, hidden shelf just because its Z is close.
    if (fabsf(face->depth-depth)<=face->halfDepth()) return face;
    for (const auto& p:contacts(x,x)) {
        if (x>=p.hi || !p.solid() || fabsf(p.depth-depth)>p.halfDepth() ||
            fabsf(p.y-face->y)>.0001f || p.motion!=face->motion) continue;
        return &p;
    }
    return face;
}

bool Supports::exposed(const Platform& tile,float x) const {
    x=fminf(tile.hi-.001f,fmaxf(tile.lo+.001f,x));
    auto* p=nearest(x,tile.y-.001f);
    return p && p->solid() && fabsf(p->y-tile.y)<.0001f && p->motion==tile.motion;
}

bool Supports::supportsFeet(const Platform& tile,float x,float depth) const {
    return (rear && fabsf(tile.depth-depth)<=tile.halfDepth()) || exposed(tile,x);
}

float Room::frontAt(float x,float y) const {
    float depth=-1000;
    for (const auto& p:supports().contacts(x,x)) {
        if (p.maskOnly() || (p.thin() && !(p.flags&2)) || x>=p.hi || y>=p.y || y<p.bottom()) continue;
        depth=fmaxf(depth,p.front());
    }
    return depth;
}

// PhysicsManager.HugWalls probes the four corners, ignoring immaterial
// objects, ordinary thin decorations and the fully solid side blockers.
// In a cardinal view the player's size along the depth axis is one trile.
Supports::WallHit Supports::walls(float x,float feet,float depth) const {
    WallHit result{depth,false,false};
    constexpr float half=Player::Radius-.001f;
    float samples[]={x-half,x+half};
    for (float u:samples) {
        const Platform* low=nullptr;
        const Platform* high=nullptr;
        for (const auto& p:contacts(u,u)) {
            if (u>=p.hi || (p.thin() && !(p.flags&2))) continue;
            auto check=[&](const Platform*& nearest,float y) {
                if (y>=p.bottom() && y<p.y && (!nearest || p.front()>nearest->front())) nearest=&p;
            };
            check(low,feet+.001f);
            check(high,feet+Player::Height-.001f);
        }
        const Platform* hits[]={low,high};
        for (auto hit:hits) {
            // A mask may hide a rear ledge, but it has no front surface
            // to push the player onto (e.g. the PARLOR fireplace).
            if (!hit || hit->maskOnly() || (hit->kind!=1 && hit->kind!=2)) continue;
            result.any=true;
            float contact=hit->front()+.502f;
            // A penetration larger than the combined half sizes is on
            // the other side. The separation margin is two thousandths.
            if (contact-depth>hit->halfDepth()+.5f) result.behind=true;
            result.depth=fmaxf(result.depth,contact);
        }
    }
    return result;
}

void Player::determineBackground(const Room& r) {
    background=r.rotatable() && r.supports().walls(r.across(pos),pos.y,r.depth(pos)).behind;
}

void Player::hugWalls(const Room& r) {
    const float sign=background ? -1.f : 1.f;
    float x=sign*r.across(pos),depth=sign*r.depth(pos);
    auto plane=r.collision(background);
    auto hit=plane.walls(x,pos.y,depth);
    // DetermineInBackground is run in full on a turn. In motion we
    // only leave the back when all four corners have cleared the wall.
    // Grounded rear contacts never push Gomez through his own support.
    if (background) {
        if (!hit.any) {
            // A jump can cross a seam where only the front face blocks
            // the four corners. Re-test from the camera before releasing
            // the rear plane, or the next tick pulls us through the wall.
            determineBackground(r);
            return;
        }
        if (grounded) return;
    }
    float near=hit.depth;
    if (near<=depth) return;
    // At a shared top choose a real supporting tile on this side of the
    // wall. Snapping back to the old support here would undo the push.
    if (grounded) {
        auto support=plane.floorAt(x,pos.y-.001f,near,pos.y);
        if (support && fabsf(support->y-pos.y)<.001f && support->depth>near &&
            support->depth-near>support->halfDepth()) near=support->depth;
    }
    pos=r.point(sign*x,pos.y,sign*near);
}

Vec3 Room::doorway(unsigned index) const {
    const auto& d=doors[index];
    float center=d.center(), depth=d.depth;
    float nearest=1000;
    for (const auto& p:supports(d.side)) {
        if (!p.solid() || center<p.lo || center>=p.hi || p.y!=d.bottom) continue;
        float diff=fabsf(d.depth-p.depth);
        if (diff<nearest) { depth=p.depth; nearest=diff; }
    }
    return unproject(d.side,center,d.bottom,depth);
}

Vec3 Room::itemPos(unsigned i) const {
    auto p=items[i].pos;
    p.y+=offsets[items[i].motion];
    return p;
}

void Room::movePlatforms(float elapsed) {
    if (!info.motions) return;
    for (unsigned i=0;i<info.motions;++i) {
        const auto& m=motions[i];
        // The level's offset delays the first segment. Until then the
        // support, its attached models and any rider stay at their origin.
        float t=fmaxf(0,elapsed-m.offset)/m.seconds;
        offsets[i+1]=m.lift*(.5f-.5f*cosf(t*3.14159265f));
    }
    for (unsigned i=0;i<info.platforms;++i) {
        auto& p=platforms[i];
        if (p.motion) p.y=p.base+offsets[p.motion];
    }
}

void Player::reset(const Room& room) {
    *this = Player{};
    idleRandom^=room.info.location*0x85ebca6bu;
    bool house=room.info.location==House || room.info.location==House3D;
    pos = house || !room.info.portals ? room.info.spawn : room.doorway();
    if (!house) clip=Idle;
}

void Player::pose(Clip next) {
    if (clip==next) return;
    clip=next;
    frameIndex=0;
    timer=0;
    if (clip!=Idle) idleTime=0;
    if (clip!=Jump) descending=landing=false;
}

int Player::door(const Room& room) const {
    if (!grounded || windup) return -1;
    float x=room.across(pos);
    for (unsigned i=0;i<room.info.portals;++i) {
        const auto& d=room.doors[i];
        if (room.side==d.side && x>=d.left && x<d.right && pos.y>=d.bottom && pos.y<d.top &&
            (!background || fabsf(room.depth(pos)-d.depth)<1.f))
            return int(i);
    }
    return -1;
}

bool Player::atDoor(const Room& room) const {
    return door(room)>=0;
}

static float approach(float x, float target, float change) {
    return x < target ? fminf(x+change, target) : fmaxf(x-change, target);
}


int Player::nearbyClimb(const Room& room, float direction) const {
    if (!room.outside()) return -1;
    int index=-1;
    float best=1;
    const auto& view=room.views[room.side];
    for (unsigned i=view.climb; i<view.climb+view.climbs; ++i) {
        const auto& c=room.climbs[i];
        float offset=fabsf((c.lo+c.hi)*.5f-room.across(pos));
        if (offset>.7f || offset>best || pos.y<c.bottom-.35f || pos.y>c.top+.12f) continue;
        float sample=fmaxf(c.bottom+.01f,fminf(c.top-.01f,pos.y+Height*.5f));
        if (background ? fabsf(room.depth(pos)-c.depth)>1.f :
            room.frontAt((c.lo+c.hi)*.5f,sample)>c.depth+.501f) continue;
        if (offset==best && index>=0 && room.climbs[index].depth>c.depth) continue;
        if (direction>0 && pos.y>=c.limit()-.01f) continue;
        if (direction<0 && pos.y<=c.bottom+.01f) continue;
        index=int(i);
        best=offset;
    }
    return index;
}

bool Player::turnAllowed() const {
    // Match the action locks of the camera controller. Grabbing a corner,
    // a ladder or a vine is stable. Moving hand over hand on a ledge is not.
    return !freeFall && !sinking && !windup && !pulling() && clip!=ShimmyBack && clip!=ShimmyFront &&
           clip!=EnterDoor && clip!=ExitDoor && clip!=Wakeup && clip!=UnlockDoor &&
           clip!=OpenChest && clip!=Victory;
}

void Player::rotateGrip(const Room& room) {
    unsigned view=(room.side+4-gripSide)&3;
    if (climbing>=0) {
        if (view&1) left=view==3;
        pose((view&1) ? ClimbSide : view==2 ? ClimbFront : Climb);
    } else if (hanging>=0) {
        if ((view&1) || corner) {
            left=(view&1) ? view==3 : (corner>0)!=(view==2);
            pose(Corner);
        } else pose(view==2 ? HangFront : HangBack);
    }
}

void Player::launch(float factor) {
    descending=landing=false;
    vertical=JumpImpulse*factor;
    grounded=false;
    grace=jumpQueue=windup=sinceJump=0;
    motion=0;
    pose(Jump);
    timer=.06f;
}

void Player::moveHorizontal(float move,float dt) {
    if (grounded) {
        runTime=fabsf(move)>.5f ? runTime+dt : 0;
        float thrust=runTime>.2f ? 5.875f : 4.7f;
        speed=(speed+.15f*thrust*move*dt/Tick)*.85f;
        if (fabsf(speed)<.01f) speed=0;
        airLimit=fminf(5.093625f,fmaxf(5.093625f/1.5f,fabsf(speed)));
    } else {
        speed+=.15f*4.7f*.15f*move*dt/Tick;
        speed=.9975f*fminf(airLimit,fmaxf(-airLimit,speed));
    }
}

void Player::detach(Input input,bool jump) {
    climbing=hanging=-1;
    corner=0;
    regrab=.28f;
    grace=jumpQueue=0;
    departure=pos.y;
    if (jump) launch(.775f);
    else { sinceJump=1; vertical=-.25f; }
    speed=input.move*3.2f;
    motion=0;
    grounded=false;
    pose(Jump);
}

bool Player::climbStep(const Room& room, Input input, float dt) {
    if (climbing<0 && !input.jump && !regrab && fabsf(input.climb)>.45f) {
        climbing=nearbyClimb(room, input.climb);
        if (climbing>=0) {
            grounded=freeFall=false;
            motion=0;
            speed=vertical=idleTime=grace=jumpQueue=0;
            ignoreHeight=-1000;
            gripSide=room.side;
            pose(Climb);
        }
    }
    if (climbing<0) return false;
    const auto& c=room.climbs[climbing];
    if (input.jump || (!c.vine() && fabsf(input.move)>.5f)) {
        detach(input,input.jump && !input.drop);
        return false;
    }
    // Move on the wall's original axes, even when the camera is edge-on.
    unsigned view=(room.side+4-gripSide)&3;
    float x=(gripSide&1) ? -pos.z : pos.x;
    if (gripSide&2) x=-x;
    float dx=0;
    if (c.vine() && !(view&1) && fabsf(input.move)>.25f) {
        float step=input.move*dt*2.85f*(view==2 ? -1.f : 1.f);
        float dest=x+step;
        if (dest<c.lo || dest>c.hi) {
            const auto& side=room.views[gripSide];
            for (unsigned i=side.climb;i<side.climb+side.climbs;++i) {
                const auto& other=room.climbs[i];
                if (other.vine() && fabsf(other.depth-c.depth)<.6f && dest>=other.lo && dest<=other.hi
                    && pos.y>=other.bottom-.12f && pos.y<=other.limit()+.12f) {
                    climbing=int(i);
                    break;
                }
            }
        }
        const auto& to=room.climbs[climbing];
        dest=fminf(to.hi-.01f,fmaxf(to.lo+.01f,dest));
        dx=dest-x;
        x=dest;
        left=input.move<0;
    } else if (room.side==gripSide)
        x=approach(x,(c.lo+c.hi)*.5f,dt*6);
    const auto& wall=room.climbs[climbing];
    pos=Room::unproject(gripSide,x,pos.y,wall.depth);
    float amount=fabsf(input.climb)>.25f ? input.climb : 0;
    if (wall.vine() && amount>0 && pos.y>=wall.limit()) amount=0;
    pos.y+=amount*3.25f*dt;
    if (wall.vine()) pos.y=fminf(pos.y,wall.limit());
    if (fabsf(dx)>.001f) pose(view==2 ? AcrossFront : AcrossBack);
    else rotateGrip(room);
    timer+=(fabsf(amount)*dt+fabsf(dx)*.34f)*1.35f;
    frameIndex=room.atTime(clip,timer);
    if ((!wall.vine() && pos.y>=wall.top && amount>0) || (pos.y<=wall.bottom && amount<0)) {
        pos.y=amount>0 ? wall.top : wall.bottom;
        departure=pos.y;
        climbing=-1;
        regrab=.18f;
        pose(Idle);
        return false;
    }
    return true;
}

void Player::hold(const Room& r,const Platform& tile,float x,int edge) {
    hanging=int(&tile-r.platforms.data);
    gripSide=background ? r.side^2 : r.side;
    corner=edge;
    motion=tile.motion;
    hoistTo=Room::unproject(gripSide,fmaxf(tile.lo+.12f,fminf(tile.hi-.12f,x)),tile.y,tile.depth);
    pos=Room::unproject(gripSide,edge ? (edge<0 ? tile.lo-.2f : tile.hi+.2f) : x,
                        tile.y-.93f,tile.depth);
    freeFall=grounded=false;
    speed=vertical=idleTime=grace=jumpQueue=0;
    rotateGrip(r);
}

bool Player::ledgeStep(const Room& room, Input input, float dt) {
    if (pulling()) {
        timer+=dt;
        float t=timer/room.length(clip);
        if (t>=1) {
            pos=hoistTo;
            grounded=true;
            departure=pos.y;
            pose(Idle);
        } else {
            pos=mix(hoistFrom,hoistTo,smooth(t));
            frameIndex=room.atTime(clip,timer);
        }
        return true;
    }
    if (hanging<0) return false;
    unsigned view=(room.side+4-gripSide)&3;
    if (input.drop || input.climb<-.45f || (input.jump && fabsf(input.move)>.25f)) {
        ignoreHeight=hoistTo.y;
        detach(input,input.jump && !input.drop);
        return false;
    }
    if (input.climb>.45f || input.jump) {
        hoistFrom=pos;
        hanging=-1;
        pose(clip==Corner ? PullCorner : view==2 ? PullFront : Hoist);
        corner=0;
        return true;
    }
    if (!(view&1) && fabsf(input.move)>.25f) {
        float sign=background ? -1.f : 1.f;
        auto plane=room.collision(background);
        float next=sign*(room.across(pos)+input.move*dt*1.95f);
        const Platform* best=nullptr;
        for (const auto& ledge:plane.contacts(next,next)) {
            if (ledge.kind!=1 || fabsf(ledge.y-hoistTo.y)>.04f ||
                next<ledge.lo || next>=ledge.hi || fabsf(ledge.depth-sign*room.depth(hoistTo))>.6f) continue;
            if (!plane.supportsFeet(ledge,next,sign*room.depth(hoistTo))) continue;
            best=&ledge;
            break;
        }
        if (best) {
            hanging=int(best-room.platforms.data);
            pos=room.point(sign*next,best->y-.93f,sign*best->depth);
            hoistTo=room.point(sign*next,best->y,sign*best->depth);
            corner=0;
            left=input.move<0;
            pose(view==2 ? ShimmyFront : ShimmyBack);
            timer+=fabsf(input.move)*dt;
            frameIndex=room.atTime(clip,timer);
            return true;
        }
    }
    rotateGrip(room);
    return true;
}

bool Player::swimStep(const Room& room,Input input,float dt) {
    // Position in Swim.TestConditions is the centre of Gomez, while the
    // 3DS collision code stores his feet. Keep the visual ripples separate.
    const float line=room.waterline()-.46875f;
    if (!swimming() && !sinking) {
        if (pos.y>=line || vertical>0 || hanging>=0 || climbing>=0 || pulling()) return false;
        sinking=room.toxic();
        splashPos=pos;
        splashPos.y=room.waterline();
        splashSpeed=fabsf(vertical);
        splashAge=stroke=immersion=0;
        vertical*=.5f;
        motion=0;
        grounded=freeFall=false;
        jumpQueue=grace=0;
        if (sinking) {
            vertical=-.005f/Tick;
            speed=0;
        }
    }
    immersion+=dt;
    if (sinking) {
        pose(Flail);
        pos.y+=vertical*dt;
    } else if (input.jump) {
        // Jump.DoJump scales the impulse when the player is swimming.
        launch(.775f);
        departure=pos.y;
        regrab=.15f;
        jumpQueue=0;
        return false;
    } else {
        bool moving=fabsf(input.move)>.01f;
        pose(moving ? Swim : Tread);
        stroke-=dt;
        if (moving) {
            if (stroke<=0) {
                stroke=.5f;
                splashPos=pos;
                splashPos.y=room.waterline();
                splashAge=0;
                splashSpeed=0;
            }
            left=input.move<0;
            float pulse=1-cosf(stroke*float(M_PI/2));
            speed+=.15f*4.7f*input.move*pulse*dt/Tick;
        }
        speed*=.925f;
        auto plane=room.collision(background);
        float sign=background ? -1.f : 1.f;
        float u=sign*room.across(pos), next=u+sign*speed*dt;
        // Do not cross solid banks. Jumping uses normal wall and edge
        // collision, including the original top-only grass platforms.
        for (const auto& p:plane.contacts(next-Radius,next+Radius)) {
            if (p.kind || p.y<=pos.y || p.bottom()>=pos.y+Height || !plane.exposed(p,next)) continue;
            if (u<=p.lo-Radius && next>p.lo-Radius) { next=p.lo-Radius; speed=0; }
            if (u>=p.hi+Radius && next<p.hi+Radius) { next=p.hi+Radius; speed=0; }
        }
        float depth=fmaxf(0,line-pos.y);
        vertical+=(.4725f*dt+depth*.006f)/Tick;
        float y=pos.y+vertical*dt;
        if (y>=line || (depth<.025f && vertical>=0)) { y=line; vertical=0; }
        pos=room.point(sign*next,y,room.depth(pos));
        if (background) hugWalls(room);
        departure=y;
    }
    timer+=dt;
    frameIndex=room.atTime(clip,timer);
    return true;
}

void Player::tick(const Room& room, Input input, float dt) {
    regrab=fmaxf(0,regrab-dt);
    if (room.info.liquid) {
        splashAge+=dt;
        if (swimStep(room,input,dt)) return;
    }
    if (!windup && (ledgeStep(room,input,dt) || climbStep(room,input,dt))) return;
    if (grounded) {
        grace=.1f;
        departure=pos.y;
        freeFall=false;
    } else grace=fmaxf(0,grace-dt);
    jumpQueue=fmaxf(0,jumpQueue-dt);
    if (input.jump && !input.drop && (grounded || !regrab) && !windup) jumpQueue=.11f;

    const bool ready = clip!=Wakeup || input.jump || fabsf(input.move)>.1f;
    const bool wasGrounded=grounded;
    if (ready) {
        constexpr float radius=Radius, height=Height;
        // LevelManager traces from the opposite end of the same column
        // in the background. Reflect both horizontal axes, leaving HID,
        // render orientation and world coordinates unchanged.
        auto plane=room.collision(background);
        float sign=background ? -1.f : 1.f;
        float along=sign*room.across(pos), depth=sign*room.depth(pos);
        moveHorizontal(input.move,dt);
        if (grounded && (clip==Run || clip==Walk) && fabsf(input.move)>.1f && left!=(input.move<0))
            pose(RunTurn);
        if (clip==RunTurn && (fabsf(input.move)<.1f || left==(input.move<0) ||
                              timer>=room.length(RunTurn) || !grounded || input.jump)) {
            left=!left;
            pose(Idle);
        }
        if (clip!=RunTurn && fabsf(input.move)>.1f) left=input.move<0;
        if (grounded && input.jump && input.drop) {
            bool drop=false;
            const float offsets[]={0,-radius+.001f,radius-.001f};
            for (float dx:offsets) {
                auto p=plane.floorAt(along+dx,pos.y-.001f,depth,pos.y);
                if (p && p->kind==1 && fabsf(p->y-pos.y)<.001f) { drop=true; break; }
            }
            if (drop && room.info.location==Village && pos.y<=room.info.spawn.y) drop=false;
            if (drop) {
                ignoreHeight=pos.y;
                regrab=.15f;
                vertical=-1;
                grounded=false;
                grace=jumpQueue=windup=0;
                sinceJump=1;
                motion=0;
            }
        }
        if (grace>0 && jumpQueue>0 && !windup) {
            windup=.06f;
            jumpQueue=0;
            pose(Jump);
            descending=landing=false;
            timer=0;
        }
        if (windup>0 && (windup-=dt)<=0) launch(1);
        float next=along+sign*speed*dt;
        for (const auto& p:plane.contacts(next-radius,next+radius)) {
            if (p.kind || p.y<=pos.y || p.bottom()>=pos.y+height || !plane.exposed(p,next)) continue;
            if (along<=p.lo-radius && next>p.lo-radius) { next=p.lo-radius; speed=0; }
            if (along>=p.hi+radius && next<p.hi+radius) { next=p.hi+radius; speed=0; }
        }
        // Fall acts before Jump. On the launch tick the impulse replaces
        // that tick's gravity, then held input can add thrust for 250 ms.
        if (sinceJump!=0) vertical=fmaxf(-Terminal,vertical-Gravity*dt);
        if (!grounded && sinceJump<.25f && input.jumpHeld && vertical>0)
            vertical+=JumpThrust*dt;
        sinceJump+=dt;
        float y=pos.y+vertical*dt;
        bool walking=grounded;
        grounded=false;
        const Platform* support=nullptr;
        const Platform* ledge=nullptr;
        // The middle and the two feet each cast their own ray. Resolve
        // occlusion before considering collision type, height or motion.
        const float reach=(left!=background) ? -radius+.001f : radius-.001f;
        const float samples[]={next,next-reach,next+reach};
        for (float x:samples) {
            if (vertical<=0) {
                auto p=plane.floorAt(x,y-.0001f,depth,pos.y);
                if (p && pos.y+(p->motion ? .035f : .00001f)>=p->y && y<=p->y &&
                    p->y!=ignoreHeight && (!support || p->y>support->y ||
                    (p->y==support->y && fabsf(p->depth-depth)<=p->halfDepth() &&
                     fabsf(support->depth-depth)>support->halfDepth()))) support=p;
            } else {
                auto p=plane.nearest(x,y+height);
                if (p && !p->kind && pos.y+height<=p->bottom() && y+height>=p->bottom()) {
                    y=p->bottom()-height;
                    vertical=0;
                }
            }
        }
        if (!support && !regrab && !freeFall && input.climb>.45f) {
            auto p=plane.nearest(next,y+.001f);
            auto top=plane.nearest(next,y+height-.001f);
            if (p && p->kind==1 && (!top || top->kind) && p->y>y && p->y!=ignoreHeight &&
                (vertical<=0 || p->y-departure>=1.25f)) ledge=p;
        }
        if (support) {
            y=support->y;
            if (fabsf(depth-support->depth)>support->halfDepth()) depth=support->depth;
            surface=support->surface;
            motion=support->motion;
            vertical=0;
            grounded=true;
            sinceJump=1;

        } else if (ledge) {
            hold(room,*ledge,next,0);
            return;
        } else if (!regrab && !freeFall && room.outside() && vertical<=0) {
            // Catch an exposed edge with the hands. A deliberate drop must
            // pass through the original floor without grabbing it again.
            int edge=sign*speed>0 ? -1 : 1;
            for (const auto& p:plane.contacts(next-radius-.2f,next+radius+.2f)) {
                if (p.kind!=1 || p.y==ignoreHeight || !plane.supportsFeet(p,next,depth)) continue;
                if (walking && input.climb<-.45f && p.y==pos.y && fabsf(p.depth-depth)<.6f &&
                    along>=p.lo-radius && along<=p.hi+radius) {
                    hold(room,p,next,sign*speed<0 ? -1 : 1);
                    return;
                }
                float lip=edge<0 ? p.lo : p.hi;
                if (walking || fabsf(speed)<.5f || input.climb<-.25f || p.y<=departure ||
                    vertical< -5.f || p.y<=pos.y+.08f || p.y>pos.y+.91f ||
                    (next-lip)*edge<-.05f || (next-lip)*edge>.26f) continue;
                bool exposed=true;
                for (const auto& q:plane.contacts(lip,lip))
                    if (q.solid() && q.y==p.y && (edge<0 ? q.hi==lip : q.lo==lip) &&
                        plane.exposed(q,lip)) { exposed=false; break; }
                if (exposed) { hold(room,p,next,edge); return; }
            }
        }
        if (!grounded) motion=0;
        if (departure-y>8.05f && room.outside()) freeFall=true;
        pos=room.point(sign*next,y,sign*depth);
        hugWalls(room);
        if (pos.y<ignoreHeight-.1f) ignoreHeight=-1000;
    }
    animate(room,input,dt,wasGrounded);
}

void Player::rest(const Room& room,const Input& input,float dt) {
    Clip request=Idle;
    if (input.lookY<-.4f) request=LookDown;
    else if (input.lookY>.4f) request=LookUp;
    else if (fabsf(input.lookX)>.4f) request=(input.lookX<0)!=left ? LookLeft : LookRight;
    else if (glancing() && (input.lookX || input.lookY)) request=clip;
    if (glancing() || request!=Idle) {
        if (!glancing()) pose(request);
        // LookAround holds the middle cel until the stick is released,
        // then advances the return at 1.25x before another look can begin.
        if (frameIndex<4 || (frameIndex==4 && timer<room.length(clip)*.50f)) timer+=dt;
        else if (clip!=request) timer+=dt*1.25f;
        if (timer>=room.length(clip)) pose(request);
        frameIndex=room.atTime(clip,timer);
        return;
    }
    auto plane=room.collision(background);
    float sign=background ? -1.f : 1.f;
    const float x=sign*room.across(pos),d=sign*room.depth(pos);
    auto floorHere=[&](float u) {
        const auto* floor=plane.floorAt(u,pos.y-.001f,d,pos.y);
        return floor && fabsf(floor->y-pos.y)<.04f;
    };
    if (!input.move && !motion && floorHere(x-Radius+.001f)!=floorHere(x+Radius-.001f)) {
        const int edge=floorHere(x+.31f) ? -1 : 1;
        const auto* p=plane.floorAt(x-edge*.31f,pos.y-.001f,d,pos.y);
        if (p && (x-(edge<0 ? p->lo : p->hi))*edge>-.05f) {
            const auto* lower=plane.floorAt(x+.45f*edge,pos.y-1.001f,d,pos.y);
            if (!lower || lower->y<pos.y-1.01f) {
                pose(Teeter);
                timer+=dt;
                frameIndex=room.atTime(clip,timer);
                return;
            }
        }
    }
    if (specialIdle()) {
        timer+=dt;
        if (timer<room.length(clip)) { frameIndex=room.atTime(clip,timer); return; }
    }
    pose(Idle);
    // Idle.ScheduleSpecialIdle chooses a fresh delay, then cycles through
    // the same actions even if an earlier special was interrupted.
    if (idleTime<=0) {
        idleRandom^=idleRandom<<13; idleRandom^=idleRandom>>17; idleRandom^=idleRandom<<5;
        idleTime=7+2.f*(idleRandom&65535)/65536;
    }
    if ((idleTime-=dt)<=0) {
        previousIdle=previousIdle==Yawn ? IdleSleep : previousIdle==IdleSleep ? IdleLook :
            previousIdle==IdleLook && !room.bare(Idle) ? IdlePlay : Yawn;
        pose(previousIdle);
        return;
    }
    timer=fmodf(timer+dt,room.length(Idle));
    frameIndex=room.atTime(Idle,timer);
}

void Player::animate(const Room& room,const Input& input,float dt,bool wasGrounded) {
    if (clip==Wakeup && !input.jump && fabsf(input.move)<=.1f) {
        timer+=dt;
        if (timer>=room.length(Wakeup)) pose(Idle);
        else frameIndex=room.atTime(clip,timer);
        return;
    }
    if (freeFall) {
        pose(AirPanic);
        timer+=dt;
        frameIndex=room.atTime(clip,timer);
        return;
    }
    // Jumping, falling and landing are three ranges of the same sheet.
    if (!grounded || windup) {
        pose(Jump);
        landing=false;
        if (windup) { frameIndex=0; return; }
        if (vertical<=0 && !descending) {
            descending=true;
            timer=0;
            for (unsigned i=0;i<4;++i) timer+=room.frame(Jump,i).seconds;
        }
        timer=fminf(timer+dt,room.length(Jump)-.001f);
        frameIndex=room.atTime(clip,timer);
        unsigned end=descending ? 5 : 4;
        if (frameIndex>end) frameIndex=end;
        return;
    }
    if (!wasGrounded && clip==Jump) {
        landing=true;
        timer=0;
        for (unsigned i=0;i<6;++i) timer+=room.frame(Jump,i).seconds;
    }
    if (landing && clip==Jump) {
        timer+=dt;
        if (timer<room.length(Jump)) { frameIndex=room.atTime(Jump,timer); return; }
        landing=descending=false;
    }
    if (clip==RunTurn) {
        timer=fminf(timer+dt,room.length(clip));
        frameIndex=room.atTime(clip,fminf(timer,room.length(clip)-.001f));
        return;
    }
    if (fabsf(speed)>.05f || fabsf(input.move)>.01f) {
        Clip next=runTime>.2f && fabsf(speed)>3 ? Run : Walk;
        bool startRun=next==Run && clip==Walk;
        pose(next);
        if (startRun) timer=room.frame(Run,0).seconds;
        float u=1-bounded(fabsf(input.move)*2);
        timer=fmodf(timer+dt*(clip==Run ? 1.25f : 1-u*u*u),room.length(clip));
        frameIndex=room.atTime(clip,timer);
        return;
    }
    rest(room,input,dt);
}

} // namespace fez
