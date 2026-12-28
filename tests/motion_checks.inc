// Targeted input and sprite checks, shared by the host and Old 3DS.
#include "approach.hpp"

static int motionChecks(Game& g,FILE* log) {
    auto& p=g.player;
    unsigned checks=0,failed=0;
    auto check=[&](bool ok,const char* label,int id) {
        ++checks;
        if (ok) return;
        ++failed;
        fprintf(log,"FAIL motion %s %d clip=%u frame=%u y=%.3f\n",
                label,id,unsigned(p.clip),p.frameIndex,p.pos.y);
    };
    constexpr int directions[]={-1,1};
    // Climb into the top from both side views of the two suspended ladders.
    for (unsigned index=0;index<2;++index) for (int dir:directions) {
        testpad::arrival(g,AreaSewerHub,1);
        auto& r=g.room();
        if (index>=r.info.climbs) { check(false,"missing-ladder",int(index)); continue; }
        auto& c=r.climbs[index];
        r.side=(c.side()+(dir>0 ? 1 : 3))&3;
        p.pos=Room::unproject(c.side(),(c.lo+c.hi)*.5f,c.top-.22f,c.depth);
        p.climbing=int(index);
        p.gripSide=c.side();
        p.grounded=false;
        p.rotateGrip(r);
        Player start=p;
        float x=r.across(p.pos);
        Input up{};
        up.climb=1;
        up.move=float(dir);
        unsigned seen=0;
        for (int k=0;k<85;++k) {
            p.tick(r,up,Tick);
            if (p.clip==OverLadder && p.frameIndex<32) seen|=1u<<p.frameIndex;
            if (p.grounded || (p.climbing<0 && p.clip!=OverLadder)) break;
        }
        int id=(int(index)+1)*dir;
        check(seen==127,"over-ladder",id);
        for (int k=0;k<10;++k) p.tick(r,{},Tick);
        check(p.grounded && p.climbing<0 && fabsf(p.pos.y-c.top)<.001f &&
              (r.across(p.pos)-x)*dir>.5f,"ladder-floor",id);
        p=start;
        up.move=0;
        bool straight=true;
        for (int k=0;k<25;++k) {
            p.tick(r,up,Tick);
            straight&=p.clip!=OverLadder;
        }
        check(straight,"no-auto-vault",id);
        bool held=p.climbing==int(index) && p.clip==ClimbSide;
        Input across{};
        across.move=float(dir);
        p.tick(r,across,Tick);
        check(held && p.clip==OverLadder,"last-rung",id);
        // Negative control. Extend the ladder one cell past its landing.
        p=start;
        float oldTop=c.top;
        c.top+=1;
        p.pos.y+=1;
        up.move=float(dir);
        bool overVoid=false;
        for (int k=0;k<25;++k) {
            p.tick(r,up,Tick);
            overVoid|=p.clip==OverLadder;
        }
        c.top=oldTop;
        check(!overVoid,"no-floor",id);
    }
    testpad::arrival(g,World,0);
    auto& r=g.room();
    r.side=0;
    // Two ends of the same exposed three-block platform in the village.
    for (int dir:directions) {
        unsigned index=dir<0 ? 32 : 75;
        if (index>=r.info.platforms) { check(false,"missing-edge",dir); continue; }
        const auto& t=r.platforms[index];
        float lip=dir<0 ? t.lo : t.hi;
        p=Player{};
        p.pos=r.point(lip-dir*.03f,t.y,t.depth);
        p.grounded=true;
        p.left=dir<0;
        p.pose(Idle);
        p.tick(r,{},Tick);
        check(p.clip==Teeter,"teeter",dir);
        Input down{};
        down.climb=-1;
        unsigned seen=0;
        for (int k=0;k<60;++k) {
            p.tick(r,k==0 ? down : Input{},Tick);
            if (p.clip==LowerCorner && p.frameIndex<32) seen|=1u<<p.frameIndex;
        }
        check(seen==255 && p.clip==Corner && p.corner==dir && p.hanging==int(index) &&
              p.left==(dir>0),"lower-corner",dir);
        Input up{};
        up.climb=1;
        p.tick(r,up,Tick);
        for (int k=0;k<64;++k) p.tick(r,{},Tick);
        check(p.grounded && p.hanging<0 && fabsf(p.pos.y-t.y)<.001f,"return-top",dir);
        for (int rear=0;rear<2;++rear) {
            p=Player{};
            r.side=0;
            p.hold(r,t,lip-dir*.13f,0);
            if (rear) { r.side=2; p.background=true; p.rotateGrip(r); }
            for (int k=0;k<36;++k) p.tick(r,{},Tick);
            Input move{};
            move.move=float(rear ? -dir : dir);
            seen=0;
            for (int k=0;k<57;++k) {
                p.tick(r,move,Tick);
                if (p.clip==(rear ? FrontToCorner : BackToCorner) && p.frameIndex<32)
                    seen|=1u<<p.frameIndex;
            }
            check(seen==31 && p.clip==Corner && p.hanging>=0,
                  rear ? "front-corner":"back-corner",dir);
            if (!rear) {
                move.move*=-1;
                seen=0;
                for (int k=0;k<48;++k) {
                    p.tick(r,move,Tick);
                    if (p.clip==CornerToBack && p.frameIndex<32) seen|=1u<<p.frameIndex;
                }
                check(seen==31 && p.clip==ShimmyBack && p.hanging>=0,"corner-back",dir);
            }
            r.side=0;
        }
    }
    // Re-press while the head is already returning to the neutral pose.
    for (int axis=0;axis<4;++axis) {
        p=Player{};
        p.pose(Idle);
        p.pos=r.point(24.5f,26,27.5f);
        p.grounded=true;
        Input look{};
        if (axis<2) look.lookY=axis ? -1 : 1;
        else look.lookX=axis==2 ? -1 : 1;
        for (int k=0;k<60;++k) p.tick(r,look,Tick);
        Clip held=p.clip;
        check(p.glancing() && p.frameIndex==4,"hold-look",axis);
        for (int k=0;k<40 && p.frameIndex<6;++k) p.tick(r,{},Tick);
        for (int k=0;k<60;++k) p.tick(r,look,Tick);
        check(p.clip==held && p.frameIndex==4,"repeat-look",axis);
        for (int k=0;k<50;++k) p.tick(r,{},Tick);
        check(p.clip==Idle,"end-look",axis);
    }
    // Horizontal offsets from the original action map, in sprite pixels.
    struct Anchor { Clip clip; float dx; };
    static constexpr Anchor anchors[]={
        {IdlePlay,-.5f},{IdleSleep,1},{IdleLook,-1},{Teeter,-1},
        {Push,2},{Lift,1},{DropTrile,1},{Throw,2},{ThrowHeavy,3},
        {Carry,1},{CarryWalk,1},{CarryJump,1},{CarryHeavyJump,-1},
        {Victory,1},{UnlockDoor,1},{Die,3},{ExitDoor,1},{CrushX,-.5f}
    };
    for (auto a:anchors) {
        p.pose(a.clip);
        auto& f=r.frame(a.clip,0);
        check(fabsf(f.w*.5f-p.spriteAnchor(r,f)-a.dx)<.001f,"anchor",int(a.clip));
    }
    // The bomb is already lifted at the entrance. Follow its actual body
    // through every frame of the approach, half-turn and change of view.
    struct Mouth { unsigned level,side; float x,y,z; };
    static constexpr Mouth mouths[]={
        {AreaAncientWalls,0,24.3f,15,23.5f},{AreaAncientWalls,2,-24.7f,15,-23.5f},
        {AreaAncientWalls,1,-5.7f,24,38.5f},{AreaAncientWalls,3,5.3f,24,-36.5f},
        {AreaGraveyardA,0,39.8f,61.5f,20.5f},{AreaGraveyardA,2,-40.2f,61.5f,-6.5f}
    };
    for (auto m:mouths) {
        testpad::arrival(g,m.level,0);
        auto& room=g.room();
        room.side=m.side;
        p.pos=room.point(m.x,m.y,m.z);
        p.grounded=true;
        unsigned i=0;
        while (i<room.bodyCount && room.bodies[i].actor!=Bomb) ++i;
        int id=int(m.level*10+m.side);
        if (i==room.bodyCount) { check(false,"missing-bomb",id); continue; }
        auto& a=g.machines;
        a.hand.phase=Handling::Holding;
        a.hand.index=int(i);
        a.poses[i].enable(false);
        a.poses[i].grounded=false;
        p.carrying=1;
        g.carryStep(0);
        bool ok=g.tryTunnel();
        unsigned seen=0;
        for (int k=0;k<65 && g.enteringTunnel;++k) {
            g.tick({});
            auto obj=a.poses[i].center(room.bodies[i]);
            ok&=p.clip==(g.enteringTunnel ? CarryWalk : Carry) &&
                a.hand.phase==Handling::Holding && p.carrying==1 &&
                fabsf(room.depth(obj)-room.depth(p.pos))<.001f &&
                fabsf(room.across(obj)-room.across(p.pos)-(p.left ? -1.f : 1.f)/16)<.001f;
            if (p.clip==CarryWalk && p.frameIndex<32) seen|=1u<<p.frameIndex;
        }
        check(ok && !g.enteringTunnel && room.side==(m.side^2) && (seen&7)==7,
              "carry-tunnel",id);
    }
    fprintf(log,"motion checks=%u failed=%u\n",checks,failed);
    return int(failed);
}
