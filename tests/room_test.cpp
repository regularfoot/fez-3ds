#include "room.hpp"
#include "panel.hpp"
#include "collectible.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

using namespace fez;

static void checkCollectible() {
    // Every rounding boundary of the camera-relative pickup vertices,
    // including the two floats on either side and the saturation limits.
    for (int i=-128*512;i<=128*512;++i) {
        float x=i/512.f;
        for (float q:{std::nextafter(x,-200.f),x,std::nextafter(x,200.f)}) {
            auto expected=int16_t(roundf(fmaxf(-127,fminf(127,q))*256));
            assert(shardCoordinate(q)==expected);
        }
    }
    bool bright=false,dim=false;
    unsigned rotating=0;
    for (unsigned i=0;i<800;++i) {
        float s=i*(4*float(M_PI)/5)/800;
        auto bit=GoldPose::at(s,2);
        rotating+=bit.roll!=0;
        bright|=bit.light>.98f;
        dim|=bit.light<.01f;
        if (!bit.roll) assert(bit.yaw==0);
        auto q=CubePose::receiver(2*s);
        auto top=q.rotate({.5f,.5f,-.5f});
        assert(fabsf(top.y-.8660254f)<1e-5f && fabsf(top.x)+fabsf(top.z)<1e-5f);
        for (unsigned j=0;j<8;++j) {
            Vec3 p=q.slot({},j),b=q.approach(1).slot({},j);
            assert(fabsf(p.x-b.x)+fabsf(p.y-b.y)+fabsf(p.z-b.z)<1e-5f);
            assert(fabsf(p.x*p.x+p.y*p.y+p.z*p.z-.1875f)<1e-5f);
            for (unsigned k=0;k<j;++k) {
                Vec3 other=q.slot({},k);
                float x=p.x-other.x,y=p.y-other.y,z=p.z-other.z;
                assert(x*x+y*y+z*z>=.24999f);
            }
        }
    }
    assert(rotating>=99 && rotating<=101 && bright && dim);
}

static void checkTrail() {
    auto distance=[](Vec3 a,Vec3 b) {
        float x=b.x-a.x,y=b.y-a.y,z=b.z-a.z;
        return sqrtf(x*x+y*y+z*z);
    };
    for (unsigned side=0;side<4;++side) {
        ShardFlight f{{0,1,1},Room::unproject(side,1,0,0),0,side};
        Vec3 target{};
        unsigned segments=0;
        for (unsigned tick=0;tick<=177;++tick) {
            f.time=tick*Tick;
            auto old=f;
            target={sinf(f.time)*4,3+f.time,2*cosf(f.time)};
            f.sample(target);
            assert(f.rings>=2 && f.rings<=ShardFlight::Capacity);
            bool added=f.lastStep!=old.lastStep;
            if (added) {
                assert(f.lastStep-old.lastStep>.025f);
                ++segments;
            }
            if (tick) {
                // Changing the destination must not drag old sections
                // along with it. Only the last ring is still in motion.
                unsigned dropped=added && old.rings==ShardFlight::Capacity;
                for (unsigned i=dropped;i<old.rings-1;++i) {
                    assert(!distance(f.trail[i-dropped].at,old.trail[i].at));
                    assert(!distance(f.trail[i-dropped].x,old.trail[i].x));
                    assert(!distance(f.trail[i-dropped].y,old.trail[i].y));
                }
                auto head=f.trail[f.rings-1];
                assert(fabsf(distance({},head.x)-.25f)<.00001f);
                assert(fabsf(distance({},head.y)-.25f)<.00001f);
                assert(fabsf(distance(head.x,head.y)-sqrtf(.125f))<.00001f);
            }
            for (unsigned i=1;i<f.rings;++i)
                assert(f.intensity(i)>=f.intensity(i-1) && f.intensity(i)<=1);
        }
        assert(segments>30 && segments<40);
        assert(f.step()==1 && distance(f.trail[f.rings-1].at,target)<.00001f);
        assert(f.intensity(f.rings-1)==0);
        f.time=1.5f;
        assert(f.step()==.75f);
    }
}

