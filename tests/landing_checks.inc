// Short contact cases for both the host and the on-device physics probe.
#include "approach.hpp"

static int landingChecks(Game& g,FILE* log) {
    unsigned checks=0,failed=0;
    auto& p=g.player;
    auto check=[&](bool ok,const char* name,int id) {
        ++checks;
        if (ok) return;
        ++failed;
        fprintf(log,"FAIL landing %s %d room=%u pos=%.4f speed=%.4f lift=%u\n",
                name,id,unsigned(g.location),p.pos.y,p.speed,p.motion);
    };
    // Four strokes from real lift groups. Start just above or below the old
    // top, then let the platform and the player travel one fixed step.
    struct Lift { unsigned scene,group,frame; float x,z; };
    const Lift lifts[]={{Tower,1,13,13.5f,10.5f},{Tower,1,247,13.5f,10.5f},
                        {AreaLava,2,61,28.5f,31.5f},{AreaLava,3,262,31.5f,5.5f}};
    for (auto s:lifts) {
        testpad::arrival(g,s.scene,0);
        auto& r=g.room();
        r.side=0;
        const auto& m=r.motions[s.group-1];
        g.motionTime=m.offset+s.frame*Tick;
        r.movePlatforms(g.motionTime);
        const Platform* lift=nullptr;
        for (auto& t:r.supports())
            if (t.motion==s.group && t.lo<=s.x && s.x<t.hi && t.depth==s.z &&
                t.solid() && r.supports().exposed(t,s.x)) { lift=&t; break; }
        check(lift!=nullptr,"fixture",s.frame);
        if (!lift) continue;
        float old=lift->y;
        p=Player{};
        g.moveEnvironment(Tick);
        float delta=lift->y-old;
        check(s.scene==AreaLava ? delta>.035f : (s.frame==13 ? delta>0 : delta<0),
              "stroke",s.frame);
        constexpr int directions[]={-1,1};
        for (int dir:directions) {
            p=Player{};
            p.pose(Jump);
            p.grounded=false;
            p.pos=r.point(s.x,old+dir*.008f,s.z);
            p.departure=old+.25f;
            p.vertical=-.022f/Tick+.4725f;
            p.tick(r,{},Tick);
            check(dir<0 ? !p.grounded && p.pos.y<old-.02f :
                  p.grounded && p.motion==s.group && fabsf(p.pos.y-lift->y)<.0001f,
                  "sweep",dir*int(s.frame));
        }
    }

    // Only top-only floors consume Down+A. Check ordinary and non-grabbable
    // faces against an unmodified A jump at the exact same position.
    struct Floor { unsigned scene,side; float x,y,z; };
    const Floor floors[]={{House,1,-16.5f,12,6.5f},{House3D,0,7.5f,10,15.5f},
                          {Kitchen,0,7.25f,10.5f,15.5f}};
    for (auto s:floors) {
        testpad::arrival(g,s.scene,0);
        auto& r=g.room();
        r.side=s.side;
        p=Player{};
        p.pose(Idle);
        p.pos=r.point(s.x,s.y,s.z);
        p.tick(r,{},Tick);
        Player plain=p;
        bool same=true;
        for (int i=0;i<8;i++) {
            plain.tick(r,testpad::decode(i ? 0 : testpad::A,0),Tick);
            p.tick(r,testpad::decode(i ? 0 : testpad::A|testpad::Down,0),Tick);
            same&=plain.grounded==p.grounded && plain.clip==p.clip &&
                  fabsf(plain.pos.y-p.pos.y)<.0001f;
        }
        check(same && !p.grounded && p.pos.y>s.y+.4f,"jump",s.scene);
    }

    // Surveyed joints in world coordinates, independent of solid_caps.inc.
    // The mask selects views where both rows are in front. A double joint
    // at (20,29,20) has its first real landing two rows above the seam.
    // At (16,27,20) both the next joint and two None rows are below
    // the actual cap at 31. Probe those two joints independently.
    struct Joint { unsigned scene,x,y,z,top,views; };
    constexpr Joint joints[]={
        {AreaLavaFork,14,39,15,40,8},{AreaLavaFork,14,42,14,43,12},{AreaLavaFork,15,42,14,43,4},
        {AreaLavaFork,16,27,20,31,9},{AreaLavaFork,16,28,20,31,9},
        {AreaLavaFork,16,39,18,40,1},{AreaLavaFork,16,42,14,43,4},
        {AreaLavaFork,18,42,18,43,3},{AreaLavaFork,20,29,20,31,3},{AreaLavaFork,20,30,20,31,3},
        {AreaLavaSkull,17,21,23,24,9},
        {AreaRails,29,26,32,27,8},{AreaRails,29,26,36,27,8},{AreaRails,32,26,29,27,4},
        {AreaRails,32,26,39,27,1},{AreaRails,36,26,29,27,4},{AreaRails,36,26,39,27,1},
        {AreaRails,39,26,32,27,2},{AreaRails,39,26,36,27,2}
    };
    constexpr float offsets[]={0,1.25f};
    int jointView=0;
    unsigned previous=LocationCount;
    for (auto j:joints) {
        if (previous!=j.scene) testpad::arrival(g,j.scene,0);
        previous=j.scene;
        auto& r=g.room();
        for (unsigned side=0;side<4;++side) {
            if (!(j.views & (1u<<side))) continue;
            r.side=side;
            auto plane=r.supports();
            g.bands.select(plane.data,plane.size);
            Vec3 at={j.x+.5f,float(j.y),j.z+.5f};
            float x=r.across(at),d=r.depth(at);
            int id=jointView++;
            auto lower=plane.nearest(x,at.y-.01f);
            check(lower && lower->depth==d && lower->y==at.y && lower->active() &&
                  !lower->solid() && !plane.supportsFeet(*lower,x,d),"joint-mask",id);
            bool clear=true;
            for (int step=-2;step<=2;++step) {
                for (float offset:offsets) {
                    p=Player{};
                    if (landOn(r,p,x+step*.16f,at.y,d+offset)) clear=false;
                }
            }
            check(clear,"joint-drop",id);
            p=Player{};
            check(landOn(r,p,x,float(j.top),d),"joint-rim",id);
        }
    }

    // MINE_A: between the two pink posts, a solid-looking blue stripe
    // separates TopOnly from None. Holding Up used to catch this joint
    // on the way up even though a normal jump cannot reach its height.
    testpad::arrival(g,AreaMineA,0);
    {
        auto& r=g.room();
        r.side=1;
        auto plane=r.supports();
        g.bands.select(plane.data,plane.size);
        constexpr int upAt[]={0,20,130};
        for (int column=24;column<=26;++column) {
            float x=-column-.5f;
            auto stripe=plane.nearest(x,44.99f);
            check(stripe && stripe->depth==23.5f && stripe->active() && !stripe->solid(),
                  "mine-stripe",column);
            p=Player{};
            check(!landOn(r,p,x,45,23.5f),"mine-drop",column);
            p=Player{};
            check(landOn(r,p,x,48,26.5f),"mine-roof",column);
            for (int up:upAt) {
                p=Player{};
                bool start=landOn(r,p,x,42,25.5f);
                bool rose=false,caught=false;
                unsigned held=0;
                for (int frame=0;frame<130;++frame) {
                    unsigned keys=(frame<22 ? testpad::A : 0) | (frame>=up ? testpad::Up : 0);
                    p.tick(r,testpad::decode(keys,held),Tick);
                    held=keys;
                    rose|=p.pos.y>44;
                    caught|=p.hanging>=0 || (p.grounded && p.pos.y>42);
                }
                check(start && rose && !caught && p.grounded && p.pos.y==42 && !p.background,
                      "mine-jump",column*1000+up);
            }
        }
    }

    // Lower from the metal lip to the right of the lighthouse door.
    // Releasing it must pass through the brick joint one row below.
    constexpr int towerRuns[]={32,35,38,41};
    for (int run:towerRuns) {
        testpad::arrival(g,AreaLighthouseSpin,0);
        auto& r=g.room();
        unsigned held=0;
        bool seam=false;
        auto play=[&](unsigned buttons,int frames) {
            for (int i=0;i<frames;++i) {
                g.tick(testpad::decode(buttons,held));
                held=buttons;
                if (p.grounded && p.pos.y==37 && r.side==2) seam=true;
            }
        };
        play(testpad::R,27); play(testpad::Left,34); play(testpad::R,27);
        play(testpad::Down,18); play(testpad::Down|testpad::A,10);
        play(0,30); play(testpad::Down,36); play(testpad::Left,24);
        play(testpad::Right,42); play(testpad::Left,10); play(testpad::Right,2);
        play(testpad::Down|testpad::A,10); play(testpad::Right,run); play(0,30);
        check(r.side==2 && p.grounded && p.pos.y==38,"tower-lip",run);
        play(testpad::Down|testpad::A,10); play(testpad::Down,36); play(0,45);
        check(!p.grounded && p.hanging>=0 && p.hoistTo.y==38,"tower-hang",run);
        play(testpad::Down,18); play(0,65);
        check(!seam && p.grounded && p.pos.y==33 && !g.falls,"tower-floor",run);
    }
    // Lighthouse interior. Enter from the door, climb onto the books
    // and jump right to the shard without rotating between the shelves.
    constexpr int runUps[]={12,18,21,24};
    for (int run:runUps) {
        testpad::arrival(g,AreaLighthouseHouseA,1);
        auto& r=g.room();
        unsigned previous=0;
        auto play=[&](unsigned keys,int ticks) {
            for (int i=0;i<ticks;++i) {
                g.tick(testpad::decode(keys,previous));
                previous=keys;
            }
        };
        play(testpad::L,27);
        play(testpad::A,26);
        play(testpad::Up,52);
        play(0,20);
        check(r.side==1 && p.grounded && p.pos.y==4 && r.across(p.pos)==-11.5f,
              "lighthouse-books",run);
        play(testpad::Right,run);
        play(testpad::Right|testpad::A,26);
        play(testpad::Right,17);
        play(0,25);
        if (run==12) {
            check(p.hanging<0 && p.pos.y<4 && !g.taken(0),"short-jump",run);
            continue;
        }
        check(p.clip==Corner && p.hanging>=0 && r.platforms[p.hanging].kind==4 &&
              !p.background && r.depth(p.pos)==13.5f && p.hoistTo.y==7 &&
              fabsf(r.across(p.pos)+7+Player::CornerClearance)<.001f,
              "lighthouse-corner",run);
        play(testpad::Up,61);
        check(p.grounded && p.pos.y==7 && r.depth(p.pos)==13.5f,"lighthouse-up",run);
        play(testpad::Right,40);
        play(0,20);
        check(g.taken(0) && r.side==1 && !g.falls,"lighthouse-shard",run);
    }

    // Reference velocities at 17 ms. Ground acceleration, damping and
    // animation playback each have a different dependence on gravity.
    constexpr unsigned levels[]={Village,AreaPyramid};
    for (unsigned level:levels) {
        testpad::arrival(g,level,0);
        auto& r=g.room();
        bool low=level==AreaPyramid;
        p=Player{};
        p.pose(Idle);
        p.pos=r.info.spawn;
        p.tick(r,{},Tick);
        p.grounded=true;
        p.speed=p.runTime=0;
        p.moveHorizontal(1,Tick);
        check(fabsf(p.speed-(low ? .276052f : .59925f))<.0001f,"start",level);
        for (int i=1;i<60;++i) p.moveHorizontal(1,Tick);
        check(fabsf(p.speed-(low ? 3.28008f : 4.99317f))<.0001f,"run",level);
        p.pose(Walk);
        Input step{};
        step.move=1;
        p.animate(r,step,Tick,true,false);
        check(fabsf(p.timer-(low ? .010625f : .017f))<.00001f,"stride",level);
        p.speed=p.runTime=0;
        p.moveHorizontal(0,Tick);
        p.grounded=false;
        for (int i=0;i<50;++i) p.moveHorizontal(1,Tick);
        check(fabsf(p.speed-(low ? 1.48304f : 3.38726f))<.0001f,"air",level);
    }
    p=Player{};
    p.carrying=2;
    p.moveHorizontal(0,Tick);
    p.grounded=false;
    for (int i=0;i<50;++i) p.moveHorizontal(1,Tick);
    check(fabsf(p.speed-2.37108f)<.0001f,"heavy-air",0);
    fprintf(log,"landing checks=%u failed=%u\n",checks,failed);
    return int(failed);
}
