#pragma once
#include "visibility.hpp"
#include <string.h>

namespace fez::terrain {
// Only axis-aligned orthographic views. X is the transverse world axis,
// Z the depth axis, irrespective of the facing sign. Front and side
// planes share the same packed order. A turn always uses the source mesh.
struct Window {
    unsigned location,mask;
    bool swap;
    float x,y,z,width,height,reach;
    // Allow several pixels of motion without rebuilding the list. This
    // tolerance is included in every reject plane, including convergence.
    static constexpr float slack=.75f;
    // When the camera is steady at the outdoor LCD scale, a trixel edge
    // starts on a half-pixel grid. Only reuse that phase for this exact
    // eye separation and a short range of motion in depth.
    float slope=0;
    bool walls=false;
    float margin() const { return slope ? .125f : slack; }
    bool compatible(const Window& v) const {
        return location==v.location && mask==v.mask && swap==v.swap &&
            width==v.width && height==v.height && reach==v.reach &&
            slope==v.slope && walls==v.walls;
    }
    bool contains(const Window& v) const {
        return compatible(v) && fabsf(x-v.x)<=margin() && fabsf(y-v.y)<=margin() &&
            (!reach || fabsf(z-v.z)<=margin());
    }
    // Re-centre within the existing guard band in the direction of travel.
    // Never predict depth or carry motion across turns, teleports or a
    // change of sampling phase. A reversal still checks the real view.
    Window following(const Window& previous) const {
        Window next=*this;
        if (slope || !compatible(previous)) return next;
        auto ahead=[](float pos,float old) {
            float delta=pos-old;
            if (fabsf(delta)<=slack || fabsf(delta)>=2.f) return pos;
            constexpr float lead=slack-.125f;
            return pos+(delta>0 ? lead : -lead);
        };
        next.x=ahead(x,previous.x);
        next.y=ahead(y,previous.y);
        return next;
    }
};

// A destructible wall consists of many independent bodies (600 batches in
// MINE_WRAP). The entire group can share static indices until the first
// body moves, disappears or starts to glitch. Recheck once per video frame.
inline bool restingWalls(const Room& r,const BodyPose* poses) {
    bool found=false;
    for (unsigned i=0;i<r.bodyCount;++i) {
        if (r.bodies[i].actor!=Breakable) continue;
        if (!visibility::restingWall(r.bodies[i],poses[i])) return false;
        found=true;
    }
    return found;
}

struct Clip {
    int left,right,bottom,top,back,front;
    bool mono;
    int slope,zero,peak;
    void set(const Window& v) {
        // Stereo can move a vertex by at most 2 LCD pixels. Keep four
        // pixels horizontally plus a quarter unit for quantization.
        float padding=v.margin()+(v.slope ? .0625f : .25f);
        float w=v.width*1.02f+padding;
        float h=v.height+padding;
        float d=v.reach+v.margin()+.5f;
        slope=int(v.slope*1024.f+.5f);
        zero=int(roundf(v.z*64.f));
        peak=int(v.slope*v.reach*65536.f+.5f);
        left=int(floorf(64*(v.x-w))); right=int(ceilf(64*(v.x+w)));
        bottom=int(floorf(64*(v.y-h))); top=int(ceilf(64*(v.y+h)));
        back=int(floorf(64*(v.z-d))); front=int(ceilf(64*(v.z+d)));
        mono=v.reach==0;
    }
    // LCD samples are at half-integers. At 24 pixels per world unit,
    // a multiple of four packed units projects to an integer or half.
    // Mirroring either axis leaves the test unchanged. Allow 0.20 pixels
    // for the permitted depth drift, PICA precision and raster snapping.
    bool samplesEdge(int x,int a,int b) const {
        if (!slope || (x&3)) return true;
        constexpr int unit=65536,guard=13108;
        auto at=[&](int z){
            int d=(z-zero)*slope;
            return d>peak ? peak : d<-peak ? -peak : d;
        };
        int offset=3*unit+((x&4) ? 0 : unit/2);
        int l=at(a<b ? a : b),r=at(a<b ? b : a);
        return (offset+l-guard+unit-1)/unit<=(offset+r+guard)/unit;
    }
    template<bool Swap> bool overlaps(const Batch& b) const {
        return b.high.y*64>=bottom-1 && b.low.y*64<=top+1 &&
            (Swap ? b.high.z : b.high.x)*64>=left-1 &&
            (Swap ? b.low.z : b.low.x)*64<=right+1;
    }
    // With both endpoints inside the stereo depth interval even an
    // edge-on wall passes keep(). Allow one packed unit for rounding
    // between the imported bounds and the vertex coordinates.
    template<bool Swap> bool covers(const Batch& b) const {
        return !mono && !slope &&
            b.low.y*64>=bottom+1 && b.high.y*64<=top-1 &&
            (Swap ? b.low.z : b.low.x)*64>=left+1 &&
            (Swap ? b.high.z : b.high.x)*64<=right-1 &&
            (Swap ? b.low.x : b.low.z)*64>=back+1 &&
            (Swap ? b.high.x : b.high.z)*64<=front-1;
    }
    template<bool Swap> bool keep(const Vertex* p) const {
        // The packed prefix is made of rectangles with opposite corners
        // 0 and 2. Arbitrary triangles and moving / rotating objects
        // never use this path.
        int a=Swap ? p[0].z : p[0].x, b=Swap ? p[2].z : p[2].x;
        if ((a<left && b<left) || (a>right && b>right) ||
            (p[0].y<bottom && p[2].y<bottom) || (p[0].y>top && p[2].y>top)) return false;
        if (a!=b) return true;
        // A wall seen edge-on has zero area only when both of its
        // endpoints have the same parallax. In stereo retain every wall
        // crossing the unclamped depth range, even at the edge of view.
        if (mono) return false;
        int c=Swap ? p[0].x : p[0].z, d=Swap ? p[2].x : p[2].z;
        return !((c<back && d<back) || (c>front && d>front)) && samplesEdge(a,c,d);
    }
};

struct Cache {
    static constexpr unsigned Quads=25600,Bytes=Quads*6*sizeof(uint16_t);
    static constexpr unsigned MaxBatches=3072;
    uint16_t* indices=nullptr;
    Window window{};
    Clip clip{};
    unsigned ready=0,partial=0,used=0;
    uint16_t ends[MaxBatches+1]{};
    // Adjacent static batches now have contiguous filtered indices, even
    // when an entire intervening cell was clipped. Only the leader needs
    // an entry. Preserve the vertex page, decal bias and stencil write.
    uint16_t next[MaxBatches]{};
    unsigned leader=0;
    unsigned last(unsigned first) const {
        return valid && first<ready && next[first]>first ? next[first]-1u : first;
    }
    bool valid=false,finished=false;
    bool accepts(const Room& room,const Batch& b) const {
        return b.object==Static || (window.walls && b.object>=Dynamic &&
            b.object-Dynamic<room.bodyCount && !(b.mask&0x100u) &&
            room.bodies[b.object-Dynamic].actor==Breakable);
    }

