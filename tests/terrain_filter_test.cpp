#include "terrain_filter.hpp"
#include "glasses_view.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace fez;
using namespace fez::terrain;

static Room room;
static Cache cache;
static uint16_t storage[Cache::Quads*6+1];

static void rect(Vertex* p,int x,int y,int z,int dx,int dz) {
    for (unsigned j=0;j<4;++j) {
        p[j].x=x+((j==1 || j==2) ? dx : 0);
        p[j].y=y+(j>=2 ? 64 : 0);
        p[j].z=z+((j==1 || j==2) ? dz : 0);
    }
}

static void verifyMovingWindow() {
    Window previous{5,17,false,0,10,3,12.5f,7.5f,2.f/.23f};
    for (float dx:{-.8125f,.8125f}) {
        Window current=previous;
        current.x+=dx;
        current.y-=dx;
        current.z+=1;
        Window built=current.following(previous);
        assert(built.contains(current) && built.z==current.z);
        Window continued=current;
        continued.x+=dx;
        continued.y-=dx;
        assert(built.contains(continued) && !current.contains(continued));
        assert(!built.contains(previous));
        auto noLead=[&](Window v) {
            auto c=v.following(previous);
            assert(c.x==v.x && c.y==v.y && c.z==v.z);
        };
        auto other=current; other.location++; noLead(other);
        other=current; other.mask=129; noLead(other);
        other=current; other.swap=true; noLead(other);
        other=current; other.width+=1; noLead(other);
        other=current; other.walls=true; noLead(other);
        other=current; other.x=20; other.y=-10; noLead(other);
        other=current; other.slope=.2f;
        auto samePhase=previous;
        samePhase.slope=other.slope;
        auto sampled=other.following(samePhase);
        assert(sampled.x==other.x && sampled.y==other.y);
    }
}

static void verifyPageCopy() {
    // The second vertex page restarts its local indices at zero. Split
    // one visible batch across three frames, with a non-zero page offset.
    constexpr unsigned start=PageSize/4+5, count=11;
    std::vector<Vertex> vv(4*(start+count));
    uint16_t source[(5+count)*6]{},out[count*6+1]{},reference[count*6]{};
    for (unsigned i=0;i<count;++i) {
        rect(vv.data()+4*(start+i),0,0,0,i%2 ? 0 : 64,i%2 ? 64 : 0);
        unsigned j=0;
        for (auto k:{0,1,2,0,2,3}) source[(5+i)*6+j++]=uint16_t((5+i)*4+k);
    }
    Room r;
    r.info.batches=1;
    assert(r.batches.allocate(1));
    r.quadIndices=(start+count)*6;
    auto& batch=r.batches[0];
    batch={{0,0,0},{1,1,1},start*6,count*6,1,0x91,Static};
    for (bool swap:{false,true}) {
        Window w{5,17,swap,0,0,0,8,6,2.f/.23f};
        Cache quick,slow;
        quick.indices=out;
        slow.indices=reference;
        out[count*6]=0xbabe;
        quick.update(w,r,vv.data(),0,source);
        assert(!quick.ready && !quick.used);
        quick.update(w,r,vv.data(),1,source);
        assert(!quick.ready && quick.used==4 && quick.partial==4);
        assert(quick.update(w,r,vv.data(),1,source)==4 && !quick.ready);
        assert(quick.update(w,r,vv.data(),1,source)==8 && quick.finished);
        slow.update(w,r,vv.data(),count);
        assert(quick.used==count && quick.used==slow.used && out[count*6]==0xbabe);
        assert(!memcmp(reference,out,sizeof(reference)));
        auto full=[&] { return swap ? quick.clip.covers<true>(batch) : quick.clip.covers<false>(batch); };
        assert(full());
        w.z+=16;
        quick.update(w,r,vv.data(),count,source);
        assert(!full() && quick.used==(swap ? 5 : 6));
        w.z=0; w.slope=.23f;
        quick.update(w,r,vv.data(),count,source);
        assert(!full());
        w.slope=w.reach=0;
        quick.update(w,r,vv.data(),count,source);
        assert(!full() && quick.used==(swap ? 5 : 6));
    }
}

