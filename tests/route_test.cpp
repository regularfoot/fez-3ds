#include "room.hpp"
#include "packed.hpp"
#include <vector>
#include <cassert>
#include <cstdio>
#include <cmath>
#include <initializer_list>

using namespace fez;

static Game game;
static Player& p=game.player;
constexpr Input up{0,false,false,1}, tapA{0,true,false,0}, drop{0,true,true,-1};
constexpr Input talk{0,false,false,0,true}, cancel{0,false,false,0,false,true};
constexpr Input right{0,false,false,0,false,false,1}, left{0,false,false,0,false,false,-1};

static void advance(int count, Input input={}) {
    for (int i=0; i<count; ++i) {
        auto phase=game.act;
        float clock=game.elapsed;
        int mill=-1;
        if (game.location==World && (phase==Act::DotSpiral || phase==Act::DotPan || phase==Act::DotTour))
            for (unsigned k=0;k<game.room().bodyCount;++k) {
                const auto& b=game.room().bodies[k];
                if (b.actor==RotatingArt && b.params[2]<0) mill=int(k);
            }
        float angle=mill<0 ? 0 : game.machines.poses[mill].angle.z;
        game.tick(input);
        // Keep the mill and butterflies moving while Dot owns the camera.
        if (game.location==World && game.act==phase &&
            (phase==Act::DotSpiral || phase==Act::DotPan || phase==Act::DotTour)) {
            assert(game.elapsed>clock);
            assert(mill>=0 && game.machines.poses[mill].angle.z<angle);
        }
        assert(p.frameIndex < game.room().count(p.clip));
        assert(std::isfinite(p.pos.x) && std::isfinite(p.pos.y) && std::isfinite(p.pos.z));
        assert(game.fade>=0 && game.fade<=1);
    }
}
static void rising(int total,int climbAt=0,float direction=0) {
    for (int i=0;i<total;++i) {
        Input in{};
        in.jump=!i;
        in.jumpHeld=i<19;
        in.climb=climbAt && i>=climbAt ? 1 : 0;
        in.move=direction;
        advance(1,in);
    }
}

static void through(unsigned target) {
    unsigned before=game.transitions;
    assert(p.atDoor(game.room()));
    advance(1,up);
    for (unsigned i=0;i<60 && game.phase==Approaching;++i) advance(1,up);
    assert(game.phase==Leaving && p.clip==EnterDoor);
    advance(74,up);
    assert(game.phase==Arriving && p.clip==ExitDoor && game.location==target);
    if (game.act==Act::Delivery) {
        assert(target==Village && before==0);
        unsigned n=0;
        while (game.act==Act::Delivery && ++n<1300) advance(1,up);
        assert(n>1100 && n<1300 && game.mailSegment==16 && game.sun.hour>9);
    }
    // Holding up on arrival must not retrigger the same door.
    advance(110,up);
    assert(game.location==target && game.transitions==before+1);
    assert(game.phase==Playing && p.clip==Idle && game.fade==0 && p.atDoor(game.room()));
    assert(game.room().across(p.pos)==(game.room().info.doorLeft+game.room().info.doorRight)*.5f);
    advance(3);
}

static void walk(float x) {
    assert(p.grounded && game.room().outside());
    // Release the direction before the target, allowing for the braking distance.
    for (int n=0; n<350; ++n) {
        float stop=game.room().across(p.pos)+p.speed*Tick*.85f/.15f;
        if (std::fabs(stop-x)<.09f) break;
        advance(1, {stop<x ? 1.f : -1.f});
    }
    advance(45);
    float actual=game.room().across(p.pos);
    if (std::fabs(actual-x)>.16f)
        std::fprintf(stderr,"requested x=%.2f, actual %.2f y=%.2f\n",x,actual,p.pos.y);
    assert(std::fabs(actual-x)<.16f && p.speed==0);
}

