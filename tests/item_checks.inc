// Item interaction probes run on the host and through the Old 3DS lab.
#include "approach.hpp"

static int itemChecks(Game& g,FILE* log) {
    using namespace testpad;
    auto& p=g.player;
    auto& a=g.machines;
    auto& h=a.hand;
    unsigned checks=0,failed=0;
    auto check=[&](bool ok,const char* name,int variant) {
        ++checks;
        if (ok) return;
        ++failed;
        fprintf(log,"FAIL items %s variant=%d clip=%d frame=%u hand=%d\n",
                name,variant,int(p.clip),p.frameIndex,int(h.phase));
    };
    auto prepare=[&](unsigned level,int dir) {
        arrival(g,level,0);
        auto& r=g.room();
        unsigned actor=level==Village ? Vase : level==Waterfall ? Bomb : Box;
        for (unsigned j=0;j<r.bodyCount;++j) {
            const auto& b=r.bodies[j];
            if (b.actor!=actor) continue;
            p.pos=r.point(r.across(b.pos)-dir*(Player::Radius+.5f),b.pos.y-.5f,r.depth(b.pos));
            p.left=dir<0;
            return int(j);
        }
        return -1;
    };
    auto lift=[&](unsigned level,int dir) {
        int i=prepare(level,dir);
        if (i<0) return -1;
        g.tick(decode(X,0));
        Clip clip=level==AreaZuSwitch ? LiftHeavy : Lift;
        unsigned frames=0;
        for (int j=0;j<110 && h.phase==Handling::Lifting;++j) {
            if (p.clip==clip && p.frameIndex<32) frames|=1u<<p.frameIndex;
            g.tick({});
        }
        if (h.phase!=Handling::Holding || h.index!=i || !a.poses[i].disabled ||
            frames!=(1u<<g.room().count(clip))-1) return -1;
        if (level==AreaZuSwitch) {
            g.tick(decode(R,0));
            for (int j=0;j<40 && g.turning();++j) g.tick({});
        }
        return i;
    };
    constexpr unsigned levels[]={Village,AreaZuSwitch};
    constexpr int directions[]={-1,1};
    for (unsigned level:levels) {
        bool heavy=level==AreaZuSwitch;
        int dir=heavy ? -1 : 1;
        int i=lift(level,dir);
        check(i>=0,"lift-frames",level);
        if (i<0) continue;
        auto& r=g.room();
        const auto& b=r.bodies[i];
        auto& m=a.poses[i];
        unsigned air=0,land=0;
        bool started=false,valid=true;
        Clip jump=heavy ? CarryHeavyJump : CarryJump;
        for (int j=0;j<80;++j) {
            g.tick(decode(j<15 ? A : 0,j ? A : 0));
            if (!p.grounded) {
                if (!started) valid&=p.frameIndex==1;
                started=true;
                valid&=p.clip==jump && p.frameIndex<(heavy ? 7u : 6u);
                if (p.vertical>0) valid&=p.frameIndex<4;
                if (p.vertical<0 && p.frameIndex<8) air|=1u<<p.frameIndex;
            } else if (started && p.clip==jump && p.frameIndex<8) land|=1u<<p.frameIndex;
            valid&=h.index==i && m.disabled && h.phase==Handling::Holding;
        }
        check(valid && air==(heavy ? 0x70u : 0x30u),"jump-flight",level);
        check(land==(heavy ? 0x80u : 0xc0u) && p.clip==(heavy ? CarryHeavy : Carry),"landing",level);
        for (int j=0;j<(heavy ? 3 : 5);++j) g.tick(decode(heavy ? Left : Right,0));
        check(p.clip==(heavy ? CarryHeavyWalk : CarryWalk) && p.frameIndex==1,"walk-rate",level);
        auto drop=decode(Down|X|(heavy ? Left : Right),0);
        g.tick(drop);
        bool placing=h.phase==Handling::Placing && p.speed==0;
        for (int j=0;j<80 && h.phase==Handling::Placing;++j) g.tick({});
        check(p.clip==(heavy ? Grab : Idle),"place-pose",level);
        float x=r.across(m.center(b));
        for (int j=0;j<8;++j) g.tick({});
        check(placing && m.grounded && !m.disabled && fabsf(r.across(m.center(b))-x)<.001f,
              "place-from-walk",level);
        for (int facing:directions) {
            int index=lift(level,dir);
            check(index==i,"throw-setup",facing*int(level));
            if (index!=i) continue;
            // Reverse direction and press X in the very same sample.
            p.left=facing>0;
            float takeoff=r.across(p.pos);
            p.speed=facing*1.25f;
            g.tick(decode(X|(facing<0 ? Left : Right),0));
            bool pose=p.left==(facing<0);
            unsigned frames=0;
            for (int j=0;j<80 && h.phase==Handling::Tossing && !h.released;++j) {
                unsigned k=p.frameIndex;
                if (k>=(heavy ? 4u : 2u)) { pose=false; break; }
                constexpr int dx[]={1,1,2,7,0,2},dy[]={18,17,17,21,18,21};
                int n=k+(heavy ? 0 : 4);
                Vec3 q=m.center(r.bodies[i]);
                pose&=m.disabled && p.clip==(heavy ? ThrowHeavy : Throw) &&
                      fabsf((r.across(q)-r.across(p.pos))*facing-dx[n]/16.f)<.001f &&
                      fabsf(q.y-p.pos.y-dy[n]/16.f)<.001f;
                frames|=1u<<k;
                g.tick({});
            }
            check(pose && frames==(heavy ? 15u : 3u),"throw-offsets",facing*int(level));
            check(heavy ? r.across(p.pos)==takeoff : (r.across(p.pos)-takeoff)*facing>.03f,
                  "throw-momentum",facing*int(level));
            check(h.released && !p.carrying && !m.disabled && p.frameIndex==(heavy ? 4u : 2u) &&
                  (!heavy || p.speed==0) && fabsf(m.velocity.y-.08f/Tick)<.001f &&
                  fabsf(r.across(m.velocity)-(.5f*p.speed+facing*.08f/Tick))<.001f,
                  "throw-impulse",facing*int(level));
        }
    }
    for (unsigned level:levels) {
        bool heavy=level==AreaZuSwitch;
        int i=lift(level,heavy ? -1 : 1);
        check(i>=0,"hold-jump-setup",level);
        if (i<0) continue;
        for (int j=0;j<20;++j) g.tick(decode(A,j ? A : 0));
        auto unpowered=p;
        unpowered.tick(g.room(),{},Tick);
        g.tick(decode(A,A));
        check(!p.grounded && p.vertical>unpowered.vertical+.2f,"hold-jump",level);
        for (int j=0;j<100 && !p.grounded;++j) g.tick({});
        check(p.grounded && h.phase==Handling::Holding,"hold-land",level);
    }
    // A ground throw uses all four heavy wind-up cels. Jump throws
    // must release the box near the apex, before Gomez lands.
    for (int dir:directions) {
        int i=lift(AreaZuSwitch,-1);
        check(i>=0,"jump-throw-setup",dir);
        if (i<0) continue;
        for (int j=0;j<24;++j) g.tick(decode(A,j ? A : 0));
        check(p.clip==CarryHeavyJump && !p.grounded,"jump-throw-rise",dir);
        g.tick(decode(X|(dir<0 ? Left : Right),A));
        check(p.clip==ThrowHeavy && p.frameIndex==3 && !h.released,"jump-throw-start",dir);
        for (int j=0;j<4 && !h.released;++j) g.tick({});
        auto& m=a.poses[i];
        check(h.released && !p.grounded && !p.carrying && !m.disabled &&
              p.frameIndex==4 && dir*g.room().across(m.velocity)>0 &&
              m.velocity.y>0,"jump-throw-release",dir);
    }
    int vase=lift(Village,1);
    check(vase>=0,"stick-setup",0);
    if (vase>=0) {
        Input action=decode(X,0);
        action.move=.5f;
        g.tick(action);
        check(h.phase==Handling::Holding && p.carrying,"stick-dead-zone",0);
        g.tick({});
        action.move=.51f;
        g.tick(action);
        check(h.phase==Handling::Tossing,"stick-throw",0);
    }
    // A real approach from the side can put the crate behind Gomez.
    int sideBox=prepare(AreaZuSwitch,-1);
    if (sideBox>=0) {
        auto& r=g.room();
        const auto& b=r.bodies[sideBox];
        r.side=1;
        p.pos=r.point(r.across(b.pos)+.8125f,b.pos.y-.5f,r.depth(b.pos));
        for (int j=0;j<6;++j) g.tick({});
        float z=r.depth(p.pos);
        g.tick(decode(X,0));
        bool aligned=h.phase==Handling::Lifting && fabsf(z-r.depth(b.pos))>1;
        for (int j=0;j<110 && h.phase==Handling::Lifting;++j) {
            aligned&=fabsf(r.depth(p.pos)-z)<.001f && fabsf(r.depth(a.poses[sideBox].center(b))-z)<.001f;
            g.tick({});
        }
        check(aligned && h.phase==Handling::Holding,"lift-depth",1);
    } else check(false,"lift-depth",1);
    int box=lift(AreaZuSwitch,-1);
    check(box>=0,"grip-setup",0);
    if (box>=0) {
        g.tick(decode(X,0));
        for (int j=0;j<90 && h.phase==Handling::Placing;++j) g.tick({});
        for (int j=0;j<16;++j) g.tick({});
        check(p.clip==Grab && !p.carrying && h.phase==Handling::None,"resting-grip",0);
        g.tick(decode(Right,0));
        check(p.clip!=Grab && h.phase==Handling::None,"let-go",0);
    }
    int bomb=lift(Waterfall,1);
    check(bomb>=0,"bomb",0);
    if (bomb>=0) {
        auto& m=a.poses[bomb];
        g.tick(decode(X,0));
        for (int j=0;j<80 && h.phase==Handling::Placing;++j) g.tick({});
        for (int j=0;j<8;++j) g.tick({});
        float before=m.fuse;
        g.tick(decode(X,0));
        check(before>1 && h.phase==Handling::Lifting && h.index==bomb && m.fuse>=before,
              "relift-fuse",0);
    }
    // Substitute a static trile in the village projection. Preserve the
    // sorted X column and restore it even when the carry changes the sort.
    enum Scene { LiftCeiling, WallRight, WallLeft, Overhang, LowJump, TossWall, NoRetreat };
    for (int mode=LiftCeiling;mode<=NoRetreat;++mode) {
        int i=mode==LiftCeiling ? prepare(Village,1) : lift(Village,1);
        check(i>=0,"wall-setup",mode);
        if (i<0) continue;
        auto& r=g.room();
        auto& m=a.poses[i];
        const auto& b=r.bodies[i];
        float x=r.across(b.pos),y=b.pos.y-.5f,z=r.depth(b.pos);
        auto tile=[&](bool restore) -> Platform* {
            for (const auto& t:r.supports().contacts(x-.5f,x-.5f))
                if (t.lo==x-.5f && !t.shape() && !t.motion &&
                    (restore ? t.depth==z+4 && t.y>y : t.y<y-5))
                    return r.platforms.data+(&t-r.platforms.data);
            return nullptr;
        };
        auto* wall=tile(false);
        check(wall!=nullptr,"wall-trile",mode);
        if (!wall) continue;
        Platform original=*wall;
        int dir=mode==WallLeft ? -1 : 1;
        int top=mode==LowJump ? 3 : mode==WallRight || mode==WallLeft ? 1 : 2;
        *wall={x-.5f,x+.5f,y+top,z+4,0,0,0,16,y+top,32,0};
        g.bands.base=nullptr;
        if (mode==LiftCeiling) {
            g.tick(decode(X,0));
            check(!p.carrying && !m.disabled && h.phase!=Handling::Lifting,"lift-headroom",0);
        } else if (mode<=WallLeft) {
            p.left=dir<0;
            p.pos=r.point(x-dir*.875f,y,z);
            g.tick(decode(X,0));
            bool started=h.phase==Handling::Placing;
            for (int j=0;j<60 && h.phase==Handling::Placing;++j) g.tick({});
            check(started && !p.carrying && !m.disabled && fabsf(r.across(m.center(b))-x+dir)<.001f &&
                  fabsf(r.across(p.pos)-x+dir*1.8125f)<.001f,"place-wall",dir);
        } else if (mode==Overhang) {
            p.pos=r.point(x-1.25f,y,z);
            for (int j=0;j<20;++j) g.tick(decode(Right,0));
            check(fabsf(r.across(p.pos)-x+.875f)<.001f && p.speed==0,"carry-overhang",0);
        } else if (mode==LowJump) {
            p.pos=r.point(x,y,z);
            float peak=0;
            for (int j=0;j<25;++j) {
                g.tick(decode(A,j ? A : 0));
                peak=fmaxf(peak,p.pos.y-y);
            }
            check(peak>0 && peak<=.063f,"carry-ceiling",0);
        } else if (mode==TossWall) {
            p.pos=r.point(x-.875f,y,z);
            g.tick(decode(X|Right,0));
            bool clear=true;
            for (int j=0;j<20;++j) {
                clear&=r.across(m.center(b))<=x-.999f;
                g.tick({});
            }
            check(clear && h.released,"throw-wall",0);
        } else {
            // Reserve the entire retreat with a second tile.
            wall->height=32;
            Platform* rear=nullptr;
            for (const auto& t:r.supports().contacts(x-2.5f,x-2.5f))
                if (t.lo==x-2.5f && !t.shape() && !t.motion && t.y<y-5)
                    rear=r.platforms.data+(&t-r.platforms.data);
            check(rear!=nullptr,"rear-trile",0);
            if (rear) {
                Platform saved=*rear;
                *rear={x-2.5f,x-1.5f,y+1,z+4,0,0,0,16,y+1,32,0};
                p.pos=r.point(x-.875f,y,z);
                g.tick(decode(X,0));
                check(h.phase==Handling::Holding && m.disabled && fabsf(r.across(p.pos)-x+.875f)<.001f,
                      "boxed-in",0);
                for (const auto& t:r.supports().contacts(x-2.5f,x-2.5f))
                    if (t.lo==x-2.5f && t.depth==z+4 && t.y==y+1)
                        r.platforms.data[&t-r.platforms.data]=saved;
            }
        }
        auto* changed=tile(true);
        check(changed!=nullptr,"restore",mode);
        if (changed) *changed=original;
        g.bands.base=nullptr;
    }
    fprintf(log,"items checks=%u failed=%u\n",checks,failed);
    return int(failed);
}