int main(int argc, char** argv) {
    checkCollectible();
    checkTrail();
    assert(argc == 3);
    std::string path=argv[1];
    assert(gomez.load(path.substr(0,path.find_last_of('/')).c_str()));
    FILE* file = std::fopen(argv[1], "rb");
    Room room;
    assert(file && room.read(file));
    assert(std::ftell(file)==room.meshOffset && room.info.walls==4);
    std::fclose(file);
    assert(room.info.platforms && room.info.vertices && room.info.indices);
    assert(room.info.focus.x == 10 && room.info.focus.y == 10 && room.info.focus.z == 12);
    for (unsigned i = 0; i < ClipCount; ++i) assert(room.length(Clip(i)) > 0);

    Player p;
    p.reset(room);
    auto step = [&](int count, Input input = {}) {
        while (count-- > 0) {
            p.tick(room, input, .017f);
            assert(p.frameIndex < room.count(p.clip));
            assert(p.pos.z > 8 && p.pos.z < 16 && p.pos.y >= 7 && p.pos.y <= 12);
        }
    };
    assert(p.clip == Wakeup && p.pos.y == 7.625f && p.pos.z == 14.5f);
    step(60);
    assert(p.clip == Wakeup);
    step(90);
    assert(p.clip == Idle && p.grounded && !p.atDoor(room));
    // The shelf above the bed is one-way. Jump through it, land, then drop back.
    Input held{};
    held.jumpHeld=true;
    step(1, {0, true, false});
    assert(p.grounded && p.windup>0 && p.clip==Jump && p.frameIndex==0);
    step(3,held);
    assert(!p.grounded && p.vertical > 0 && p.clip == Jump);
    step(16,held);
    step(8);
    assert(p.pos.y > 10 && !p.grounded);
    step(35);
    assert(p.grounded && p.pos.y == 10 && p.pos.x == 7.5f);
    step(1, {0, true, true, -1});
    assert(p.clip==Lower && p.hanging>=0);
    step(38);
    assert(p.clip==HangBack && !p.grounded);
    step(1, {0,false,false,-1});
    step(45);
    assert(p.grounded && p.pos.y == room.info.spawn.y && p.pos.x == room.info.spawn.x);
    // The real doorway spans Z = 12..13. Running right moves towards -Z.
    step(25, {1, false, false});
    step(45);
    assert(p.atDoor(room) && p.pos.y == 7 && !p.left);
    step(1, {0, true, false});
    step(18,held);
    step(10);
    assert(!p.atDoor(room) && !p.grounded && p.pos.y > 9.5f);
    step(48);
    assert(p.atDoor(room));
    step(160, {1, false, false});
    assert(!p.atDoor(room) && p.speed == 0 && fabsf(p.pos.z-8-Player::Radius)<.001f);
    step(210, {-1, false, false});
    assert(p.left && p.speed == 0 && fabsf(p.pos.z-16+Player::Radius)<.001f);
    p.reset(room);
    step(1, {.5f, false, false});
    assert(p.clip == Walk);
    step(14, {1, false, false});
    assert(p.clip == Run);
    std::puts("OK: room layout, wakeup, shelf, drop, door, jump, both walls, walk/run");

    Panel panel;
    file = std::fopen(argv[2], "rb");
    assert(file && panel.read(file));
    std::fclose(file);
    for (char32_t ch = U'А'; ch <= U'я'; ++ch) assert(panel.find(ch));
    assert(panel.find(U'Ё') && panel.find(U'ё'));
    for (char32_t ch: U"SELECT") if (ch) assert(panel.find(ch));
    static uint32_t tiled[512*256];
    for (unsigned i=unsigned(Label::ROTATE_INSTRUCTIONS);i<unsigned(Label::None);++i) {
        Bubble size=panel.scroll(tiled,Label(i));
        assert(size.w<=374 && size.h<=90);
        unsigned ink=0;
        for (int y=0;y<96;++y) for (int x=0;x<512;++x) {
            if (!(tiled[Canvas::offset(x,128+y)]&255)) continue;
            ++ink;
            assert(x>=4 && x<size.w-4 && y<size.h-8);
            assert((tiled[Canvas::offset(x,y+4)]&255)==255);
        }
        assert(ink>0);
    }
    Tutorial tip;
    tip.show(Label::ENTER_DOOR);
    tip.tick(.25f);
    assert(fabsf(tip.unroll()-.5f)<.001f && tip.ink()==0);
    tip.tick(.25f);
    assert(tip.unroll()==1 && tip.ink()==1);
    tip.show(Label::ENTER_DOOR);
    assert(!tip.closing);
    tip.hide(Label::ENTER_DOOR);
    tip.tick(.25f);
    assert(tip.shown==Label::ENTER_DOOR && tip.closing && tip.ink()==0);
    tip.tick(.26f);
    assert(tip.shown==Label::None);
    std::puts("OK: upper-screen scrolls, Cyrillic font and button glyphs");
}