// Minimum red values in the original framebuffer at 17 ms fixed steps.
// Keep the peak tick and the crossover between BeamGrow and HatFall.
static void checkRitualFades() {
    auto act=game.act;
    float time=game.actTime;
    auto sample=[](Act phase,int tick,int minimum) {
        game.act=phase;
        game.actTime=Tick*tick;
        float white=game.flash();
        assert(white>=0 && white<=1);
        assert(std::abs(int(white*255)-minimum)<=1);
    };
    sample(Act::BeamGrow,177,0);
    sample(Act::BeamGrow,195,28);
    sample(Act::BeamGrow,203,166);
    sample(Act::BeamGrow,205,237);
    sample(Act::BeamGrow,206,255);
    sample(Act::BeamGrow,207,251);
    sample(Act::BeamGrow,315,39);
    sample(Act::HatFall,0,13);
    sample(Act::HatFall,12,8);
    sample(Act::HatFall,48,1);
    sample(Act::HatFall,56,0);
    const int burst[]={164,98,52,24,8,1,0,0};
    for (int i=0;i<8;++i) sample(Act::Burst,i,burst[i]);
    sample(Act::Shatter,1,254);
    sample(Act::Shatter,12,248);
    sample(Act::Shatter,30,166);
    sample(Act::Shatter,41,34);
    sample(Act::Shatter,43,2);
    sample(Act::Shatter,44,0);
    game.act=act;
    game.actTime=time;
}

static void checkStory() {
    game.reset();
    assert(game.location==Village);
    advance(1,right);
    assert(!game.turning());
    walk(game.story.mail.center().x);
    advance(1,talk);
    assert(game.speech() && game.speech()->group==Letter);
    int page=game.page;
    advance(60,{1.f});
    assert(game.page==page && game.story.mail.inside(p.pos));
    assert(game.letter.visible()==15 && game.letter.opacity()==1 && p.clip==GrabTomb);
    advance(1,tapA);
    assert(game.letter.visible()==159 && game.page==page && !game.mailRead);
    advance(1);
    advance(1,tapA);
    assert(game.letter.closing && game.page==page);
    advance(8);
    assert(game.letter.opacity()>0 && game.letter.opacity()<1);
    advance(7);
    assert(p.clip==LetGoTomb && game.cinematic());
    advance(35);
    assert(game.mailRead && !game.speech() && p.grounded && p.vertical==0);

    // Isolate the automatic meeting. The full route to this trigger is covered
    // by the input-only "story" and "stress" runs in the emulator.
    p.pos=game.story.summit.center();
    p.pos.y=game.story.summit.low.y;
    advance(1);
    assert(game.act==Act::Meeting && game.speech()->group==Elder);
    page=game.page;
    advance(1,tapA);
    advance(1,talk);
    assert(game.act==Act::Meeting && game.page==page);
    while (game.act==Act::Meeting && game.speech()) advance(1,cancel);
    auto wait=[](Act act,float seconds) {
        assert(game.act==act);
        int n=0;
        while (game.act==act && n*Tick<seconds+.2f) { advance(1,right); ++n; }
        assert(game.act!=act && fabsf(n*Tick-seconds)<.04f);
    };
    assert(game.act==Act::Warp && game.speech()->group==Arrival);
    wait(Act::Warp,25);
    assert(game.location==Elders && game.room().info.portals==0 && !game.canRotate());
    wait(Act::Rise,6.5f);
    assert(game.speech()->zu() && game.speech()->group==HexHello);
    while (game.speech()) advance(1,cancel);
    wait(Act::Beam,8.5f);
    wait(Act::Matrix,14);
    assert(game.speech()->group==HexGift && !game.fez);
    advance(1,cancel);
    assert(game.speech()->group==HexEnd && !game.fez);
    while (game.speech()) advance(1,cancel);
    wait(Act::Disappear,2);
    wait(Act::BeamGrow,6);
    advance(600);
    assert(game.zoom()==15 && !game.fez && game.hat().y>p.pos.y+2);
    advance(562);
    assert(game.fez && game.act==Act::Burst && !game.canRotate());
    assert(p.clip==LookUp && p.frameIndex==game.room().count(LookUp)-1);
    assert(fabsf(game.hat().y-p.pos.y-17.5f/16)<.0001f);
    assert(fabsf(game.room().across(game.hat())-game.room().across(p.pos)+2.f/16)<.0001f);
    wait(Act::Burst,3);
    wait(Act::Yay,1);
    advance(180);
    assert(game.act==Act::FirstTurn && game.turns==0 && game.canRotate());
    assert(game.tutorial.scroll==Label::ROTATE_INSTRUCTIONS);
    auto initial=game.angle();
    advance(1,left);
    advance(11);
    assert(game.angle()<initial && game.angle()>initial-1);
    advance(180);
    assert(game.act==Act::FirstTurn && game.turns==1 && game.tutorial.scroll==Label::None);
    assert(!game.ritual.streakCount);
    for (auto tap : {right,left,right}) {
        advance(1,tap);
        advance(30);
    }
    for (int i=0;i<400 && game.act==Act::FirstTurn;++i) advance(1);
    assert(game.act==Act::Shatter && game.turns==4 && !game.canRotate());
    assert(!game.ritual.spinSteps && !game.ritual.spread);
    for (unsigned i=0;i<128;++i) {
        const auto& cube=game.ritual.shards[i];
        const auto& a=cube.axis;
        assert(fabsf(a.x*a.x+a.y*a.y+a.z*a.z-1)<.00001f);
        assert(cube.speed>=0 && cube.speed<float(M_PI/1000));
        if (i<64) {
            assert(cube.origin.x==float(i>>4)-1.5f && cube.origin.y==float((i>>2)&3)-1.5f &&
                   cube.origin.z==float(i&3)-1.5f);
        }
    }
    assert(game.ritual.streakCount>0 && game.ritual.streakCount<=150);
    for (unsigned i=0;i<game.ritual.streakCount;++i) {
        const auto& beam=game.ritual.streaks[i];
        assert(beam.age>0 && beam.length>=2 && beam.length<=128);
        assert(beam.half==.05f || beam.half==.25f);
    }
    using Faults=Ceremony::Faults;
    assert(Faults::countAt(0)==2 && Faults::countAt(3.587f)==2);
    assert(Faults::countAt(7.922f)==5 && Faults::countAt(10)==31);
    assert(Faults::countAt(13)==402 && Faults::countAt(15)==402);
    assert(game.ritual.faults.active==2);
    advance(60);
    assert(!game.ritual.streakCount && game.ritual.faults.active==2);
    advance(720);
    auto frozen=game.ritual.faults;
    assert(frozen.hold && frozen.active>0 && frozen.active<=Faults::Capacity);
    float angle=game.drawAngle();
    advance(60);
    assert(game.ritual.faults.steps==frozen.steps && game.ritual.faults.seed==frozen.seed);
    assert(game.drawAngle()==angle && game.ritual.spinSteps>frozen.steps);
    for (unsigned i=0;i<frozen.active;++i) {
        const auto& b=frozen.blocks[i];
        assert(b.x>=-8 && b.x<=54 && b.y>=-8 && b.y<=30);
        assert(b.width && b.height && b.width<=4 && b.height<=4);
        assert(b.width<=2 || b.height<=2);
        assert(b.u<32 && b.v<32);
    }
    wait(Act::Shatter,15-840*Tick);
    assert(game.ritual.spinSteps>850 && game.ritual.spread>5);
    assert(game.act==Act::Restart);

    advance(1,tapA);
    assert(game.act==Act::Restart);
    for (int i=0;i<1200 && game.flow.screen!=Screen::Fez;++i) {
        assert(!game.flow.menu() && game.flow.screen!=Screen::SaveNotice);
        advance(1);
    }
    assert(game.flow.fake && game.flow.screen==Screen::Fez);
    advance(65);
    advance(1,tapA);
    advance(1100);
    assert(!game.flow.fake && game.flow.screen==Screen::Play);
    assert(game.location==House3D && game.fez && !game.dotDone);
    std::puts("OK: letter, one page per B, warp, ELDERS, Zu, grant, spin threshold, reboot without menu");
}

