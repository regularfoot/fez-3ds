#pragma once
#include "room.hpp"

namespace fez {

// DotHost turns in the XW plane, then projects along W and tilts the two
// cubes onto a body diagonal. Camera follow adds a final yaw to this basis.
struct DotShape {
    float c,s,cy,sy,scale;

    DotShape(float spin,float yaw,float size)
        : c(cosf(spin)),s(sinf(spin)),cy(cosf(yaw)),sy(sinf(yaw)),scale(size) {}

    Vec3 corner(unsigned i) const {
        float x=(i&1)?1:-1, y=(i&2)?1:-1, z=(i&4)?1:-1, w=(i&8)?1:-1;
        float rx=c*x-s*w,rw=s*x+c*w;
        float k=((rw+1)/3+.5f)*scale/3;
        float dx=(rx+z)*.70710678f*k,dy=(y+rx-z)*.57735027f*k;
        float dz=(2*y+z-rx)*.40824829f*k;
        return {dx*cy+dz*sy,dy,dz*cy-dx*sy};
    }
};

} // namespace fez
