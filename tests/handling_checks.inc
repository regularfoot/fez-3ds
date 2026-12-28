// Use the same input sequences on the host and in the Old 3DS physics lab.
#include "approach.hpp"

static int handlingChecks(Game& g,FILE* log) {
    unsigned checks=0,failed=0;
    auto check=[&](bool ok,const char* action,int variant) {
        ++checks;
        if (ok) return;
        ++failed;
        fprintf(log,"FAIL %s variant=%d clip=%d frame=%u hand=%d y=%.3f\n",
                action,variant,int(g.player.clip),g.player.frameIndex,int(g.machines.hand.phase),
                g.player.pos.y);
    };
    auto& p=g.player;
    auto& a=g.machines;
    auto place=[&](unsigned level,int dir) -> int {
        testpad::arrival(g,level,0);
        auto& r=g.room();
        unsigned kind=level==Village ? Vase : level==Waterfall ? Bomb : Box;
        for (unsigned i=0;i<r.bodyCount;++i) {
            const auto& b=r.bodies[i];
            if (b.actor!=kind) continue;
            p.pos=r.point(r.across(b.pos)-dir*(Player::Radius+.5f),b.pos.y-.5f,r.depth(b.pos));
            p.left=dir<0;
            return int(i);
        }
        return -1;
    };
    auto lift=[&](unsigned level,int dir) -> int {
        int i=place(level,dir);
        if (i<0) return -1;
        g.tick(testpad::decode(testpad::X,0));
        for (unsigned j=0;j<110 && a.hand.phase==Handling::Lifting;++j) g.tick({});
        return a.hand.phase==Handling::Holding && i==a.hand.index ? i : -1;
    };
    // Place through X. The released object should touch the floor before
    // gravity runs, leaving no overlap between Gomez and the new collider.
    constexpr unsigned levels[]={Village,Waterfall,AreaZuSwitch};
    constexpr int directions[]={-1,1};
    for (unsigned level:levels) {
        for (int dir:directions) {
            if ((level==Waterfall && dir<0) || (level==AreaZuSwitch && dir>0)) continue;
            int i=lift(level,dir);
            check(i>=0,"lift",dir*int(level));
            if (i<0) continue;
            auto& r=g.room();
            const auto& b=r.bodies[i];
            auto& m=a.poses[i];
            if (level==AreaZuSwitch) {
                // Use the open side of the switch platform.
                g.tick(testpad::decode(testpad::R,0));
                for (int j=0;j<40 && g.turning();++j) g.tick({});
            }
            auto start=p.pos;
            g.tick(testpad::decode(testpad::X,0));
            bool anim=a.hand.phase==Handling::Placing;
            Clip clip=level==AreaZuSwitch ? DropHeavy : DropTrile;
            unsigned frames=0;
            for (unsigned j=0;j<90 && a.hand.phase==Handling::Placing;++j) {
                anim&=p.clip==clip && p.frameIndex<r.count(clip);
                if (p.frameIndex<32) frames|=1u<<p.frameIndex;
                g.tick({});
            }
            auto q=m.center(b);
            check(anim && r.count(clip)<32 && frames==(1u<<r.count(clip))-1 &&
                  a.hand.phase==Handling::None && !p.carrying &&
                  fabsf(q.y-start.y-.5f)<.001f &&
                  fabsf(r.across(q)-r.across(start)-dir*(Player::Radius+.5f))<.001f,
                  "place",dir*int(level));
            for (int j=0;j<24;++j) g.tick({});
            check(m.grounded && !m.disabled && !m.hidden,"rest",dir*int(level));
        }
    }
    for (unsigned level:levels) {
        if (level==Village) continue;
        bool heavy=level==AreaZuSwitch;
        for (int dir:directions) {
            int i=lift(level,heavy ? -1 : 1);
            check(i>=0,"turn-lift",dir*int(level));
            if (i<0) continue;
            auto& r=g.room();
            unsigned side=r.side;
            bool ok=true;
            unsigned turn=dir==1 ? testpad::R : testpad::L;
            for (int j=0;j<60;++j) {
                g.tick(testpad::decode(j==0 || j==10 ? turn : 0,0));
                auto q=a.poses[i].center(r.bodies[i]);
                ok&=p.clip==(heavy ? CarryHeavy : Carry) && a.hand.phase==Handling::Holding &&
                    p.carrying==(heavy ? 2u : 1u) && fabsf(r.depth(q)-r.depth(p.pos))<.001f &&
                    fabsf(r.across(q)-r.across(p.pos)-(heavy ? 0.f : 1.f/16))<.001f;
            }
            check(ok && r.side==(side^2) && !g.turning(),"double-turn",dir*int(level));
        }
    }
    constexpr int jumpTicks[]={0,20,54};
    for (int when:jumpTicks) {
        int i=place(AreaZuSwitch,-1);
        check(i>=0,"box",when);
        if (i<0) continue;
        float start=p.pos.y;
        bool ok=true;
        for (int j=0;j<when+12;++j) {
            unsigned mask=testpad::Left;
            if (j>=when) mask|=testpad::A;
            g.tick(testpad::decode(mask,j==when ? unsigned(testpad::Left) : mask));
            if (j==when-1) ok&=p.clip==(when==54 ? Push : Grab);
            if (j>=when) ok&=a.hand.phase==Handling::None && p.clip==Jump;
        }
        check(ok && !p.grounded && p.pos.y>start+.2f,"jump-from-push",when);
    }
    // The action owns the hands, not gravity. Compare the first airborne
    // step with the same jump without X, on both sides of the apex.
    constexpr int airTicks[]={10,28};
    for (int when:airTicks) for (int dir:directions) {
        bool toss=dir>0;
        int i=lift(Waterfall,1);
        check(i>=0,"bomb-lift",when);
        if (i<0) continue;
        auto& r=g.room();
        for (int j=0;j<when;++j) g.tick(testpad::decode(j<15 ? testpad::A : 0,j ? testpad::A : 0));
        auto expected=p;
        Input air{};
        air.jumpHeld=when<15;
        expected.tick(r,air,Tick);
        auto action=air;
        action.interact=true;
        action.move=toss ? 1 : 0;
        bool rising=p.vertical>0;
        g.tick(action);
        check(!p.grounded && rising==(when==10) && p.clip==(toss ? Throw : DropTrile) &&
              fabsf(p.pos.y-expected.pos.y)<.001f && fabsf(p.vertical-expected.vertical)<.001f,
              "airborne-X",toss ? when : -when);
        bool stuck=false,released=false;
        for (int j=1;j<90 && a.hand.phase!=Handling::None;++j) {
            float y=p.pos.y;
            air.jumpHeld=when+j<15;
            g.tick(air);
            if (!p.grounded && p.pos.y==y && fabsf(p.vertical)>.1f) stuck=true;
            if (toss && !p.carrying && !a.poses[i].disabled && !a.poses[i].grounded) released=true;
        }
        check(!stuck && a.hand.phase==Handling::None && !p.carrying && (!toss || released),
              "airborne-release",toss ? when : -when);
        for (unsigned j=0;j<45 && !p.grounded;++j) g.tick({});
        check(p.grounded && !g.falls && p.climbing<0 && p.hanging<0,"airborne-land",toss ? when : -when);
    }
    // Straddle the lift seam at the instant group 23 starts. Seed only
    // the initial grip, then shimmy, wait and pull up via normal input.
    for (int dir:directions) {
        testpad::arrival(g,AreaWeightswitchTemple,0);
        auto& r=g.room();
        r.side=0;
        auto lip=[&](float x) -> const Platform* {
            for (const auto& t:r.supports().contacts(x,x))
                if (t.active() && t.kind==1 && t.lo<x && t.hi>x && t.depth==27.5f && t.y==29)
                    return &t;
            return nullptr;
        };
        float x=15-.005f*dir;
        auto from=lip(x),to=lip(15+.005f*dir);
        bool ok=from && to && from->motion!=to->motion;
        if (ok) {
            p.hold(r,*from,x,0);
            for (int j=0;j<30;++j) g.tick({});
            g.triggerPath(23);
            g.tick(testpad::decode(dir>0 ? testpad::Right : testpad::Left,0));
            for (int j=0;j<60;++j) {
                ok&=p.hanging==int(to-r.platforms.data) && p.motion==to->motion &&
                    fabsf(p.hoistTo.y-to->y)<.001f && fabsf(p.pos.y+.93f-to->y)<.001f;
                g.tick({});
            }
            ok&=fabsf(from->y-to->y)>.8f;
            g.tick(testpad::decode(testpad::Up,0));
            ok&=p.pulling();
            for (int j=0;j<120 && p.pulling();++j) g.tick({});
            ok&=p.grounded && p.motion==to->motion && fabsf(p.pos.y-to->y)<.001f;
        }
        check(ok,"lift-shimmy",dir);
    }
    fprintf(log,"handling checks=%u failed=%u\n",checks,failed);
    return int(failed);
}