static void checkTurns() {
    advance(150);
    auto spawn=p.pos;
    unsigned turns=game.turns;
    for (int i=0; i<10; ++i) {
        advance(1,right);
        advance(4);
        advance(1,right);
        advance(50);
        assert(game.room().side==((i&1) ? 1u : 3u));
        assert(p.grounded && p.pos.x==spawn.x && p.pos.y==spawn.y && p.pos.z==spawn.z);
    }
    assert(game.turns==turns+20);
    advance(28,{1});
    advance(18);
    through(World);
    advance(100);
    assert(game.act==Act::DotSpiral && !game.canRotate() && game.camera.y>40);
    for (int i=0;i<1200 && game.act==Act::DotSpiral;++i) advance(1,right);
    assert(game.room().side==0 && !game.turning() && game.speech());
    assert(game.speech()->group==DotIntro);
    advance(1,left);
    assert(!game.turning() && !game.dotDone);
    unsigned pans=0;
    for (int i=0;i<1500 && !game.dotDone;++i) {
        bool moving=game.act==Act::DotPan;
        assert(!game.canRotate());
        advance(1,cancel);
        if (game.act==Act::DotPan && !moving) ++pans;
    }
    assert(pans==3 && game.dotDone);
    advance(1,left);
    assert(game.turning() && game.dotDone && game.speech()==nullptr);
    advance(28);
    assert(game.room().side==3 && !p.atDoor(game.room()));
    walk(39.8f);
    walk(38.5f);
    advance(1,left);
    advance(28);
    assert(game.room().side==2);
    walk(-31.5f);
    advance(73,up);
    assert(p.climbing>=0 && p.pos.y>23);
    auto grip=p.pos;
    int wall=p.climbing;
    advance(1,right);
    advance(28);
    assert(game.room().side==3 && p.climbing==wall && p.clip==ClimbSide);
    assert(grip.x==p.pos.x && grip.y==p.pos.y && grip.z==p.pos.z);
    advance(1,drop);
    assert(p.climbing<0 && p.clip==Jump);
    advance(60);
    assert(p.grounded);
    auto old=p.pos;
    advance(1,cancel);
    assert(p.pos.x==old.x && p.pos.z==old.z);
    game.reset();
    assert(game.location==World && game.fez && p.atDoor(game.room()) && game.dotDone);
    advance(2);
    through(House3D);
    game.resume(true);
    advance(150);
    advance(28,{1});
    advance(24);
    through(World);
    assert(!game.cinematic() && game.dotDone && game.fez);
    through(House3D);
    std::puts("OK: queued turns, Dot control lock, matching axes, rotated climb/release, resume");
}