static void verifyPlane() {
    // Check an independent projection for both eyes even at the edge
    // of the camera movement allowed by a reused list.
    for (bool swap:{false,true}) for (float reach:{0.f,2.f/.23f,2.f/.48f}) {
        Window w{1,1,swap,2,-1,3,7,4,reach};
        terrain::Clip clip;
        clip.set(w);
        for (int x=-9;x<=12;++x) for (int z=-12;z<=18;++z)
            for (int y=-7;y<=6;++y) for (bool wall:{false,true}) {
                Vertex p[4]{};
                rect(p,64*x,64*y,64*z,wall ? 0 : 64,wall ? 64 : 0);
                if (swap ? clip.keep<true>(p) : clip.keep<false>(p)) continue;
                for (float dx:{-.75f,.75f}) for (float dz:{-.75f,.75f})
                    for (float eye:{-2.f,2.f}) {
                        auto screen=[&](const Vertex& a) {
                            float u=(swap ? a.z : a.x)/64.f;
                            float d=(swap ? a.x : a.z)/64.f-w.z-dz;
                            float shift=reach ? fmaxf(-1,fminf(1,d/reach))*eye*w.width/200.f : 0;
                            return u-w.x-dx+shift;
                        };
                        float a=screen(p[0]),b=screen(p[2]);
                        if (fmaxf(a,b)<-w.width || fminf(a,b)>w.width ||
                            y+1<w.y-w.height-.75f || y>w.y+w.height+.75f) continue;
                        assert(a==b);
                    }
            }
    }
}

static void verifySampling() {
    unsigned skipped=0;
    for (float slope:{.01f,.035f,.09f,.145f,.2f,.23f}) for (float depth:{-25.f,.13f,20.351f,117.f}) {
        Window w{1,1,false,0,0,depth,200.f/24,5,2.f/.23f,slope};
        terrain::Clip clip;
        clip.set(w);
        Window moved=w;
        moved.z+=.125f;
        assert(w.contains(moved));
        moved.z+=.002f;
        assert(!w.contains(moved));
        moved=w;
        moved.slope=0;
        assert(!w.contains(moved));
        for (int x=-8;x<=8;++x) for (int i=-630;i<630;i+=5) for (int size:{1,4,8,64,256}) {
            int a=int(depth*64)+i,b=a+size;
            if (clip.samplesEdge(x,a,b)) continue;
            assert(!(x%4) && !clip.samplesEdge(x,b,a));
            ++skipped;
            for (float dz:{-.125f,0.f,.125f}) for (int eye:{1,-1}) {
                auto projected=[&](int z) {
                    float d=z/64.f-depth-dz;
                    return x*24.f/64+eye*slope*fmaxf(-w.reach,fminf(w.reach,d));
                };
                float l=projected(a),r=projected(b);
                assert(ceilf(fminf(l,r)-.5f-.125f)>floorf(fmaxf(l,r)-.5f+.125f));
            }
        }
    }
    assert(skipped>10000);
}

static void verifyFrustum() {
    struct Row { float x,y,z,w; };
    // A tilted perspective matrix with PICA depth range [-w,0].
    // Use independent corner projections for the original orientation,
    // a six-pixel horizontal offset and a translating wall.
    for (float a:{0.f,.3f,1.52f,3.8f}) {
        float s=sinf(a),c=cosf(a);
        Row rows[]={{0,1.3f,0,-1.3f},{.78f*c,0,-.78f*s,.003f},
                    {-.0005f*s,0,-.0005f*c,-.249f},{-s,0,-c,2}};
        visibility::Frustum f;
        f.set(rows,1.03f);
        unsigned hits=0,rejects=0;
        for (int u=-10;u<=10;++u) for (int v=-6;v<=6;++v) for (int w=-12;w<=12;++w) {
            Vec3 p{float(u),float(v),float(w)},shift{.8f,-.2f,1.51f};
            Batch b{p,{p.x+.75f,p.y+.25f,p.z+1},0,6,0,255,0};
            bool seen=false;
            for (float x:{p.x,p.x+.75f}) for (float y:{p.y,p.y+.25f}) for (float z:{p.z,p.z+1}) {
                float dx=x+shift.x,dy=y+shift.y,dz=z+shift.z;
                float depth=2-s*dx-c*dz,vertical=1.3f*(dy-1);
                float horizontal=.78f*(c*dx-s*dz)+.003f;
                seen|=depth>.252f && fabsf(vertical)<=depth && fabsf(horizontal)<=1.03f*depth;
            }
            bool pass=f.translated(b,shift);
            if (seen) { ++hits; assert(pass); }
            if (!pass) ++rejects;
        }
        assert(hits>100 && rejects>100);
        Batch crossing{{-2,-1,-2},{2,2,2},0,6,0,255,0};
        assert(f.visible(crossing));
    }
}

