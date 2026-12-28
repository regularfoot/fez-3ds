// Down + jump and door eligibility, with real collision data and pad edges.
#include "approach.hpp"

static int lowerChecks(Game& g,FILE* log) {
    unsigned checks=0,failed=0;
    auto& p=g.player;
    auto check=[&](bool ok,const char* name,int id) {
        ++checks;
        if (ok) return;
        ++failed;
        fprintf(log,"FAIL lower %s %d clip=%u frame=%u y=%.3f phase=%d\n",
                name,id,unsigned(p.clip),p.frameIndex,p.pos.y,int(g.phase));
    };
    constexpr unsigned down=testpad::Down,combo=down|testpad::A;
    // Leave Gomez's house after the reboot. The doorway stands two
    // rows behind the front of the porch, even though the tops align.
    g.newGame();
    g.flow.screen=Screen::Play;
    g.resume(true);
    auto play=[&](int count,Input input={}) {
        while (count-->0) g.tick(input);
    };
    play(150);
    play(28,{1.f});
    play(24);
    play(185,testpad::decode(testpad::Up,0));
    play(3);
    check(g.location==World && g.phase==Playing && p.grounded && p.atDoor(g.room()),
          "leave-house",0);
    if (g.location==World) {
        auto& r=g.room();
        const auto start=p;
        constexpr int walks[]={0,-12,12,-79};
        for (int ticks:walks) {
            p=start;
            play(ticks<0 ? -ticks : ticks,{ticks<0 ? -1.f : 1.f});
            play(55);
            bool corner=ticks==-79;
            play(1,testpad::decode(corner ? down : combo,0));
            auto onRim=[&] {
                return !p.background && r.depth(p.pos)==40.5f && r.depth(p.hoistTo)==40.5f &&
                       r.depth(g.hero())==40.5f;
            };
            bool clear=p.clip==(corner ? LowerCorner : Lower) && onRim();
            for (int k=0;k<80;++k) {
                play(1);
                clear&=onRim();
            }
            check(clear && p.clip==(corner ? Corner : HangBack) && p.hanging>=0 &&
                  r.platforms[p.hanging].front()==41,"porch-rim",ticks);
            play(1,testpad::decode(testpad::Up,0));
            clear=p.pulling();
            for (int k=0;k<90 && p.pulling();++k) {
                clear&=onRim();
                play(1);
            }
            check(clear && p.grounded && p.pos.y==22 && r.depth(p.pos)==40.5f,
                  "porch-pull",ticks);
        }
    }
    struct Lip { unsigned level,side; float x,y,z; };
    constexpr Lip ledges[]={{House,1,-14.5f,10,7.5f},{World,0,24.5f,26,27.5f},
                            {AreaSewerHub,0,6.5f,42,12.0625f}};
    auto stand=[&](Lip s) {
        testpad::arrival(g,s.level,0);
        auto& r=g.room();
        r.side=s.side;
        p=Player{};
        p.pose(Idle);
        p.pos=r.point(s.x,s.y,s.z);
    };
    constexpr int directions[]={-1,1};
    for (auto s:ledges) for (int dir:directions) {
        stand(s);
        int id=(int(s.level)+1)*dir;
        auto& r=g.room();
        p.left=dir<0;
        auto step=[&](unsigned held,unsigned last=0) { p.tick(r,testpad::decode(held,last),Tick); };
        step(down);
        check(p.grounded && p.hanging<0,"down-only",id);
        step(combo,down);
        bool lowering=p.clip==Lower && p.hanging>=0 && !p.grounded;
        check(lowering,"start",id);
        if (!lowering) continue;
        auto start=p;
        unsigned seen=0,ticks=0;
        bool stable=true;
        while (p.clip==Lower && ticks<65) {
            if (p.frameIndex<32) seen|=1u<<p.frameIndex;
            stable&=!p.turnAllowed() && fabsf(r.across(g.hero())-s.x)<.001f &&
                    fabsf(g.hero().y-s.y+10.f/16)<.001f && p.hanging==start.hanging;
            step(down,combo);
            ++ticks;
        }
        check(stable && seen==127 && fabsf(ticks*Tick-.56f)<Tick,"all-frames",id);
        for (int j=0;j<20;++j) step(down,down);
        check(p.clip==HangBack && p.frameIndex+1==r.count(HangBack) &&
              p.hanging==start.hanging && p.turnAllowed() && !p.background,"rest",id);
        auto hung=p;
        step(testpad::Up,down);
        for (int j=0;j<90 && !p.grounded;++j) step(0);
        check(p.grounded && p.hanging<0 && fabsf(p.pos.y-s.y)<.001f,"climb-back",id);
        p=hung;
        step(0,down);
        step(down);
        check(p.hanging<0 && !p.grounded && p.vertical<0,"let-go",id);
        p=start;
        step(0,combo);
        step(down);
        check(p.hanging<0 && !p.grounded && p.vertical<0,"interrupt",id);
    }
    // At a step in the front edge, a row of tiles continues inside the
    // next platform. Starting in front must never let us shimmy into it.
    for (int dir:directions) {
        stand(dir>0 ? Lip{World,0,33.998f,26,35.5f} : Lip{World,0,33.002f,42,37.5f});
        auto& r=g.room();
        p.tick(r,testpad::decode(combo,0),Tick);
        for (int k=0;k<65;++k) p.tick(r,{},Tick);
        int held=p.hanging;
        for (int k=0;k<12;++k) p.tick(r,{float(dir)},Tick);
        check(held>=0 && p.hanging==held && p.clip==HangBack,"blocked-shimmy",dir);
    }
    // The quarter-block rim and the full block behind it project to
    // different corners. Keep the outside edge under the hands.
    stand({PivotWater,0,15.75f,20,12.5f});
    p.left=true;
    p.pose(Teeter);
    p.tick(g.room(),testpad::decode(down,0),Tick);
    check(p.clip==LowerCorner && p.hanging>=0 && g.room().platforms[p.hanging].lo==15.75f &&
          g.room().depth(p.pos)==16.125f,"quarter-block-rim",0);
    stand({World,0,32.5f,52,34.5f});
    p.tick(g.room(),testpad::decode(combo,0),Tick);
    check(p.clip==Jump && p.hanging<0 && p.pos.y<52,"stacked-drop",0);
    stand(ledges[1]);
    p.tick(g.room(),testpad::decode(combo|testpad::Right,0),Tick);
    check(p.grounded && p.hanging<0,"moving",0);
    stand(ledges[1]);
    p.background=true;
    p.tick(g.room(),testpad::decode(combo,0),Tick);
    check(p.clip!=Lower && p.hanging<0,"background",0);
    stand({Village,0,26.5f,28,24.5f});
    p.tick(g.room(),testpad::decode(combo,0),Tick);
    check(p.clip!=Lower && p.hanging<0,"ladder",0);

    // These sheets exist in the original despite the ordinary door
    // action gate. Verify their metadata independently of playability.
    struct Sheet { Clip clip; unsigned count; float duration; };
    constexpr Sheet sheets[]={{CarryEnter,13,1.69f},{CarryExit,11,1.43f},
                              {CarryHeavyEnter,13,1.69f},{CarryHeavyExit,11,1.12f}};
    for (auto s:sheets) {
        auto& room=g.room();
        bool ok=room.count(s.clip)==s.count && fabsf(room.length(s.clip)-s.duration)<.001f;
        for (unsigned j=0;ok && j<s.count;++j) {
            auto& f=room.frame(s.clip,j);
            ok=f.w && f.h && f.seconds>0;
        }
        check(ok,"carry-sheet",int(s.clip));
    }

    // Lift with X, then place the actor and the same body at a real door.
    // EnterDoor rejects both carry families, even at an already open door.
    constexpr unsigned rooms[]={Village,AreaZuSwitch};
    for (unsigned level:rooms) {
        bool heavy=level==AreaZuSwitch;
        for (int opened=0;opened<2;++opened) {
            int id=(heavy ? 10 : 0)+opened;
            testpad::arrival(g,level,0);
            auto& r=g.room();
            auto& a=g.machines;
            unsigned i=0;
            while (i<r.bodyCount && r.bodies[i].actor!=(heavy ? Box : Vase)) ++i;
            if (i==r.bodyCount) { check(false,"missing-body",id); continue; }
            const auto& b=r.bodies[i];
            int dir=heavy ? -1 : 1;
            p.pos=r.point(r.across(b.pos)-dir*(Player::Radius+.5f),b.pos.y-.5f,r.depth(b.pos));
            p.left=dir<0;
            g.tick(testpad::decode(testpad::X,0));
            for (int k=0;k<110 && a.hand.phase==Handling::Lifting;++k) g.tick({});
            bool lifted=p.carrying==(heavy ? 2u : 1u) && a.hand.phase==Handling::Holding &&
                        a.hand.index==int(i);
            check(lifted,"lift",id);
            if (!lifted) continue;
            if (opened) g.progress.unlocked[level]|=1u;
            else g.progress.unlocked[level]&=~1u;
            auto pickup=p.pos;
            p.pos=r.doorway(0);
            p.speed=p.vertical=0;
            p.grounded=true;
            g.lockDoor=false;
            g.carryStep(0);
            check(p.door(r)==0 && g.open(0) && r.doors[0].hinged() &&
                  g.unlocked(0)==bool(opened),"entrance",id);
            auto before=g.progress.unlocked[level];
            bool held=true;
            for (int k=0;k<14;++k) {
                g.tick(testpad::decode(testpad::Up,k ? testpad::Up : 0));
                held&=g.location==level && g.phase==Playing && g.effect!=Reward::OpeningDoor &&
                      p.clip==(heavy ? CarryHeavy : Carry) && a.hand.index==int(i) &&
                      a.hand.phase==Handling::Holding && p.carrying==(heavy ? 2u : 1u) &&
                      g.progress.unlocked[level]==before;
                if (!held) break;
            }
            check(held,"carry-at-door",id);
            if (!held) continue;
            g.tick({});
            if (heavy) {
                // Both sides of the door are walled in. Set the block
                // down on the open side of its original platform.
                p.pos=pickup;
                g.carryStep(0);
                g.tick(testpad::decode(testpad::R,0));
                for (int k=0;k<40 && g.turning();++k) g.tick({});
            }
            g.tick(testpad::decode(testpad::X,0));
            for (int k=0;k<90 && a.hand.phase==Handling::Placing;++k) g.tick({});
            check(!p.carrying && a.hand.phase==Handling::None,"place",id);
            if (heavy) {
                r.side=r.doors[0].side;
                p.pos=r.doorway(0);
                p.grounded=true;
            }
            g.tick(testpad::decode(testpad::Up,0));
            check(g.phase==Leaving || g.phase==Approaching || g.effect==Reward::OpeningDoor,
                  "empty-hands",id);
            bool enter=false,exit=false;
            for (int k=0;k<360;++k) {
                enter|=p.clip==EnterDoor;
                exit|=p.clip==ExitDoor;
                if (g.location!=level && g.phase==Playing) break;
                g.tick({});
            }
            check(enter && exit && g.location==r.doors[0].target && g.phase==Playing &&
                  !p.carrying && a.hand.index<0,"arrival",id);
        }
    }
    fprintf(log,"lower checks=%u failed=%u\n",checks,failed);
    return int(failed);
}