    // Build at most a small slice each frame. No allocation, no waiting
    // for a complete list. Only fully processed spans can be substituted.
    unsigned update(const Window& view,const Room& room,const Vertex* vertex,unsigned work,
                    const uint16_t* page=nullptr) {
        if (!valid || !window.contains(view)) {
            window=valid ? view.following(window) : view;
            clip.set(window);
            ready=partial=used=0;
            finished=false;
            valid=true;
        }
        unsigned previous=used;
        if (!finished) {
            if (view.swap) build<true>(room,vertex,work,page);
            else build<false>(room,vertex,work,page);
        }
        return previous;
    }
    template<bool Swap> void build(const Room& room,const Vertex* vertex,unsigned work,
                                   const uint16_t* page) {
        while (ready<room.info.batches && ready<MaxBatches) {
            const Batch& b=room.batches[ready];
            if (b.start>=room.quadIndices) break;
            // The unfrozen body path draws both windings. Preserve this
            // for wall tiles, including the back of an exposed crack.
            bool fixed=accepts(room,b);
            if (fixed && (b.object!=Static || (b.mask&window.mask)) && clip.overlaps<Swap>(b)) {
                if (b.start%6 || b.count%6 || b.start+b.count>room.quadIndices) break;
                unsigned n=b.count/6;
                unsigned begin=b.start/6;
                unsigned local=begin*4%PageSize;
                if (local+4*n>PageSize) break;
                // Fully enclosed runs already have the exact local indices
                // in the mesh's shared quad page. Bound each copy as well
                // as the scalar path and never publish an unfinished batch.
                if (page && n>=8 && n-partial<=Quads-used && clip.covers<Swap>(b)) {
                    constexpr unsigned perStep=4;
                    unsigned left=n-partial;
                    unsigned take=(left+perStep-1)/perStep<=work ? left : work*perStep;
                    if (!take) return;
                    memcpy(indices+6*used,page+6*(local/4+partial),take*6*sizeof(uint16_t));
                    used+=take;
                    partial+=take;
                    work-=(take+perStep-1)/perStep;
                    if (partial<n) return;
                }
                const Vertex* p=vertex+4*(begin+partial);
                while (partial<n) {
                    if (!work) return;
                    --work;
                    if (clip.keep<Swap>(p)) {
                        if (used==Quads) { finished=true; return; }
                        uint16_t* out=indices+6*used++;
                        unsigned k=local+4*partial;
                        out[0]=out[3]=uint16_t(k);
                        out[1]=uint16_t(k+1);
                        out[2]=out[4]=uint16_t(k+2);
                        out[5]=uint16_t(k+3);
                    }
                    p+=4;
                    ++partial;
                }
            }
            next[ready]=0;
            if (fixed) {
                if (!ready || !accepts(room,room.batches[ready-1]) ||
                    b.page!=room.batches[leader].page ||
                    ((b.mask^room.batches[leader].mask)&0x700u)) leader=ready;
                next[leader]=uint16_t(ready+1);
            }
            ends[++ready]=uint16_t(used);
            partial=0;
        }
        finished=true;
    }
    const uint16_t* range(unsigned first,unsigned last,unsigned& count,const uint16_t* fallback) const {
        if (!valid || last>=ready) return fallback;
        count=(ends[last+1]-ends[first])*6;
        return indices+ends[first]*6;
    }
};
// Orthographic turns use the original index buffer. Combine only the
// static ranges the ordinary batch walker would submit consecutively.
// Both eyes can share the decisions when their complete culling keys agree.
class TurnRuns {
    static constexpr unsigned Hidden=0x8000;
    static_assert(Cache::MaxBatches<Hidden);
    uint16_t ends[Cache::MaxBatches];
    const Room* owner=nullptr;
    unsigned mask,quads;
    Vec3 center;
    float nx,nz,width,height;

public:
    void beginFrame() { owner=nullptr; }
    unsigned last(unsigned first) const { return (ends[first]&~Hidden)-1; }
    bool hidden(unsigned first) const { return (ends[first]&Hidden)!=0; }

    template<class View>
    void prepare(const View& v,const Room& room,unsigned split) {
        if (owner==&room && mask==v.mask && quads==split &&
            center.x==v.center.x && center.y==v.center.y && center.z==v.center.z &&
            nx==v.nx && nz==v.nz && width==v.halfWidth && height==v.halfHeight) return;
        owner=&room;
        center=v.center;
        mask=v.mask; quads=split;
        nx=v.nx; nz=v.nz; width=v.halfWidth; height=v.halfHeight;
        unsigned first=0;
        bool shown=false;
        for (unsigned i=0;i<room.info.batches;++i) {
            const auto& b=room.batches[i];
            if (b.object!=Static) continue;
            bool next=v.visible(b);
            if (!i || room.batches[i-1].object!=Static || next!=shown ||
                (room.batches[i-1].start<split && b.start>=split) ||
                (next && !visibility::adjacent(room.batches[i-1],b))) first=i;
            shown=next;
            ends[first]=(i+1)|(shown ? 0u : Hidden);
        }
    }
};

} // namespace fez::terrain