static void checkCornerAnchor() {
    unsigned cases=0;
    for (unsigned level:{Village,World,Nature}) {
        game.location=level;
        game.reset();
        auto& r=game.room();
        for (unsigned side=0;side<4;++side) {
            auto plane=r.supports(side);
            if (!plane.size) continue;
            const Platform* tile=nullptr;
            for (const auto& t:plane)
                if (t.solid() && t.hi-t.lo>=1 && t.halfDepth()>0) { tile=&t; break; }
            assert(tile);
            for (int edge:{-1,1,0}) for (unsigned flip:{0u,2u}) {
                r.side=side;
                p=Player{};
                float x=edge<0 ? tile->lo : edge>0 ? tile->hi : (tile->lo+tile->hi)*.5f;
                p.hold(r,*tile,x,edge);
                // A straight grip becomes a corner after a quarter turn.
                r.side=(side+flip+(edge ? 0 : 1))&3;
                p.rotateGrip(r);
                assert(p.clip==Corner);
                float lip=r.across(Room::unproject(side,x,tile->y,edge ? tile->depth : tile->front()));
                const Vec3 landing=p.hoistTo;
                auto contact=[&] {
                    auto base=game.hero();
                    auto& frame=r.frame(p.clip,p.frameIndex);
                    // The contact column is 11 in the grab and 8 in the pull.
                    float column=p.clip==Corner ? 11 : 8;
                    float hand=r.across(base)+(p.left ? -1 : 1)*(column-.5f*frame.w)/16;
                    assert(fabsf(hand-lip)<.0001f && fabsf(base.y+9.f/16-tile->y)<.0001f);
                };
                for (int i=0;i<42;++i) {
                    contact();
                    assert(p.ledgeStep(r,{},Tick));
                }
                assert(p.ledgeStep(r,up,Tick) && p.clip==PullCorner);
                unsigned frames=0;
                for (int i=0;p.pulling() && i<80;++i) {
                    contact();
                    frames|=1u<<p.frameIndex;
                    assert(p.ledgeStep(r,{},Tick));
                }
                assert(frames==255 && p.grounded && p.clip==Idle);
                assert(p.pos.x==landing.x && p.pos.y==landing.y && p.pos.z==landing.z);
                ++cases;
            }
        }
    }
    assert(cases>=18);
    std::printf("OK: %u corner grips, both facings, rotated ledges and all eight pull frames\n",cases);
}

static void descend() {
    advance(1,drop);
    if (p.clip==Lower) {
        advance(36);
        assert(p.clip==HangBack);
        advance(1,{0,false,false,-1});
    }
}

