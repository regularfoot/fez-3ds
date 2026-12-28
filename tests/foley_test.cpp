#include "world_fixture.hpp"
#include "audio.hpp"
#include "input_tape.hpp"
#include "pad.hpp"

namespace {
using namespace fez;
using namespace fez::audio;
using S=Sound;
Mixer mixer;
Listener listener;
unsigned heard[Effects]{};

Mix listen(unsigned ticks=1) {
    Mix msg{};
    listener.update(msg,g,mixer,0,ticks*Tick);
    for (unsigned i=0;i<msg.count;++i) {
        auto id=unsigned(msg.events[i].sound);
        if (id<Effects) ++heard[id];
    }
    return msg;
}

unsigned count(S id) { return heard[unsigned(id)]; }

// Replay the same button tape under every production FrameClock stride.
// Compare the order as well as the number of short, transient sounds.
void replay(const char* path) {
    static probe::InputTape tape;
    assert(tape.open(path));
    g.replayEpoch=604800;
    g.reset();
    g.flow.boot(nullptr);
    struct Sequence {
        Listener ear{};
        Mix packet{};
        unsigned count=0,hash=0;
    } clocks[6]{};
    unsigned previous=0;
    for (unsigned f=0;f<tape.total;++f) {
        auto step=tape[f];
        assert(!tape.failed);
        g.replayEpoch+=step.slept();
        g.tick(testpad::decode(step.buttons(),previous));
        previous=step.buttons();
        for (unsigned stride=1;stride<=6;++stride) {
            auto& c=clocks[stride-1];
            bool more=(f+1)%stride!=0 && f+1<tape.total;
            Mix m{};
            c.ear.update(m,g,mixer,0,1.f/60,more);
            assert(!c.packet.enqueue(m));
            if (more) continue;
            for (unsigned i=0;i<c.packet.count;++i) {
                ++c.count;
                c.hash=c.hash*16777619u+unsigned(c.packet.events[i].sound);
            }
            assert(c.count==clocks[0].count && c.hash==clocks[0].hash);
            c.packet.count=0;
            c.packet.quietVoice=false;
        }
    }
    assert(clocks[0].count>0);
    std::printf("OK: %u ticks, %u ordered events, identical at strides 1-6\n",tape.total,clocks[0].count);
    tape.close();
}

void reset() {
    g.player={};
    g.player.grounded=true;
    g.player.pose(Idle);
    g.effect=Reward::None;
    listener={};
    listen();
    for (auto& n:heard) n=0;
}

void contacts(unsigned step) {
    auto& p=g.player;
    auto& r=g.room();
    auto animate=[&](Clip clip,unsigned loops) {
        p.pose(clip);
        for (unsigned t=0;t*Tick<r.length(clip)*loops;t+=step) {
            p.timer=fmodf(t*Tick,r.length(clip));
            p.frameIndex=r.atTime(clip,p.timer);
            listen(step);
        }
    };
    for (auto clip:{Walk,Run,CarryWalk,CarryHeavyWalk}) {
        reset();
        p.surface=1;
        animate(clip,3);
        assert(count(S::WalkLeft)==3 && count(S::WalkRight)==3);
        for (unsigned i=0;i<6;++i) assert(count(S(unsigned(S::Metal1)+i))==1);
        assert(!count(S::Stone1));
    }
    for (auto clip:{Hoist,PullFront,PullCorner,OverLadder}) {
        reset();
        p.grounded=false;
        animate(clip,1);
        p.grounded=true;
        p.pose(Idle);
        listen(step);
        S pull=clip==PullCorner ? S::ClimbCorner : clip==OverLadder ? S::ClimbOverLadder : S::Hoist;
        assert(count(pull)==1 && count(S::LedgeLand)==1 && !count(S::Land));
    }
    for (auto clip:{Lower,LowerCorner,HangFront,HangBack,Corner}) {
        reset();
        p.grounded=false;
        p.hanging=0;
        animate(clip,1);
        listen(step);
        assert(count(S::Grab)==1);
        assert(count(S::LowerLedge)==unsigned(clip==Lower || clip==LowerCorner));
        p.detach({},false);
        listen(step);
        assert(count(S::Drop)==1);
    }
    reset();
    for (auto clip:{FrontToCorner,BackToCorner,CornerToBack}) animate(clip,1);
    animate(ShimmyFront,1);
    animate(ShimmyBack,1);
    assert(count(S::LedgeCorner)==3 && count(S::Shimmy)==2);
    reset();
    p.grounded=false;
    p.pose(Swim);
    for (unsigned t=step-1;t<120;t+=step) {
        p.stroke=.5f-(t%30)*Tick;
        listen(step);
        listen(0);
    }
    assert(count(S::SwimStroke)==4 && count(S::Splash)==1);
    reset();
    g.effect=Reward::OpeningDoor;
    g.portal=0;
    p.pose(UnlockDoor);
    for (unsigned cel:{0,6,8,8,9}) { p.frameIndex=cel; listen(step); }
    assert(count(S::Unlock)+count(S::OpenDoor)==1);
    g.effect=Reward::None;
}

void climbing() {
    auto& p=g.player;
    for (bool vine:{false,true}) {
        reset();
        auto& strip=g.room().climbs[0];
        auto saved=strip.actor;
        strip.actor=vine ? 15 : 0;
        p.grounded=false;
        p.climbing=0;
        p.pose(Climb);
        p.pos.y=10;
        listen();
        S sound=vine ? S::Vine : S::Ladder;
        assert(count(vine ? S::GrabVine : S::GrabLadder)==1 && !count(sound));
        for (unsigned i:{1,1,2,3,4,5,0}) { p.pos.y+=.1f; p.frameIndex=i; listen(); }
        assert(count(sound)==2);
        if (vine) {
            p.pose(AcrossFront);
            for (unsigned i:{0,0,1,2,3,4,5,0}) { p.frameIndex=i; listen(); }
        } else {
            for (unsigned i:{5,4,3,2,1,0}) { p.pos.y-=.1f; p.frameIndex=i; listen(); }
        }
        assert(count(sound)==4);
        p.detach({},false);
        listen();
        assert(count(vine ? S::DropVine : S::DropLadder)==1 && !count(S::Drop));
        strip.actor=saved;
    }
}

void pickups() {
    for (bool light:{false,true}) for (bool toss:{false,true}) {
        g.newGame();
        begin(light ? Waterfall : AreaZuSwitch);
        auto& r=g.room();
        auto& a=g.machines;
        if (light) {
            unsigned i=0;
            while (i<r.bodyCount && r.bodies[i].actor!=Bomb) ++i;
            assert(i<r.bodyCount);
            auto at=r.bodies[i].pos;
            g.player.pos=r.point(r.across(at)-1,at.y-.5f,r.depth(at));
        } else {
            g.player.pos={17.5f,8,23.5f};
            g.player.left=true;
        }
        listen();
        for (auto& n:heard) n=0;
        Input x{};
        x.interact=true;
        g.tick(x);
        listen();
        for (int i=0;i<100 && a.hand.phase!=Handling::Holding;++i) { g.tick({}); listen(); }
        assert(a.hand.phase==Handling::Holding && count(light ? S::LiftLightPickup : S::LiftHeavyPickup)==1);
        unsigned slot=a.hand.index;
        if (!light) {
            // The crate starts behind a wall in this view.
            for (int j=0;j<3;++j) { g.tick({}); listen(); }
            Input turn{};
            turn.turn=1;
            g.tick(turn);
            listen();
            for (int j=0;j<60 && g.turning();++j) { g.tick({}); listen(); }
        }
        if (toss) x.move=light ? 1 : -1;
        g.tick(x);
        listen();
        S sound=toss ? (light ? S::ThrowLightPickup : S::ThrowHeavyPickup) :
                       (light ? S::DropLightPickup : S::DropHeavyPickup);
        for (int i=0;i<90;++i) { g.tick({}); listen(); }
        assert(!g.player.carrying && count(sound)==1);
        if (!light && !toss) {
            auto& box=a.poses[slot];
            assert(box.grounded);
            auto at=box.center(r.bodies[slot]);
            for (float speed:{-1.f,-4.f,-13.f}) {
                box.place(r.bodies[slot],at);
                box.grounded=false;
                box.velocity={0,speed,0};
                auto hits=count(S::FloorHit);
                g.moveBlock(slot,Tick,-1);
                Mix msg=listen();
                assert(box.grounded);
                for (unsigned j=0;j<msg.count;++j) if (msg.events[j].sound==S::FloorHit) {
                    auto& hit=msg.events[j];
                    assert(hit.pitch<0 && hit.level>0);
                    mixer.lanes[0].end=0;
                    mixer.play(hit);
                    assert(mixer.lanes[0].sound==unsigned(S::FloorHit));
                    assert(mixer.lanes[0].rate<65536);
                }
                for (int j=0;j<8;++j) { g.moveBlock(slot,Tick,-1); listen(); }
                assert(count(S::FloorHit)==hits+unsigned(speed< -1));
            }
        }
    }
    std::puts("OK: light/heavy pickup, place, throw, contact threshold and no repeat on settled box");
}

void liquids() {
    auto volume=[](const Mix& msg,S sound) { return msg.stems[unsigned(sound)-Effects]; };
    unsigned wet=0,drains=0,streams=0;
    for (unsigned id=0;id<LocationCount;++id) {
        begin(id);
        const auto& r=g.room();
        auto msg=listen();
        if (r.info.liquid==Sewer) {
            assert(volume(msg,S::SewageBubbling)>0);
            ++drains;
        } else assert(!volume(msg,S::SewageBubbling));
        if (r.info.liquid!=Dry) ++wet;
        if (volume(msg,S::SewageFall)>0) {
            ++streams;
            assert(r.info.liquid!=Dry);
        }
    }
    assert(drains==11 && wet>drains && streams);
    for (auto scene:{AreaSewerHub,AreaWaterWheel,Lighthouse}) {
        begin(scene);
        auto& r=g.room();
        float initial=r.water;
        assert(!volume(listen(),S::SewageLevel));
        g.execute({0,0,3,0,0,1,initial-.25f,0});
        g.mechanismStep({},Tick);
        assert(r.water<initial && g.machines.waterSpeed>0);
        auto msg=listen();
        assert((volume(msg,S::SewageLevel)>0)==(scene!=Lighthouse));
        msg.volumes(0,1);
        assert(!volume(msg,S::SewageLevel) && !volume(msg,S::SewageBubbling) && !volume(msg,S::SewageFall));
        for (int i=0;i<30;++i) g.mechanismStep({},Tick);
        assert(!g.machines.waterSpeed && !volume(listen(),S::SewageLevel));
    }
    begin(AreaSewerHub);
    auto& r=g.room();
    assert(volume(listen(120),S::SewageFall)>0);
    float initial=r.water;
    r.water=initial+200;
    assert(!volume(listen(),S::SewageFall));
    r.water=initial;
    g.flow.paused=true;
    auto msg=listen();
    assert(!volume(msg,S::SewageBubbling) && !volume(msg,S::SewageFall));
    g.flow.paused=false;
    std::printf("OK: %u wet rooms, %u sewer ambiences, %u rooms with flowing outlets, water motor and mute\n",
                wet,drains,streams);
}

void fall() {
    reset();
    auto& p=g.player;
    p.grounded=false;
    p.pose(Jump);
    p.vertical=-.2f/Tick;
    assert(listen().fall==128 && !count(S::Drop));
    p.vertical=-.4f/Tick;
    auto msg=listen();
    assert(msg.fall==1024);
    msg.volumes(.5f,0);
    Mix pending{};
    assert(!pending.enqueue(msg) && pending.fall==256);
    int16_t pcm[BufferFrames*2];
    auto& wind=mixer.lanes[Voices+mixer.samples-Effects];
    for (int i=0;i<12;++i) mixer.render(pending,pcm,BufferFrames);
    assert(wind.left>0 && wind.pos>0);
    p.grounded=true;
    p.vertical=0;
    p.surface=3;
    assert(!listen().fall && count(S::Land)==1 && count(S::Wood1)==1);
    p.pose(Walk);
    p.frameIndex=1;
    listen();
    assert(count(S::WalkRight)==1 && !count(S::WalkLeft));
    pending.enqueue({});
    for (int i=0;i<8;++i) mixer.render(pending,pcm,BufferFrames);
    assert(!wind.left && !wind.pos && !mixer.errors);
}
}

