// Short host and Old 3DS probes. Use the same cel selection as the renderer.
#include "approach.hpp"

static int gripChecks(Game& g,FILE* log) {
    unsigned checks=0,failed=0;
    auto check=[&](bool ok,const char* label,int id) {
        ++checks;
        if (!ok) {
            ++failed;
            fprintf(log,"FAIL grip %s %d clip=%u frame=%u y=%.3f\n",
                    label,id,unsigned(g.player.clip),g.player.frameIndex,g.player.pos.y);
        }
    };
    auto& p=g.player;
    Input up{};
    up.climb=1;
    auto ledge=[&]() {
        testpad::arrival(g,Nature,0);
        auto& r=g.room();
        r.side=2;
        if (r.info.platforms<=1705) return false;
        p.hold(r,r.platforms[1705],-8.2454f,0);
        g.camera={6.3354f,10.73066f,13.7738f};
        return true;
    };
    auto soles=[&]() {
        const auto& cel=g.room().cel(p.clip,p.frameIndex);
        auto& f=cel.frame;
        auto pixels=gomez.pixels.data+cel.offset;
        for (int y=f.h-1;y>=0;--y) for (int x=0;x<f.w;++x)
            if ((gomez.palette[pixels[y*f.w+x]]&255)>127)
                return (g.hero().y-p.hoistTo.y)*16+(f.h-1-y);
        return -100.f;
    };
    for (int rear=0;rear<2;++rear) {
        if (!ledge()) { check(false,"missing-ledge",1705); break; }
        auto& r=g.room();
        if (rear) { r.side^=2; p.background=true; p.rotateGrip(r); }
        unsigned seen=0;
        for (int j=0;j<36;++j) {
            if (p.frameIndex<32) seen|=1u<<p.frameIndex;
            p.tick(r,{},Tick);
        }
        check(seen==15 && p.clip==(rear ? HangFront : HangBack),"catch",rear);
        Input sideways{};
        sideways.move=rear ? 1 : -1;
        for (int j=0;j<12;++j) p.tick(r,sideways,Tick);
        check(p.clip==(rear ? ShimmyFront : ShimmyBack) &&
              fabsf((g.hero().y-p.hoistTo.y)*16+9)<.01f,"shimmy",rear);
        p.tick(r,{},Tick);
        float before=soles();
        p.tick(r,up,Tick);
        float shift=fabsf(soles()-before);
        fprintf(log,"straight rear=%d shift=%.3f\n",rear,shift);
        check(p.clip==(rear ? PullFront : Hoist) && shift<.01f,"pull-start",rear);
        seen=0;
        float last=-100;
        for (int j=0;j<64 && p.pulling();++j) {
            if (p.frameIndex<32) seen|=1u<<p.frameIndex;
            last=soles();
            p.tick(r,{},Tick);
        }
        check(seen==127 && p.grounded && p.clip==Idle && fabsf(last)<.01f &&
              fabsf(p.pos.y-p.hoistTo.y)<.001f,"pull-end",rear);
    }
    constexpr int turns[]={-1,1};
    for (int direction:turns) {
        if (!ledge()) { check(false,"missing-ledge",1705); break; }
        for (int i=0;i<36;++i) g.tick({});
        for (int n=0;n<2;++n) {
            Input turn{};turn.turn=direction;
            g.tick(turn);
            for (int j=0;j<35 && g.turning();++j) g.tick({});
            check(!g.turning() && p.hanging>=0 && p.clip==(n ? HangFront : Corner) &&
                  p.frameIndex+1==g.room().count(p.clip),n ? "rear-turn":"side-turn",direction);
        }
        Input move{};move.move=1;
        g.tick(move);
        check(p.clip==ShimmyFront,"move-after-turn",direction);
    }
    // Same corner from both ends of a village platform. Turn with the
    // normal game input so layer selection and the grip update run together.
    for (int edge:turns) {
        testpad::arrival(g,World,0);
        auto& r=g.room();
        r.side=0;
        unsigned index=edge<0 ? 32 : 75;
        if (index>=r.info.platforms) { check(false,"missing-corner",edge); continue; }
        const auto& t=r.platforms[index];
        float lip=edge<0 ? t.lo : t.hi;
        p.hold(r,t,lip,edge);
        for (int j=0;j<36;++j) p.tick(r,{},Tick);
        Player settled=p;
        Input a{};
        a.jump=a.jumpHeld=true;
        a.move=-edge;
        p.tick(r,a,Tick);
        check(p.clip==PullCorner && p.hanging<0,"jump-toward",edge);
        p=settled;
        a.move=edge;
        p.tick(r,a,Tick);
        check(p.hanging<0 && p.vertical>0 && p.speed*edge>0,"jump-away",edge);
        auto turn=[&](int direction) {
            Input input{};
            input.turn=direction;
            g.tick(input);
            for (int j=0;j<35 && g.turning();++j) g.tick({});
        };
        for (int direction:turns) {
            p=settled;
            turn(direction);
            bool rear=direction!=edge;
            int id=(edge+1)+(rear ? 1 : 0);
            Clip hang=rear ? HangFront : HangBack;
            check(!g.turning() && p.hanging>=0 && p.background==rear && p.clip==hang &&
                  p.frameIndex+1==r.count(hang),"corner-turn",id);
            Player straight=p;
            float x=r.across(p.pos);
            for (int move:turns) {
                p=straight;
                a.move=move;
                p.tick(r,a,Tick);
                check(p.clip==(rear ? PullFront : Hoist),"straight-jump",id);
                p=straight;
                Input slide{};
                slide.move=move;
                slide.climb=-1;
                p.tick(r,slide,Tick);
                check(p.hanging>=0 && p.clip==(rear ? ShimmyFront : ShimmyBack) &&
                      (r.across(p.pos)-x)*move>0 && (r.across(p.hoistTo)-x)*move>0,
                      "diagonal-shimmy",id);
                p.tick(r,a,Tick);
                check(p.clip==(rear ? PullFront : Hoist),"shimmy-jump",id);
            }
            p=straight;
            Input down{};
            down.climb=-1;
            p.tick(r,down,Tick);
            check(p.hanging<0 && p.vertical<0,"release",id);
            p=straight;
            turn(-direction);
            check(!g.turning() && r.side==0 && p.hanging==int(index) && p.clip==Corner &&
                  p.left==(edge>0) && fabsf(r.across(p.pos)-edge*p.lipReach-lip)<.0001f &&
                  fabsf(r.depth(p.pos)-t.depth)<.0001f,"corner-return",id);
        }
    }
    // Two rows at the cabin overlap in the reverse view. The inner
    // row is listed first, half a block behind the face we turned onto.
    {
        testpad::arrival(g,AreaGraveCabin,0);
        auto& r=g.room();
        r.side=0;
        auto* rim=r.supports().nearest(31.249f,22.499f);
        if (rim && fabsf(rim->hi-31.25f)<.001f) {
            p.hold(r,*rim,rim->hi,1);
            for (int j=0;j<36;++j) p.tick(r,{},Tick);
            Input turn{};
            turn.turn=-1;
            g.tick(turn);
            for (int j=0;j<35 && g.turning();++j) g.tick({});
            Player straight=p;
            for (int dir:turns) {
                p=straight;
                p.tick(r,{float(dir)},Tick);
                check(p.clip==ShimmyFront && p.hanging>=0 &&
                      fabsf(r.platforms[p.hanging].front()-rim->hi)<.001f &&
                      (r.across(p.pos)-r.across(straight.pos))*dir>0,
                      "overlapping-lips",dir);
            }
        } else check(false,"missing-cabin-lip",0);
    }
    // Up already held when the hands reach the lip must let the catch
    // finish. A fresh press can interrupt it on the next tick.
    for (int edge=0;edge<=1;++edge) {
        testpad::arrival(g,World,0);
        auto& r=g.room();
        r.side=0;
        if (r.info.platforms<=75) { check(false,"missing-catch",edge); continue; }
        const auto& t=r.platforms[75];
        p.ledgeStep(r,up,Tick);
        p.hold(r,t,t.hi-.5f,edge);
        Player caught=p;
        Clip grab=edge ? Corner : HangBack;
        Clip pull=edge ? PullCorner : Hoist;
        unsigned seen=0;
        for (int k=0;k<60 && p.clip==grab;++k) {
            if (p.frameIndex<32) seen|=1u<<p.frameIndex;
            p.tick(r,up,Tick);
        }
        check(p.clip==pull && seen==(1u<<r.count(grab))-1,"held-up",edge);
        p=caught;
        p.tick(r,{},Tick);
        p.tick(r,up,Tick);
        check(p.clip==pull,"fresh-up",edge);
    }
    struct Start { unsigned level,index,side; bool air; Clip entry; };
    static constexpr Start starts[]={
        {Village,6,0,false,ToBackClimb},{Village,6,1,false,ToSideClimb},
        {World,5,0,false,ToBackClimb},{Village,1,2,false,ToFrontClimb},
        {World,5,0,true,JumpToBack},{World,5,1,true,JumpToSide},
        {AreaSewerHub,0,1,true,JumpToSide},{AreaSewerHub,1,3,true,JumpToSide},
        {AreaSewerHub,1,0,true,JumpToBack}
    };
    int id=0;
    for (auto s:starts) {
        testpad::arrival(g,s.level,0);
        auto& r=g.room();
        if (s.index>=r.info.climbs) { check(false,"missing",id++); continue; }
        const auto& c=r.climbs[s.index];
        r.side=(c.side()+s.side)&3;
        p.grounded=!s.air;
        p.pose(s.air ? Jump : Idle);
        p.pos=Room::unproject(c.side(),(c.lo+c.hi)*.5f,c.bottom+(s.air ? .55f : 0),c.depth);
        unsigned seen=0;
        bool attached=true;
        float y=p.pos.y;
        for (int j=0;j<40;++j) {
            p.tick(r,up,Tick);
            auto anim=p.animation(r);
            if (anim.clip==s.entry && anim.frame<32) seen|=1u<<anim.frame;
            attached&=p.climbing==int(s.index) && p.pos.y>y && anim.frame<r.count(anim.clip);
            y=p.pos.y;
        }
        unsigned count=r.count(s.entry);
        check(attached && count && count<32 && seen==((1u<<count)-1) &&
              p.animation(r).clip==p.clip,"entry",id);
        unsigned frame=p.frameIndex;
        float t=p.timer;
        bool stable=frame!=0;
        for (int view=0;view<4;++view) {
            r.side=(r.side+1)&3;
            p.rotateGrip(r);
            p.tick(r,{},Tick);
            stable&=p.frameIndex==frame && p.timer==t && p.pos.y==y;
        }
        check(stable,"climb-turn",id);
        Input jump{};jump.jump=true;
        p.tick(r,jump,Tick);
        check(p.climbing<0 && p.animation(r).clip==Jump && p.vertical>0,"release",id);
        ++id;
    }
    fprintf(log,"grips checks=%u failed=%u\n",checks,failed);
    return int(failed);
}
