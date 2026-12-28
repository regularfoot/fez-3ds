#pragma once
#include "room.hpp"

namespace fez {

// Pack the pickup effect relative to the camera. One extra fractional
// bit preserves roundf's ties away from zero without three libm calls
// per coordinate on ARM11. Clamp before the conversion to int.
inline int16_t shardCoordinate(float x) {
    if (!(x<127.f)) return 127*256;
    if (x<=-127.f) return -127*256;
    int halfSteps=int(x*512.f);
    return int16_t((halfSteps+(halfSteps<0 ? -1 : 1))/2);
}

// The trile's local animation is independent of the slow vertical bob.
// Its phase runs in seconds. One eighth of each 4*pi cycle rolls the
// mesh through a quarter turn on two axes. The highlight keeps moving
// even while the block is resting on its authored side.
struct GoldPose {
    float yaw, roll, light;
    static GoldPose at(float seconds,unsigned variant) {
        const float phase=fmodf(seconds+(variant>>2)*4.366812f,4*float(M_PI)/5);
        const float theta=-5*phase;
        const float light=fmaxf(0,sinf(theta));
        if (phase>7*float(M_PI)/10)
            return {theta,theta,light};
        return {(int(variant&3)-2)*float(M_PI/2),0,light};
    }
};

// Unit quaternion shared by the wire lattice, filled cells and moving
// shards. The cube stands on its body diagonal before it starts to turn.
struct CubePose {
    float x,y,z,w;
    static CubePose receiver(float yaw) {
        constexpr float tilt=.9553166181f, diagonal=.7853981634f;
        const float a=sinf(tilt/2), b=cosf(tilt/2);
        const float s=sinf((yaw+diagonal)/2), c=cosf((yaw+diagonal)/2);
        const float u=sinf((diagonal-yaw)/2), v=cosf((diagonal-yaw)/2);
        return {a*v,b*s,a*u,b*c};
    }
    static CubePose aligned() {
        return {.1464466094f,.3535533906f,-.3535533906f,.8535533906f};
    }
    CubePose towards(CubePose end,float amount) const {
        if (amount<=0) return *this;
        if (amount>=1) return end;
        float dot=x*end.x+y*end.y+z*end.z+w*end.w;
        float angle=acosf(bounded(fabsf(dot)));
        if (angle<.00001f) return end;
        float a=sinf(angle*(1-amount))/sinf(angle);
        float b=copysignf(sinf(angle*amount)/sinf(angle),dot);
        return {x*a+end.x*b,y*a+end.y*b,z*a+end.z*b,w*a+end.w*b};
    }
    CubePose approach(float amount) const {
        return CubePose{0,0,0,1}.towards(*this,amount);
    }
    Vec3 rotate(Vec3 p) const {
        float a=2*(y*p.z-z*p.y),b=2*(z*p.x-x*p.z),c=2*(x*p.y-y*p.x);
        return {p.x+w*a+y*c-z*b,p.y+w*b+z*a-x*c,p.z+w*c+x*b-y*a};
    }
    Vec3 point(Vec3 center,Vec3 local) const {
        Vec3 p=rotate(local);
        return {center.x+p.x,center.y+p.y,center.z+p.z};
    }
    Vec3 slot(Vec3 center,unsigned index) const {
        return point(center,{((index^(index>>1))&1) ? -.25f : .25f,
                             (index&4) ? .25f : -.25f,(index&2) ? -.25f : .25f});
    }
};
}
