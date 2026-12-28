#pragma once
#include "room.hpp"

namespace fez::visibility {
// Test a translated body in orthographic view space. Leave room for stereo
// disparity, the signed 1/64-unit vertex grid and PICA float quantization.
// This only rejects complete objects, never faces of a spinning platform.
inline bool translated(const Batch& b,Vec3 offset,Vec3 center,
                       float nx,float nz,float halfWidth,float halfHeight) {
    if (b.high.y+offset.y<center.y-halfHeight-.25f ||
        b.low.y+offset.y>center.y+halfHeight+.25f) return false;
    float x=(b.low.x+b.high.x)*.5f+offset.x-center.x;
    float z=(b.low.z+b.high.z)*.5f+offset.z-center.z;
    float radius=.5f*((b.high.x-b.low.x)*fabsf(nz)+(b.high.z-b.low.z)*fabsf(nx));
    return fabsf(x*nz-z*nx)<=halfWidth+radius+.5f;
}

// Support interval of the original box transformed by the exact row used
// by the vertex shader. The horizontal row also has to allow for both eyes.
template<class Row>
inline bool overlaps(const Batch& b,const Row& p) {
    float x=p.x*(b.low.x+b.high.x)+p.y*(b.low.y+b.high.y)+p.z*(b.low.z+b.high.z)+2*p.w;
    float radius=fabsf(p.x)*(b.high.x-b.low.x)+fabsf(p.y)*(b.high.y-b.low.y)+fabsf(p.z)*(b.high.z-b.low.z);
    return fabsf(x)<=2.1f+radius;
}

// The importer marks fully backed static recesses in +Z,+X,-Z,-X order.
// Keep both windings near the camera, including the inside of a doorway
// after its breakable wall disappears. Test the entire batch for both eyes.
inline bool behindSolid(const Batch& b,Vec3 eye) {
    if (b.object!=Static || !(b.mask&0x800u)) return false;
    constexpr float guard=2.f;
    switch (b.mask&0xf000u) {
    case 0x1000: return eye.z+guard<b.low.z;
    case 0x2000: return eye.x+guard<b.low.x;
    case 0x4000: return eye.z-guard>b.high.z;
    case 0x8000: return eye.x-guard>b.high.x;
    default: return false;
    }
}

// Tilted PICA projection: row 1 is the horizontal LCD axis. Only the
// side planes depend on stereo separation. Z remains in [-W, 0].
struct Frustum {
    struct Plane { float x,y,z,d; };
    Plane planes[6];
    template<class Row> void set(const Row* m,float width) {
        for (int i=0;i<6;++i) {
            const auto& a=m[i>>1];
            float s=(i&1) ? -1.f : 1.f;
            float w=i==5 ? 0.f : (i>>1)==1 ? width : 1.f;
            planes[i]={s*a.x+w*m[3].x,s*a.y+w*m[3].y,
                       s*a.z+w*m[3].z,s*a.w+w*m[3].w+.015625f};
        }
    }
    bool visible(const Batch& b) const {
        for (auto p:planes)
            if (p.d+p.x*(p.x>0 ? b.high.x : b.low.x)+
                p.y*(p.y>0 ? b.high.y : b.low.y)+
                p.z*(p.z>0 ? b.high.z : b.low.z)<0) return false;
        return true;
    }
    bool translated(const Batch& b,Vec3 shift) const {
        Batch moved=b;
        moved.low={b.low.x+shift.x,b.low.y+shift.y,b.low.z+shift.z};
        moved.high={b.high.x+shift.x,b.high.y+shift.y,b.high.z+shift.z};
        return visible(moved);
    }
};

inline bool adjacent(const Batch& a,const Batch& b) {
    // Keep selection, index ordering, the page, depth bias and both
    // stencil bits intact. The packed prefix is contiguous within a page.
    return a.page==b.page && !((a.mask^b.mask)&0x700u) && a.start+a.count==b.start;
}

inline bool contiguous(const Batch& a,const Batch& b) {
    return a.object==b.object && adjacent(a,b);
}

// A short, frustum-clipped gap costs fewer commands when its two
// neighbours share a draw. Never bridge a normal-culled wall, a prop,
// a state change, a vertex page or the end of the quad prefix.
inline bool bridgeClipped(const Batch& gap,const Batch& after,unsigned quadIndices) {
    return gap.object==Static && gap.count<=32*6 && !(gap.mask&0xf000u) &&
           after.start<quadIndices && contiguous(gap,after);
}

inline bool restingWall(const Body& body,const BodyPose& p) {
    return body.actor==Breakable && !p.hidden && p.glitch<0 &&
           !p.angle.x && !p.angle.y && !p.angle.z &&
           !p.displacement.x && !p.displacement.y && !p.displacement.z;
}
} // namespace fez::visibility
