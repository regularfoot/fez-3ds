#include "frame_budget.hpp"
#include "visibility.hpp"
#include <cassert>
#include <initializer_list>
#include <cstdio>

int main() {
    using namespace fez;
    for (uint32_t start : {0u,42u,0xffffffffu}) {
        uint32_t top=start;
        unsigned events=0;
        waitForTopRefresh([&]{return top;},[&]{
            ++events;
            assert(events<=3);
            // Two unrelated GPU events, then a top refresh without a bottom one.
            if (events==3) ++top;
        });
        assert(events==3 && top==start+1);
    }
    FrameClock clock;
    assert(!clock.needsSecondBlank(1));
    clock.sync(0xffffffffu);
    assert(clock.needsSecondBlank(0));
    assert(!clock.needsSecondBlank(1) && !clock.needsSecondBlank(2));
    clock.sync(1);
    assert(clock.steps==2);
    clock.sync(0xfffffff0);
    for (unsigned i=1;i<=3600;++i) {
        clock.sync(0xfffffff0u+i);
        assert(clock.steps==1);
    }
    clock.sync(clock.previous+3);
    assert(clock.steps==3);
    clock.sync(clock.previous+120);
    assert(clock.steps==6);
    clock.sync(clock.previous+1);
    assert(clock.steps==1);

    SampleBudget aa;
    unsigned scene=4;
    assert(aa.update(scene,40,40)==4);
    for (int j=0;j<20;++j) assert(aa.update(scene,18,1)==4);
    for (int j=0;j<2;++j) assert(aa.update(scene,5,16)==4);
    for (int j=0;j<5;++j) assert(aa.update(scene,4,8)==4);
    for (int j=0;j<3;++j) aa.update(scene,4,15);
    assert(aa.level==2);
    for (int j=0;j<3;++j) aa.update(scene,4,15);
    assert(aa.level==1);
    for (int j=0;j<260;++j) assert(aa.update(scene,3,4)==1);
    for (int j=0;j<12;++j) aa.update(scene,3,4);
    assert(aa.level==2);
    for (int j=0;j<180;++j) assert(aa.update(scene,5,7)==2);
    assert(aa.update(scene+1,5,7)==4);

    // Enter at each supported quality and under both slider settings.
    // Repeated visits retain their separate budgets. A different scene
    // or a slider change must discard both histories.
    for (unsigned stereo=0;stereo<2;++stereo) {
        unsigned key=scene*2+stereo;
        for (unsigned level : {4u,2u,1u}) {
            ViewBudget views;
            assert(views.update(key,false,0,0)==4);
            while (views.normal.level>level) views.update(key,false,8,12);
            for (int i=0;i<2;++i) assert(views.update(key,false,8,12)==level);
            for (int turn=0;turn<3;++turn) {
                assert(views.update(key,true,8,12)==(turn ? 1u : 4u));
                for (int i=0;i<90;++i) views.update(key,true,12,25);
                assert(views.glasses.level==1 && views.normal.level==level);
                assert(views.update(key,false,20,30)==level);
                for (int i=0;i<10;++i) assert(views.update(key,false,2,4)==level);
            }
            assert(views.update(key^1,true,25,20)==4);
            assert(views.update(key^1,false,25,20)==4);
            for (int i=0;i<12;++i) views.update(key^1,false,8,12);
            assert(views.normal.level==1);
            views.reset();
            assert(views.update(key^1,false,8,12)==4);
        }
    }

    // Measured Old 3DS return at the village mailbox, without SD reads.
    // The usual 15.9 ms target would demote the right/left pair at 271.
    // Only the last two transfers actually exceed an LCD interval.
    {
        ViewBudget v;
        v.update(scene,false,0,0);
        for (int i=0;i<3;++i) v.update(scene,false,10,12);
        for (int i=0;i<20;++i) assert(v.update(scene,false,7.6f,7.4f)==2);
        for (int i=0;i<90;++i) v.update(scene,true,20,19);
        assert(v.update(scene,false,27,17)==2);
        const unsigned observed[][2]={{8232,7766},{8081,7482},{8601,7447},{8984,7896},{9164,7833}};
        for (auto& frame:observed)
            assert(v.update(scene,false,frame[0]*.001f,frame[1]*.001f)==2);
        for (int i=0;i<280;++i) assert(v.update(scene,false,7.6f,7.4f)==2);
        // Normal headroom returns, and sustained overload can still
        // downshift in three frames even just after a perspective exit.
        ViewBudget later=v;
        for (int i=0;i<3;++i) later.update(scene,false,8.2f,8.f);
        assert(later.normal.level==1);
        v.update(scene,true,7,9);
        assert(v.update(scene,false,26,19)==2);
        for (int i=0;i<3;++i) v.update(scene,false,10,10);
        assert(v.normal.level==1);
    }

    Batch a{{-2,-1,-1},{1,1,1},6,6,0,1,Dynamic};
    for (int angle=0;angle<360;angle+=3) {
        float s=sinf(angle*.017453293f),c=cosf(angle*.017453293f);
        struct Row { float x,y,z,w; };
        for (int k=-18;k<=18;++k) {
            Vec3 offset={k*.45f,k*.23f,k*-.37f},center={1,0,1};
            Row m{c*.25f,0,-s*.25f,(c*(offset.x-1)-s*(offset.z-1))*.25f};
            float lo=100,hi=-100;
            for (int i=0;i<8;++i) {
                Vec3 p{(i&1)?a.low.x:a.high.x,(i&2)?a.low.y:a.high.y,(i&4)?a.low.z:a.high.z};
                float q=p.x*m.x+p.y*m.y+p.z*m.z+m.w;
                lo=fminf(lo,q); hi=fmaxf(hi,q);
            }
            if (lo<=1.02f && hi>=-1.02f) {
                assert(visibility::overlaps(a,m));
                if (fabsf(offset.y)<=3) assert(visibility::translated(a,offset,center,s,c,4,2));
            }
            if (lo>1.3f || hi<-1.3f) {
                assert(!visibility::overlaps(a,m));
                assert(!visibility::translated(a,offset,center,s,c,4,2));
            }
        }
    }
    Batch b=a;
    b.start+=6;
    assert(visibility::contiguous(a,b));
    b.page=1;
    assert(!visibility::contiguous(a,b));
    b.page=0;
    b.mask|=0x100;
    assert(!visibility::contiguous(a,b));
    b.mask=0x201;
    assert(!visibility::contiguous(a,b));
    b.mask=1;
    b.object++;
    assert(!visibility::contiguous(a,b));
    assert(visibility::adjacent(a,b));
    Body body{};
    BodyPose pose;
    body.actor=Breakable;
    assert(visibility::restingWall(body,pose));
    pose.glitch=0;
    assert(!visibility::restingWall(body,pose));
    pose.glitch=-1;pose.hidden=true;
    assert(!visibility::restingWall(body,pose));
    pose.hidden=false;pose.angle.z=.01f;
    assert(!visibility::restingWall(body,pose));
    pose.angle.z=0;pose.displacement.x=-.01f;
    assert(!visibility::restingWall(body,pose));
    pose.displacement.x=0;body.actor=Bomb;
    assert(!visibility::restingWall(body,pose));
    std::puts("OK: LCD cadence, long stalls, AA hysteresis, conservative bounds and batch state");
}