// A plane just outside the first eye can fill a strip of the second.
// Project from both eyes independently and include the shader's remaining
// shift while moving from orthographic to perspective.
static void verifyGlasses() {
    struct Row { float x,y,z,w; };
    for (float slider:{0.f,.55f,1.f}) for (float blend:{.1f,.5f,.95f,1.f})
    for (float front:{0.f,.5f,1.f}) for (float back:{0.f,.5f,1.f}) {
        auto d=glasses_view::Disparity::make(slider,blend,front,back);
        float limit=2.f*slider*(1-blend);
        float width=d.sharedWidth(1.f/200,limit);
        constexpr float near=.25f;
        Row rows[]={{0,1,0,0},{1,0,-d.farPixels/200,near*(d.nearPixels+d.farPixels)/200},
                    {0,0,0,-near},{0,0,1,0}};
        visibility::Frustum f;
        f.set(rows,width);
        for (float depth:{near,.5f,1.f,4.f,80.f}) for (float edge:{-1.f,1.f})
        for (float sign:{-1.f,1.f}) for (float dolly:{-limit,limit}) {
            float shift=(near/depth*(d.nearPixels+d.farPixels)-d.farPixels+dolly)*sign;
            float x=(edge*199.5f-shift)*depth/200.f;
            Vec3 v{x,0,depth};
            Batch b{v,v,0,6,0,255,0};
            assert(f.visible(b));
            b.low.x=b.high.x=edge*1.25f*depth;
            assert(!f.visible(b));
        }
    }
}

static void verifyTurn() {
    struct Eye {
        Vec3 center{};
        float nx=.6f,nz=.8f,halfWidth=10,halfHeight=6;
        unsigned mask=16;
        mutable unsigned calls=0;
        bool visible(const Batch& b) const {
            ++calls;
            return (b.mask&mask) && b.high.y>=center.y-halfHeight;
        }
    } eye;
    TurnRuns runs;
    room.info.batches=12;
    assert(room.batches.allocate(12));
    auto* b=room.batches.data;
    for (unsigned i=0;i<12;++i) b[i]={{},{},i*6,6,0,16,Static};
    b[2].mask=b[3].mask=32;
    b[4].object=Windmill;
    b[6].page=1;
    b[7].mask|=0x200;
    b[8].mask|=0x100;
    b[11].start+=6;
    runs.prepare(eye,room,60);
    assert(eye.calls==11 && runs.last(0)==1 && !runs.hidden(0));
    assert(runs.last(2)==3 && runs.hidden(2));
    // Keep the dynamic object, page, stencil, paint, quad/triangle
    // boundary and discontinuous offsets separate.
    for (unsigned i=5;i<12;++i) assert(!runs.hidden(i) && runs.last(i)==i);
    runs.prepare(eye,room,60);
    assert(eye.calls==11);
    eye.mask|=32;
    runs.prepare(eye,room,60);
    assert(eye.calls==22 && runs.last(0)==3);
    runs.prepare(eye,room,72);
    assert(runs.last(9)==10);
    eye.center.y=8;
    runs.prepare(eye,room,72);
    assert(runs.hidden(0) && runs.last(0)==3 && runs.last(5)==10 && runs.last(11)==11);
    eye.halfHeight=9;
    runs.prepare(eye,room,72);
    assert(!runs.hidden(0));
    b[0].mask=1;
    runs.beginFrame();
    runs.prepare(eye,room,72);
    assert(runs.hidden(0) && runs.last(0)==0 && !runs.hidden(1));
}

static void verifyBackedRecesses() {
    Batch b{{-1,0,-1},{1,1,1},0,6,0,0,Static};
    for (unsigned side=0;side<4;++side) {
        b.mask=0x800u | (0x1000u<<side);
        auto eye=[&](float depth) { return Room::unproject(side,0,.5f,depth); };
        assert(!visibility::behindSolid(b,eye(10)));
        assert(!visibility::behindSolid(b,eye(-3)));
        assert(visibility::behindSolid(b,eye(-3.01f)));
        b.object=Dynamic;
        assert(!visibility::behindSolid(b,eye(-10)));
        b.object=Static;
        b.mask=0x800u;
        assert(!visibility::behindSolid(b,eye(-10)));
        b.mask=(0x1000u<<side)|255u;
        assert(!visibility::behindSolid(b,eye(-10)));
    }
}

static void verifyClippedGap() {
    Batch gap{{},{},6,32*6,0,1,Static};
    Batch after{{},{},6+32*6,6,0,0x800,Static};
    unsigned end=after.start+after.count;
    assert(visibility::bridgeClipped(gap,after,end));
    assert(!visibility::bridgeClipped(gap,after,after.start));
    auto other=after;
    other.page++;
    assert(!visibility::bridgeClipped(gap,other,end));
    other=after;
    other.object=Dynamic;
    assert(!visibility::bridgeClipped(gap,other,end));
    for (unsigned flag:{0x100u,0x200u,0x400u}) {
        other=after;
        other.mask|=flag;
        assert(!visibility::bridgeClipped(gap,other,end));
    }
    gap.mask=0x1800;
    assert(!visibility::bridgeClipped(gap,after,end));
    gap.mask=1;
    gap.count+=6;
    after.start+=6;
    assert(!visibility::bridgeClipped(gap,after,end+6));
}

