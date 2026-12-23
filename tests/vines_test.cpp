#include "world_fixture.hpp"

namespace {
using namespace fez;

Player grip(const Room& r,int index,float x,float y) {
    const auto& c=r.climbs[index];
    Player p{};
    p.grounded=false;
    p.climbing=index;
    p.gripSide=c.side();
    p.pos=Room::unproject(c.side(),x,y,c.depth);
    p.rotateGrip(r);
    return p;
}

void ladder(Room& r) {
    for (unsigned i=0;i<r.info.climbs;++i) {
        const auto& c=r.climbs[i];
        if (c.vine() || c.top-c.bottom<3.f) continue;
        r.side=c.side();
        float y=(c.top+c.bottom)*.5f;
        auto p=grip(r,i,(c.lo+c.hi)*.5f,y);
        Input in{};
        in.climb=1;
        for (int j=0;j<54;++j) assert(p.climbStep(r,in,1.f/60));
        assert(fabsf((p.pos.y-y)/.9f-1.2f)<.003f);
        float stop=p.pos.y;
        assert(p.climbStep(r,{},Tick) && p.pos.y==stop);
        in.climb=-1;
        for (int j=0;j<54;++j) {
            assert(p.climbStep(r,in,1.f/60));
            if (j==2) assert(p.frameIndex==r.count(p.clip)-1);
        }
        assert(fabsf(p.pos.y-y)<.001f);
        return;
    }
    assert(false && "missing ladder");
}

void shimmy(Room& r) {
    for (unsigned side=0;side<4;++side) {
        r.side=side;
        for (const auto& t:r.supports(side)) {
            if (!t.active() || t.kind!=1) continue;
            float x=(t.lo+t.hi)*.5f;
            Player p{};
            p.hold(r,t,x,0);
            for (int j=0;j<80;++j) assert(p.ledgeStep(r,{},Tick));
            Input in{};
            in.move=1;
            for (int j=0;j<36;++j) assert(p.ledgeStep(r,in,1.f/60));
            if (p.clip!=ShimmyBack || r.across(p.pos)-x<.6f) continue;
            float stop=r.across(p.pos);
            assert(fabsf((stop-x)/.6f-1.065f)<.01f);
            assert(p.ledgeStep(r,{},Tick) && r.across(p.pos)==stop);
            in.move=-1;
            for (int j=0;j<36;++j) assert(p.ledgeStep(r,in,1.f/60));
            assert(fabsf(r.across(p.pos)-x)<.001f);
            return;
        }
    }
    assert(false && "missing continuous ledge");
}

void strokes(Room& r) {
    for (unsigned i=0;i<r.info.climbs;++i) {
        const auto& c=r.climbs[i];
        if (!c.vine() || c.limit()-c.bottom<3.f) continue;
        float y=(c.bottom+c.limit())*.5f;
        for (int view=0;view<4;++view) for (int dir:{-1,1}) {
            r.side=(c.side()+view)%4;
            auto p=grip(r,i,(c.lo+c.hi)*.5f,y);
            Input in{};
            in.climb=float(dir);
            for (int j=0;j<54;++j) {
                float before=p.pos.y;
                assert(p.climbStep(r,in,1.f/60));
                float expected=4.7f*.475f*(.25f+1.4f*fabsf((j%27)/27.f-.5f));
                assert(fabsf((p.pos.y-before)*dir*60-expected)<.001f);
            }
            assert(fabsf((p.pos.y-y)*dir/.9f-1.341f)<.002f);
            float stop=p.pos.y;
            assert(p.climbStep(r,{},Tick) && p.pos.y==stop);
        }
        r.side=0;
        return;
    }
    assert(false && "missing long vine");
}

void move(const Room& r,Player& p,float u,int ticks=1) {
    Input in{};
    in.move=u;
    while (ticks--) {
        assert(p.climbStep(r,in,Tick));
        assert(p.climbing>=0 && p.gripSide==r.climbs[p.climbing].side());
        assert(p.frameIndex<r.count(p.clip));
    }
}

// Measurements start at the first sideways stroke in the village.
// Releasing the stick on either face must not attract Gomez to its center.
void village(int direction) {
    Room& r=g.levels[World];
    r.side=0;
    int a=direction>0 ? 5 : 0,b=direction>0 ? 6 : 20;
    float x=direction>0 ? 35.36f : 31.64f;
    float y=direction>0 ? 35.f : 34.f;
    auto p=grip(r,a,x,y);
    move(r,p,direction,44);
    assert(p.climbing==a && p.clip==AcrossBack);
    assert(fabsf(p.pos.x-x-direction*.84002f)<.0002f);
    move(r,p,direction);
    assert(p.climbing==b && p.clip==ClimbSide && p.left==(direction>0));
    const float wall=direction>0 ? r.climbs[a].hi : r.climbs[a].lo;
    for (unsigned i=0;i<r.count(ClimbSide);++i) {
        const auto& cel=r.cel(ClimbSide,i);
        const auto& f=cel.frame;
        unsigned reach=0;
        for (unsigned j=0;j<unsigned(f.w)*f.h;++j) {
            unsigned index=gomez.pixels.data[cel.offset+j];
            if ((gomez.palette[index]&255)>127 && j%f.w>=reach) reach=j%f.w+1;
        }
        float contact=r.across(p.pos)-direction*(reach-p.spriteAnchor(r,f))/16;
        float gap=(contact-wall)*direction*16;
        assert(gap<=.001f && gap>=-1.001f);
    }
    auto side=p.pos;
    move(r,p,direction,7);
    move(r,p,0,20);
    assert(p.pos.x==side.x && p.pos.z==side.z && p.pos.y==y);
    move(r,p,-direction);
    assert(p.climbing==a && p.clip==AcrossBack);
    assert(fabsf(p.pos.x-side.x+direction*.1142f)<.0002f);
    move(r,p,-direction,67);
    assert(fabsf(p.pos.x-x+direction*.34119f)<.0002f);
    auto stop=p.pos;
    move(r,p,0,120);
    assert(p.pos.x==stop.x && p.pos.y==stop.y && p.pos.z==stop.z);

    // From the side pose a camera turn reveals the new wall. Continuation
    // must use its own axis, with the old wall still reachable in reverse.
    p=grip(r,a,x,y);
    move(r,p,direction,45);
    r.side=p.gripSide;
    p.rotateGrip(r);
    assert(p.clip==Climb);
    move(r,p,direction,18);
    assert(p.pos.z<side.z-.1f && p.pos.x==side.x);
    move(r,p,-direction,82);
    assert(p.climbing==a && p.clip==ClimbSide);
    r.side=0;
}

unsigned allCorners(Room& r) {
    unsigned count=0;
    for (unsigned i=0;i<r.info.climbs;++i) {
        const auto& a=r.climbs[i];
        if (!a.vine()) continue;
        r.side=a.side();
        for (unsigned j=0;j<r.info.climbs;++j) {
            const auto& b=r.climbs[j];
            if (!b.vine() || b.side()!=(a.side()+1)%4) continue;
            float y=fmaxf(a.bottom,b.bottom);
            float top=fminf(a.limit(),b.limit());
            if (top<y) continue;
            Vec3 q=Room::unproject(b.side(),(b.lo+b.hi)*.5f,y,b.depth);
            if (fabsf(r.across(q)-(a.hi+.5f))>.001f || fabsf(r.depth(q)-(a.depth-1))>.001f) continue;
            auto p=grip(r,int(i),a.hi-.5f,(y+top)*.5f);
            move(r,p,1,65);
            assert(p.climbing==int(j) && p.clip==ClimbSide);
            move(r,p,-1,35);
            assert(p.climbing==int(i) && p.clip==AcrossBack);
            ++count;
        }
    }
    return count;
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    load(argv[1]);
    ladder(g.levels[Village]);
    shimmy(g.levels[Village]);
    strokes(g.levels[World]);
    village(1);
    village(-1);
    auto& r=g.levels[World];
    // An apparent join in projection must not switch to a farther wall.
    auto original=r.climbs[6];
    r.climbs[6].lo+=2; r.climbs[6].hi+=2;
    auto p=grip(r,5,35.36f,35);
    move(r,p,1,80);
    assert(p.climbing==5 && p.pos.z==35.5f && p.pos.x<=36);
    r.climbs[6]=original;
    unsigned count=0;
    for (unsigned i=0;i<LocationCount;++i) count+=allCorners(g.levels[i]);
    assert(count>=120);
    std::printf("OK: %u vine corners in both directions, release, side turn and false joins\n",count);
}