int main(int argc, char** argv) {
    assert(argc==2);
    checkRitualFades();
    assert(gomez.load(argv[1]));
    char name[512];
    for (unsigned i=0; i<LocationCount; ++i) {
        std::snprintf(name,sizeof(name),"%s/%s.bin",argv[1],sceneFiles[i]);
        FILE* file=std::fopen(name,"rb");
        Room& room=game.levels[i];
        assert(file && room.read(file));
        assert(std::ftell(file)==room.meshOffset);
        std::vector<Vertex> vertices(room.info.vertices);
        std::vector<uint16_t> indices(room.info.indices+room.info.walls*6);
        assert(packed::mesh(file,room,vertices.data(),indices.data()));
        assert(std::fgetc(file)==EOF && !std::ferror(file));
        std::fclose(file);
    }
    std::snprintf(name,sizeof(name),"%s/story.bin",argv[1]);
    FILE* text=std::fopen(name,"rb");
    assert(text && game.story.read(text));
    std::fclose(text);
    assert(game.linked());
    game.levels[Village].info.targetDoor++;
    assert(!game.linked());
    game.levels[Village].info.targetDoor--;
    game.reset();
    advance(145);
    advance(10,up);
    assert(game.location==House && game.phase==Playing);
    advance(27,{1.f});
    advance(24);
    assert(p.atDoor(game.room()));
    for (int i=0; i<10; ++i) {
        through(Village);
        assert(p.pos.x==18.5f && p.pos.y==20 && p.pos.z==27.5f);
        walk(29.5f);
        assert(!p.atDoor(game.room()) && p.pos.y==20);
        advance(6,up);
        assert(game.phase==Playing);
        advance(1,tapA);
        Input held{};
        held.jumpHeld=true;
        advance(18,held);
        advance(9);
        assert(p.pos.y>22.7f && p.pos.y<22.8f && !p.grounded);
        advance(55);
        assert(p.grounded && p.pos.y==20);
        walk(13.5f);
        walk(18.5f);
        through(House);
        assert(p.pos.z==12.5f && p.pos.y==7);
    }
    assert(game.transitions==20 && game.falls==0);
    std::puts("OK: 10 playable house/village round trips, bidirectional runs, door lock, jumps");
    through(Village);
    rising(83,18);
    assert(p.pos.y==23 && p.grounded);
    descend();
    advance(50);
    assert(p.pos.y==20 && p.grounded);
    // Reach the next floor from the roof, then ascend the actual ladder to Y=28.
    rising(83,18);
    rising(87);
    assert(p.pos.y==24);
    walk(25.94f);
    advance(100,up);
    assert(p.climbing>=0 && p.pos.y>25.f && p.pos.y<27.5f);
    advance(130,up);
    assert(p.grounded && p.pos.y==28);
    walk(20.5f);
    advance(120,up);
    assert(p.climbing>=0 && p.pos.y>30 && p.pos.y<31);
    advance(155,up);
    assert(p.climbing>=0 && p.pos.y==33.25f && p.clip==Climb);
    // Holding up over an unsupported vine end must not release and regrab.
    unsigned grip=p.frameIndex;
    advance(100,up);
    advance(15);
    assert(p.climbing>=0 && p.pos.y==33.25f && p.frameIndex==grip);
    rising(97,16);
    assert(p.grounded && p.pos.y==36 && !game.falls);
    // The short eastern shelf is the intermediate landing, with a run-up
    // from the western roof. The direct four-trile gap exceeds jump height.
    advance(14,{1});
    rising(48,0,1);
    advance(55);
    assert(p.grounded && p.pos.y==37.5f);
    rising(96,20);
    assert(p.grounded && p.pos.y==40);
    walk(20.5f);
    for (float height: {36.f,28.f,25.f,24.f,20.f}) {
        descend();
        advance(80);
        if (p.pos.y!=height || game.falls)
            std::fprintf(stderr,"drop: expect %.1f, at (%g,%g,%g), clip %d, falls %u, level %u\n",
                        height,p.pos.x,p.pos.y,p.pos.z,p.clip,game.falls,game.location);
        assert(p.grounded && p.pos.y==height && !game.falls);
    }
    walk(18.5f);
    through(House);
    std::puts("OK: roof, ladder, vine grip, jump to upper roof, hoist, drop and walk back home");
    through(Village);
    rising(91,16);
    rising(87);
    advance(32);
    assert(p.grounded && p.pos.y==24);
    game.reset();
    advance(132,{-1.f});
    advance(75);
    assert(game.falls>0 && game.location==Village);
    std::puts("OK: ledge pull-up and recovery from falling off the island");
    checkStory();
    checkTurns();
    checkCornerAnchor();
}