int main() {
    verifyMovingWindow();
    verifyPageCopy();
    verifyClippedGap();
    verifyBackedRecesses();
    verifyFrustum();
    verifyGlasses();
    verifyPlane();
    verifyTurn();
    verifySampling();
    cache.indices=storage;
    auto& h=room.info;
    h.batches=4;
    assert(room.batches.allocate(h.batches));
    room.quadIndices=6*6;
    Vertex vertices[24]{};
    for (int i=0;i<6;++i) rect(vertices+4*i,i==1 ? 20*64 : i*64,0,0,64,0);
    for (unsigned i=0;i<4;++i)
        room.batches[i]={{0,0,0},{21,1,0},i ? 12+i*6 : 0,i ? 6u : 18u,0,1,Static};
    room.batches[2].mask=2;
    room.batches[3].object=Windmill;
    Window w{1,1,false,0,0,0,8,6,0};
    uint16_t fallback=9;
    unsigned count=18;
    cache.update(w,room,vertices,2);
    assert(cache.range(0,0,count,&fallback)==&fallback && count==18);
    cache.update(w,room,vertices,1);
    assert(cache.range(0,0,count,&fallback)==storage && count==12);
    assert(storage[0]==0 && storage[6]==8 && storage[11]==11);
    cache.update(w,room,vertices,12);
    assert(cache.finished && cache.used==3 && storage[12]==12);
    assert(cache.last(0)==2 && cache.last(3)==3);
    for (unsigned flags:{0x100u,0x200u,0x300u,0x400u,0x500u}) {
        room.batches[1].mask=flags|1;
        cache.valid=false;
        cache.update(w,room,vertices,12);
        assert(cache.last(0)==0 && cache.last(1)==1 && cache.last(2)==2);
    }
    room.batches[1].mask=1;
    cache.valid=false;
    cache.update(w,room,vertices,12);
    assert(cache.range(0,1,count,&fallback)==storage && count==18);
    w.x=.75f;
    assert(cache.update(w,room,vertices,1)==3 && cache.finished);
    w.x=.76f;
    assert(cache.update(w,room,vertices,1)==0 && !cache.finished);
    w.mask=2;
    cache.update(w,room,vertices,6);
    assert(cache.used==1 && storage[0]==16);
    // A whole row of breakable tiles can share the neighbour's draw.
    // Even a tile with a different mask must keep its exposed rear face.
    room.bodyCount=2;
    assert(room.bodies.allocate(2));
    BodyPose poses[2]{};
    for (unsigned j=0;j<2;++j) {
        room.bodies[j].actor=Breakable;
        room.batches[1+j].object=Dynamic+j;
    }
    w.mask=1;
    w.walls=restingWalls(room,poses);
    assert(w.walls);
    cache.update(w,room,vertices,12);
    assert(cache.last(0)==2 && cache.last(3)==3 && cache.used==4);
    assert(cache.range(0,2,count,&fallback)==storage && count==24);
    for (unsigned reason=0;reason<4;++reason) {
        poses[1]={};
        if (!reason) poses[1].displacement.z=.01f;
        if (reason==1) poses[1].angle.y=.25f;
        if (reason==2) poses[1].hidden=true;
        if (reason==3) poses[1].glitch=0.f;
        w.walls=restingWalls(room,poses);
        assert(!w.walls);
        cache.update(w,room,vertices,12);
        assert(cache.last(0)==0 && !cache.accepts(room,room.batches[1]));
        poses[1]={};
        w.walls=restingWalls(room,poses);
        cache.update(w,room,vertices,12);
        assert(cache.last(0)==2);
    }
    room.bodies[0].actor=Bell;
    assert(!cache.accepts(room,room.batches[1]));
    w.walls=false;
    // A dense level may fill the scratch buffer. Fall back for the
    // whole incomplete batch without losing faces or changing index pages.
    constexpr unsigned page=PageSize/4;
    constexpr unsigned total=Cache::Quads+2;
    std::vector<Vertex> dense(total*4);
    for (unsigned i=0;i<total;++i) rect(dense.data()+4*i,0,0,0,64,0);
    h.batches=2;
    room.quadIndices=total*6;
    room.batches[0]={{0,0,0},{1,1,0},0,page*6,0,1,Static};
    room.batches[1]={{0,0,0},{1,1,0},page*6,(total-page)*6,1,1,Static};
    storage[Cache::Quads*6]=0xbabe;
    w.mask=1;
    cache.update(w,room,dense.data(),total);
    assert(cache.last(0)==0 && cache.last(1)==1);
    assert(cache.ready==1 && cache.used==Cache::Quads);
    assert(storage[page*6-1]==PageSize-1 && storage[page*6]==0);
    assert(storage[Cache::Quads*6]==0xbabe);
    count=18;
    assert(cache.range(1,1,count,&fallback)==&fallback && count==18);
    puts("OK: terrain projection, stereo clamping, incremental rebuild and overflow");
}
