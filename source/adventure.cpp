#include "room.hpp"
#include <string.h>

namespace fez {

void Game::change() {
    ++revision;
}

void Game::recount() {
    inventory={};
    unsigned spent=0;
    for (unsigned l=0;l<LocationCount;++l) {
        const auto& scene=levels[l];
        for (unsigned i=0;i<scene.info.items;++i) {
            if (!(progress.collected[l]&(1u<<i))) continue;
            switch (scene.items[i].actor()) {
                case GoldBit: ++inventory.bits; break;
                case WholeCube: inventory.bits+=8; break;
                case SmallKey: ++inventory.keys; break;
                case AntiCube: ++inventory.anti; break;
                case TreasureMap: ++inventory.maps; break;
            }
        }
        for (unsigned i=0;i<scene.info.portals;++i)
            if (scene.doors[i].key() && (progress.unlocked[l]&(1u<<i))) ++spent;
    }
    inventory.keys=inventory.keys>spent ? inventory.keys-spent : 0;
}

void Game::clearSceneState() {
    warp={};
    skySide=skyLast=skyStable=skyWind=0;
    tour={};
    preview={};
    letter={};
    for (auto& gate:gates) gate={};
    rumble=0;
    mailAge=-1;
    mailSegment=0;
    fieldBlend=1;
    assembling=false;
    rewardLift=returnView=0;
    acquired=pending=0;
    collector.shining=-1;
    collector.untilChime=7;
    collector.time=0;
    // TryInitialize credits any in-flight pieces before the room changes.
    // Neither the old path nor its world-space trail belongs in the new room.
    if (collector.flying) {
        collector.flying=0;
        if (inventory.bits==1) hint(FirstBit);
        if (inventory.bits && !(inventory.bits%8)) collector.assemble=true;
    }
    collector.angle=0;
    collector.hiddenFor=3;
    enteringTunnel=false;
    looking=false;
    tutorial={};
    overlay=Overlay::None;
    nav={};
    effect=Reward::None;
    effectTime=motionTime=recovery=0;
    memset(combination,0,sizeof(combination));
    memset(nextLine,0,sizeof(nextLine));
    room().movePlatforms(0);
}

void Game::visit() {
    if (location==Village && !mailRead) tutorial.show(Label::MAIL);
    progress.visit(location);
    if (location==Tower) hint(WorldMap);
    if (location==Core) hint(CoreTour);
    change();
}

bool Game::available(unsigned i) const {
    const auto& item=room().items[i];
    if (i==acquired && presenting() && !assembling) return false;
    if (taken(i)) return false;
    return item.kind!=AntiCube || (progress.solved[location]&(1u<<i));
}

bool Game::unlocked(unsigned index) const {
    return (progress.unlocked[location]&(1u<<index))!=0;
}

bool Game::open(unsigned index) const {
    return !room().doors[index].lock || unlocked(index);
}

void Game::hint(unsigned group) {
    if (!(progress.hints&(1u<<group))) pending|=1u<<group;
}

void Game::feedback(Reward what,Vec3 pos) {
    ++event;
    effect=what;
    effectPos=pos;
    effectTime=0;
}

bool Game::busy() const {
    switch (effect) {
        case Reward::Cube: case Reward::Map: case Reward::Anti: case Reward::Key:
        case Reward::Chest: return true;
        case Reward::OpeningDoor: return true;
        default: return false;
    }
}

float Game::lidStep() const {
    // OpenTreasure uses one eased value for the lid, orbit and release.
    // The second half starts at sqrt(1/2), not at the middle of the clip.
    float t=presenting() ? rewardStep() : opening();
    constexpr float split=.7071067811865475f;
    if (t>split) return t*t;
    float eased=t<.5f ? .5f-.5f*cosf(float(M_PI)*t) : t;
    return (t+eased)*.5f*split;
}

Vec3 Game::collectorPos() const {
    auto p=player.pos;
    p.y+=.46875f+2+.1f*sinf(collector.angle*float(M_PI));
    return p;
}

void ShardFlight::sample(Vec3 center) {
    // Vector3SplineInterpolation defaults to quadratic ease-out. Only
    // the placement of the eight middle control points uses sine-out.
    float s=step(), along=s*9;
    int index=int(along);
    float u=along-index;
    Vec3 points[4];
    for (int j=0;j<4;++j) {
        int i=index+j-1;
        if (i<=0) { points[j]=origin; continue; }
        if (i>=9) { points[j]=center; continue; }
        float f=sinf(i*float(M_PI/18));
        auto p=mix(origin,center,f);
        float phase=f*float(2*M_PI)+float(M_PI/4);
        float dx=3.5f*(.7f-sinf(phase));
        points[j]={p.x+right.x*dx,p.y+2*(.7f-cosf(phase)),p.z+right.z*dx};
    }
    auto curve=[&](float a,float b,float c,float d) {
        return b+.5f*u*(c-a+u*(2*a-5*b+4*c-d+u*(3*(b-c)+d-a)));
    };
    Vec3 p={curve(points[0].x,points[1].x,points[2].x,points[3].x),
            curve(points[0].y,points[1].y,points[2].y,points[3].y),
            curve(points[0].z,points[1].z,points[2].z,points[3].z)};
    if (!rings) {
        anchor=origin;
        rings=2;
        trail[0]={origin,{},{}};
    }
    // Align each hexagon with the tangent. Make the basis before
    // advancing the anchor, so a new segment never normalizes zero.
    Vec3 d={p.x-anchor.x,p.y-anchor.y,p.z-anchor.z};
    auto unit=[](Vec3 v,float radius)->Vec3 {
        float len=sqrtf(v.x*v.x+v.y*v.y+v.z*v.z);
        float k=len<.000001f ? 0.f : radius/len;
        return {k*v.x,k*v.y,k*v.z};
    };
    auto cross=[](Vec3 a,Vec3 b)->Vec3 {
        return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
    };
    d=unit(d,1);
    float tilt=fabsf(d.y)*float(M_PI/2);
    Vec3 x=unit(cross({0,cosf(tilt),-sinf(tilt)},d),.25f);
    Vec3 y=unit(cross(d,x),.25f);
    if (s-lastStep>.025f) {
        if (rings<Capacity) ++rings;
        else for (unsigned i=1;i<Capacity;++i) trail[i-1]=trail[i];
        anchor=p;
        lastStep=s;
    }
    trail[rings-1]={p,x,y};
}

Vec3 Game::floatingItem(unsigned index) const {
    auto p=room().itemPos(index);
    const auto& item=room().items[index];
    if (item.kind==TreasureMap) p.y+=.5f;
    if (item.kind!=Chest)
        p.y+=.1f*sinf(collector.time*float(M_PI)+7*(item.variant>>2));
    return p;
}

void Game::present(Reward what,Vec3 pos,unsigned index) {
    chestCamera=camera;
    looking=false;
    acquired=index;
    assembling=index>=room().info.items;
    rewardLift=0;
    rewardSpin=-2.f*collector.time;
    player.pose(Victory);
    player.speed=player.vertical=player.windup=0;
    feedback(what,pos);
}

void Game::updateCollector(float dt) {
    auto& c=collector;
    if (!turning()) c.time+=dt;
    if (fez && dotDone && phase==Playing && !c.assemble) {
        c.untilChime=fmaxf(0,c.untilChime-dt);
        if (c.shining>=0 && c.radius()>40) c.shining=-1;
        if (!c.untilChime && !turning() && !cinematic()) {
            unsigned bits[8],count=0;
            for (unsigned i=0;i<room().info.items;++i)
                if (room().items[i].kind==GoldBit && available(i)) bits[count++]=i;
            if (count) {
                c.shining=int(bits[c.nextRandom()%count]);
                c.untilChime=7;
                ++c.chime;
            }
        }
    }
    if (c.flying || (c.hiddenFor<2 && receivedBits()%8)) c.angle+=dt;
    c.shownFor=fminf(1,c.shownFor+dt);
    c.hiddenFor=fminf(3,c.hiddenFor+dt);
    for (unsigned i=0;i<c.flying;) {
        auto& bit=c.flight[i];
        bit.time+=dt;
        c.hiddenFor=0;
        if (bit.time<3) { ++i; continue; }
        for (unsigned j=i+1;j<c.flying;++j) c.flight[j-1]=c.flight[j];
        --c.flying;
        if (receivedBits()==1) hint(FirstBit);
        if (receivedBits()%8==0) c.assemble=true;
        change();
    }
    if (c.assemble && !cinematic() && !turning() && player.grounded && !player.windup &&
        !player.pulling() && phase==Playing && !player.freeFall) {
        c.assemble=false;
        c.hiddenFor=3;
        // SplitUpCubeHost creates a temporary treasure trile two units
        // inside the visible boundary of the level. It can sit above a
        // player standing under a low ceiling. Keep the actual support
        // and saved depth intact throughout the victory action.
        const auto& r=room();
        Vec3 center=collectorPos();
        float mid=r.depth({r.info.width*.5f,0,r.info.depth*.5f});
        float front=mid+fabsf(mid)-2+r.depth({.5f,.5f,.5f});
        present(Reward::Cube,r.point(r.across(center),center.y,front),r.info.items);
    }
}

void Game::collect(unsigned i) {
    const auto& item=room().items[i];
    auto kind=item.actor();
    progress.collected[location]|=1u<<i;
    recount();
    acquired=i;
    Vec3 pos=floatingItem(i);
    switch (kind) {
        case GoldBit: {
            auto& c=collector;
            if (c.hiddenFor>=3) c.shownFor=0;
            c.hiddenFor=0;
            float direction=c.nextRandom()&1 ? 1.f : -1.f;
            c.flight[c.flying++]={pos,room().point(direction,0,0),0,(inventory.bits-1)%8};
            feedback(Reward::Bit,pos);
            break;
        }
        case SmallKey: hint(KeyFound); break;
        case WholeCube: if (inventory.bits==8) hint(FirstCube); break;
        case TreasureMap: hint(MapFound); break;
        case AntiCube: hint(AntiFound); break;
    }
    change();
}

int Game::chest() const {
    const auto& r=room();
    if (!player.grounded || player.background) return -1;
    for (unsigned i=0;i<r.info.items;++i) {
        const auto& item=r.items[i];
        if (item.kind!=Chest || r.side!=item.side || !available(i)) continue;
        Vec3 p=item.pos;
        if (fabsf(r.across(p)-r.across(player.pos))<1 &&
            fabsf(p.y-.46875f-player.pos.y)<1 &&
            (!r.pan() || fabsf(r.depth(p)-r.depth(player.pos))<4.f)) return int(i);
    }
    return -1;
}

void Game::checkItems() {
    if (!fez || !dotDone || cinematic() || player.freeFall) return;
    const auto& r=room();
    for (unsigned i=0;i<r.info.items;++i) {
        const auto& item=r.items[i];
        if (!available(i) || item.kind==Chest) continue;
        // SplitUpCubeHost reads the two axis contacts. Their rays are
        // reversed while Gomez is behind the scenery.
        unsigned face=player.background ? r.side^2 : r.side;
        if (item.looseGold() && !(item.side&(1u<<face))) continue;
        if (item.kind==GoldBit && (collector.flying==8 ||
            collector.assemble || (collector.flying && !(inventory.bits%8)))) continue;
        Vec3 p=floatingItem(i);
        if (item.kind!=GoldBit) {
            if (fabsf(r.across(p)-r.across(player.pos))>=.75f ||
                fabsf(p.y-player.pos.y-.46875f)>=.75f) continue;
            if (player.background) {
                if (fabsf(r.depth(p)-r.depth(player.pos))>1.f) continue;
            } else if (r.depth(p)+1.f<r.frontAt(r.across(player.pos),player.pos.y+.46875f))
                continue;
            Reward what=item.kind==TreasureMap ? Reward::Map : item.kind==AntiCube ? Reward::Anti :
                        item.kind==SmallKey ? Reward::Key : Reward::Cube;
            present(what,p,i);
            return;
        }
        // As with the platforms, contact is evaluated in the current 2D
        // projection. Solid covers were resolved on each face at export.
        if (fabsf(r.across(p)-r.across(player.pos))>.56f ||
            p.y<player.pos.y-.2f || p.y>player.pos.y+1.23f) continue;
        collect(i);
        return;
    }
    if (chest()>=0) hint(Treasure);
    if (location==Core && player.pos.y>=47) hint(InventoryHelp);
}

// Row-major positions of the openings in each carved door, in trixels.
Vec3 GateState::marker(unsigned i,unsigned count) {
    int x=0,y=0;
    if (count==2 || count==4) y=(int(count)-1-2*int(i))*4;
    if (count==8 || count==16) {
        int j=int(i);
        if (count==16 && i>=8) ++j;
        if (i==0 || i==count-1) y=(i==0?1:-1)*int(count)*3/2;
        else { x=((j-1)%3-1)*8; y=int(count)*3/2-8-8*((j-1)/3); }
    } else if (count==32) {
        x=int(i%4)*6-9;
        y=21-6*int(i/4);
    } else if (count==64) {
        int j=int(i<32 ? i : 63-i);
        if (j<4) { x=(j%2)*4-2; y=26-4*(j/2); }
        else if (j<28) { x=(j-4)%6*4-10; y=18-4*((j-4)/6); }
        else { x=(j-28)*4-10+(j>=30 ? 8 : 0); y=2; }
        if (i>=32) { x=-x; y=-y; }
    }
    return {x/16.f,y/16.f,1};
}

// BitDoorState is a level component. Walking, turning, and collecting
// continue while the nearby gate counts the cubes and starts moving.
void Game::updateGates(float dt) {
    const auto& r=room();
    rumble=fmaxf(0,rumble-4*dt);
    for (unsigned i=0;i<r.info.portals;++i) {
        const auto& d=r.doors[i];
        if (!d.gate() || unlocked(i)) continue;
        auto& gate=gates[i];
        // BitDoorState transforms its forward probe twice by the art
        // object's rotation. In local view space this shifts the probe
        // toward screen right on the four-cube door and left on sixteen.
        Vec3 probe=Room::unproject(d.side,0,0,1);
        bool near=!player.background && r.side==d.side &&
                  fabsf(r.across(player.pos)-d.center()-probe.x)<2 &&
                  fabsf(player.pos.y+Player::Height*.5f-d.bottom-2)<2 &&
                  r.depth(player.pos)>=d.gateDepth()+probe.z;
        if (near) gate.close=fminf(3,gate.close+dt);
        else if (!gate.motion) gate.close=fmaxf(0,gate.close-dt);
        unsigned count=doorCubes()<d.lock ? doorCubes() : d.lock;
        unsigned lit=0;
        while (lit<count && gate.light(lit,d.lock)>.1f) ++lit;
        if (lit>gate.lit) ++gateLights;
        if (lit<gate.lit) ++gateFades;
        gate.lit=lit;
        if (count<d.lock || gate.close<=.5f) continue;
        gate.motion+=dt;
        rumble=1;
        if (gate.motion>3.5f) {
            progress.unlocked[location]|=1u<<i;
            if (location==World) hint(GateOpen);
            change();
        }
    }
}

Vec3 Game::gateOffset(unsigned i) const {
    const auto& d=room().doors[i];
    bool done=unlocked(i);
    const auto& gate=gates[i];
    if (!gate.motion && !done) return {};
    float depth=d.lock==2 ? 0 : d.lock==32 ? -.1875f : -.125f;
    float lift=d.lock>=32 ? -4 : 4;
    float dx=0,dy=lift*(done ? 1 : gate.step());
    if (!done) {
        // Keep sub-trixel shake identical in both eyes.
        unsigned t=unsigned(gate.motion/Tick)+i*241;
        uint32_t bits=(t*2654435761u)^(t*t*747796405u);
        dx=.015f*(int(bits&255)-127)/127;
        dy+=.015f*(int((bits>>8)&255)-127)/127;
    }
    return Room::unproject(d.side,dx,dy,depth);
}

void Game::checkSecret(uint8_t input) {
    if (!input || !room().info.secrets || page>=0 || busy() || !fez) return;
    memmove(combination,combination+1,sizeof(combination)-1);
    combination[sizeof(combination)-1]=input;
    const auto& r=room();
    for (unsigned s=0;s<r.info.secrets;++s) {
        const auto& secret=r.secrets[s];
        uint32_t bit=1u<<secret.item;
        if (progress.solved[location]&bit) continue;
        const auto& p=player.pos;
        if (p.x<secret.low.x || p.x>secret.high.x || p.y<secret.low.y || p.y>secret.high.y ||
            p.z<secret.low.z || p.z>secret.high.z) continue;
        if (memcmp(combination+sizeof(combination)-secret.length,secret.code,secret.length)) continue;
        progress.solved[location]|=bit;
        feedback(Reward::Secret,r.itemPos(secret.item));
        change();
    }
}

bool Game::useDoor(unsigned index) {
    const auto& d=room().doors[index];
    lockDoor=true;
    portal=index;
    Vec3 p=room().doorway(index);
    if (!open(index) && d.gate()) return false;
    if (!open(index) && !inventory.keys) {
        feedback(Reward::Denied,p);
        if (d.key()) hint(Locked);
        return false;
    }
    looking=false;
    tutorial.show(Label::None);
    phaseTime=0;
    phase=Approaching;
    return true;
}

void Game::approachDoor(float dt) {
    const auto& r=room();
    const auto& d=r.doors[portal];
    float x=r.across(player.pos), delta=d.center()-x;
    if (fabsf(delta)>.01f) {
        player.left=delta<0;
        float speed=fabsf(player.speed)*.85f+.75f*4.7f*.15f;
        float step=fminf(speed*dt,fabsf(delta))*(player.left ? -1 : 1);
        player.speed=step/dt;
        player.pos=r.point(x+step,player.pos.y,r.depth(player.pos));
        player.pose(Walk);
        player.timer+=dt;
        player.frameIndex=r.atTime(Walk,player.timer);
        return;
    }
    if (!d.hinged() || unlocked(portal)) { beginDoor(portal); return; }
    phase=Playing;
    player.left=false;
    player.speed=player.vertical=0;
    player.pos=r.doorway(portal);
    player.pose(UnlockDoor);
    feedback(Reward::OpeningDoor,player.pos);
}

bool Game::complete(unsigned i) const {
    if (!nodeVisited(i)) return false;
    const auto& node=story.nodes[i];
    unsigned level=node.level;
    const auto& r=levels[level];
    unsigned bits=0,cubes=0,chests=0,locks=0,exits=0;
    for (unsigned j=0;j<r.info.items;++j) {
        if (!(progress.collected[level]&(1u<<j))) return false;
        bits+=r.items[j].kind==GoldBit;
        cubes+=r.items[j].kind==WholeCube;
        chests+=r.items[j].kind==Chest;
    }
    unsigned secrets=unsigned(__builtin_popcount(progress.solved[level]));
    for (unsigned j=0;j<r.info.portals;++j) {
        const auto& door=r.doors[j];
        if (door.key()) {
            if (progress.unlocked[level]&(1u<<j)) locks+=door.tiles();
        } else if (door.lock) {
            if (progress.unlocked[level]&(1u<<j)) ++secrets;
        } else if (known(door.target)) exits+=door.tiles();
    }
    return bits>=node.bits && chests>=node.chests && locks>=node.locks && exits>=node.doors &&
           secrets>=node.secrets && cubes>=node.cubes;
}

void Game::mapStep(Input in) {
    if (in.turn) nav.target+=in.turn;
    nav.angle+=(nav.target-nav.angle)*.19f;
    if (fabsf(nav.target-nav.angle)<.0005f) nav.angle=nav.target;
    nav.tilt=fmaxf(-1.25f,fminf(1.25f,nav.tilt-in.lookY*.032f));
    nav.target+=in.lookX*.021f;
    int delta=in.zoom ? in.zoom : in.jump ? 1 : in.interact ? -1 : 0;
    if (nav.level+delta>=0 && nav.level+delta<5) nav.level+=delta;
    nav.zoom+=(nav.radius()-nav.zoom)*.2f;
    float a=nav.angle*float(M_PI/2);
    float right=cosf(a),forward=sinf(a);
    float speed=.015f*nav.zoom;
    nav.center.x+=in.move*right*speed;
    nav.center.z-=in.move*forward*speed;
    nav.center.y+=in.climb*speed;
    float closest=nav.zoom*.16f;
    unsigned nearest=story.nodeCount;
    for (unsigned i=0;i<story.nodeCount;++i) {
        if (!nodeVisited(i)) continue;
        auto& p=story.nodes[i].pos;
        float x=p.x-nav.center.x,y=p.y-nav.center.y,z=p.z-nav.center.z;
        float dx=x*right-z*forward,dz=x*forward+z*right;
        float dy=y*cosf(nav.tilt)-dz*sinf(nav.tilt);
        float distance=sqrtf(dx*dx+dy*dy);
        if (distance<closest) { closest=distance; nearest=i; }
    }
    if (nearest<story.nodeCount && !in.move && !in.climb) {
        cursor=nearest;
        nav.center=mix(nav.center,story.nodes[cursor].pos,.09f);
    }
    mapSide=unsigned(int(roundf(nav.angle))&3);
}

void Game::cubeStep(Input in) {
    if (in.turn && fabsf(nav.target-nav.angle)<.15f) {
        nav.target+=in.turn;
        nav.face=unsigned(int(nav.face)+4+in.turn)%4;
        nav.title(inventory.anti);
        ++nav.version;
    }
    nav.angle+=(nav.target-nav.angle)*.0875f;
    if (fabsf(nav.angle-nav.target)<.0005f) nav.angle=nav.target;
    mapSide=nav.face;
    auto& spot=nav.selection[nav.face];
    if (nav.face==1 || nav.face==2) {
        unsigned w=nav.face==1 ? 3 : 2;
        int dir=in.move<-.5f ? -1 : in.move>.5f ? 1 :
                in.climb>.5f ? -int(w) : in.climb<-.5f ? int(w) : 0;
        if (!dir) nav.direction=0;
        if (dir && (dir!=nav.direction || (nav.repeat-=Tick)<=0)) {
            bool valid=dir==1 ? spot%w+1<w : dir==-1 ? spot%w>0 :
                       dir>0 ? spot/w+1<w : spot/w>0;
            if (valid) { spot+=dir; ++nav.version; }
            nav.repeat=dir==nav.direction ? .12f : .32f;
            nav.direction=dir;
        }
    }
    cursor=spot;
    if (nav.face==1 && spot<inventory.maps && (in.jump || in.interact)) {
        overlay=Overlay::Treasure;
        mapSide=0;
        nav.flip=nav.flipTarget=0;
        nav.caption.show(Label::None);
    }
}

bool Game::menuStep(Input in) {
    nav.closing=fmaxf(0,nav.closing-Tick/(nav.wasMap ? .75f : .5f));
    if (overlay!=Overlay::None) {
        nav.time+=Tick;
        nav.caption.tick(Tick);
        nav.paper=bounded(nav.paper+(overlay==Overlay::Treasure ? 1 : -1)*Tick/.25f);
        nav.flip+=(nav.flipTarget-nav.flip)*.16f;
        if (fabsf(nav.flipTarget-nav.flip)<.001f) nav.flip=nav.flipTarget;
        if (speech() && speech()->group==MapHelp) {
            if (in.back) {
                if (lastPage()) {
                    page=-1;
                    progress.hints|=1u<<MapHelp;
                    change();
                } else ++page;
            }
            return true;
        }
        if (in.back || in.map || in.inventory) {
            if (overlay==Overlay::Treasure && !in.map) {
                overlay=Overlay::Inventory;
                mapSide=nav.face;
                nav.flipTarget=roundf(nav.flipTarget/2)*2;
                nav.title(inventory.anti);
            } else {
                nav.wasMap=overlay==Overlay::Map;
                nav.closing=1;
                overlay=Overlay::None;
            }
        } else if (overlay==Overlay::Map) mapStep(in);
        else if (overlay==Overlay::Inventory) cubeStep(in);
        else if (overlay==Overlay::Treasure) {
            nav.angle+=(nav.target-nav.angle)*.0875f;
            if (in.turn || in.jump || in.interact) {
                mapSide^=1;
                nav.flipTarget+=in.turn ? in.turn : 1;
            }
        }
        return true;
    }
    if (!fez || !dotDone || phase!=Playing || turning() || cinematic()) return false;
    // BIG_TOWER script 0 calls AllowMapUsage after DOT_MAP_INFO_D.
    // Conversations already block this branch until fully dismissed.
    if (in.map && !(progress.hints&(1u<<WorldMap))) in.map=false;
    if (in.map || in.inventory) {
        overlay=in.map ? Overlay::Map : Overlay::Inventory;
        nav=Navigation{};
        if (!in.map) nav.title(inventory.anti);
        cursor=mapSide=0;
        if (in.map) {
            for (unsigned i=0;i<story.nodeCount;++i) if (story.nodes[i].level==location) {
                cursor=i;
                break;
            }
            nav.center=story.nodes[cursor].pos;
            nav.angle=nav.target=room().side;
            nav.tilt=.45f;
            mapSide=room().side;
            if (!(progress.hints&(1u<<MapHelp))) page=story.find(MapHelp);
        }
        return true;
    }
    return false;
}

bool Game::adventureStep(Input in,float dt) {
    if (effect!=Reward::None) {
        effectTime+=dt;
        if (presenting()) {
            auto& r=room();
            float u=(1-lidStep())*2;
            float turn=1+(effect==Reward::Map ? 8 : 4)*u*u;
            if (lidStep()>.5f) rewardSpin+=turn*dt*(2.f/(60*Tick));
            rewardLift=.95f*(1-powf(.95f,effectTime/Tick));
            player.frameIndex=r.atTime(Victory,fminf(effectTime*.9f,r.length(Victory)-.001f));
            if (rewardStep()>=1 && (effectTime>4.6f || in.jump || in.interact)) {
                if (assembling) {
                    if (inventory.bits==8) hint(FirstCube);
                    change();
                } else collect(acquired);
                effect=Reward::None;
                assembling=false;
                returnView=1;
                // OpenTreasure restores the former depth, not the height.
                // Resume gravity at the end of the attenuated rise.
                player.pos.y+=rewardLift;
                player.departure=player.pos.y;
                player.grounded=false;
                player.grace=0;
                player.motion=0;
                player.vertical=.05f*powf(.95f,effectTime/Tick)/Tick;
                player.pose(Jump);
            }
            return true;
        }
        if (effect==Reward::Chest) {
            auto& r=room();
            player.frameIndex=r.atTime(OpenChest,fminf(effectTime*.9f,r.length(OpenChest)-.001f));
            if (opening()>=1 && (effectTime+dt>8 || in.jump || in.interact)) {
                if (r.fixed() || r.pan() || !r.outside()) camera=chestCamera;
                player.pose(Idle);
                collect(acquired);
                // The treasure has already been presented during the orbit.
                effect=Reward::None;
            }
            return true;
        }
        if (effect==Reward::OpeningDoor) {
            float length=room().length(UnlockDoor);
            player.frameIndex=room().atTime(player.clip,fminf(effectTime,length-.001f));
            if (effectTime>=length) {
                player.pose(Idle);
                progress.unlocked[location]|=1u<<portal;
                recount();
                change();
                effect=Reward::None;
                if (room().doors[portal].hinged()) beginDoor(portal);
            }
            return true;
        }
        if (busy()) return true;
        if (effectTime>=1.8f) effect=Reward::None;
    }
    if (act!=Act::Free || page>=0 || !dotDone) return false;
    if (pending && player.grounded) {
        unsigned group=unsigned(__builtin_ctz(pending));
        pending&=~(1u<<group);
        progress.hints|=1u<<group;
        talk(group);
        change();
        return true;
    }
    if (in.interact) {
        int i=chest();
        if (i>=0) {
            acquired=unsigned(i);
            chestCamera=camera;
            looking=false;
            feedback(Reward::Chest,room().itemPos(acquired));
            player.speed=player.vertical=0;
            player.left=false;
            player.pose(OpenChest);
            return true;
        }
    }
    return false;
}
} // namespace fez