static void destinationAudio() {
    g.newGame();
    begin(PivotWater);
    assert(!transitionPlan(g));
    unsigned door=0;
    while (door<g.room().info.portals && g.room().doors[door].target!=IndustrialHub) ++door;
    assert(door<g.room().info.portals);
    g.beginDoor(door);
    assert(transitionPlan(g)==2*IndustrialHub+2);
    g.progress.visit(IndustrialHub);
    assert(transitionPlan(g)==2*IndustrialHub+1);
    g.crypt.from=0;
    assert(!transitionPlan(g));
    g.crypt.from=-1;
    g.phase=Playing;
    g.pipe.phase=PipeRide::Intake;
    g.pipe.target=WaterTower;
    assert(transitionPlan(g)==2*WaterTower+2);
    g.pipe={};
    g.warp.travelling=g.warp.major=true;
    g.warp.destination=IndustrialHub;
    assert(transitionPlan(g)==2*IndustrialHub+1);
    g.warp={};
}

int main(int argc,char** argv) {
    assert(argc==2 || argc==3);
    load(argv[1]);
    assert(mixer.open((std::string(argv[1])+"/audio.bin").c_str()));
    if (argc==3) replay(argv[2]);
    destinationAudio();
    g.newGame();
    begin(World);
    assert(g.room().info.platforms && g.room().info.portals && !g.cinematic());
    for (unsigned i=1;i<=4;++i) contacts(i);
    if (!g.room().info.climbs) {
        assert(g.room().climbs.allocate(1));
        g.room().info.climbs=1;
        g.room().climbs[0]={};
    }
    climbing();
    fall();
    pickups();
    liquids();
    mixer.close();
    std::puts("OK: 1-4 ticks per mix, materials, carrying, pulls, drops, climbing, strokes, doors, falling and landing");
}
