#pragma once
#include "room.hpp"

namespace fez {

// Draw at the same simulation time in each eye. Procedural distributions
// have fixed seeds to preserve stereoscopic correspondence.
inline float noise01(unsigned i) {
    i^=i>>16; i*=0x7feb352du; i^=i>>15; i*=0x846ca68bu; i^=i>>16;
    return (i&65535)/65535.f;
}

namespace StarField {
// At the wide shot immediately after the hat lands there are 5,664
// projected sprites. Index the two triangles of each rectangle so the
// four corners fit in the existing vertex stream even at that zoom.
constexpr unsigned MaxQuads=6400;
static_assert(MaxQuads*4<=65536);
inline void buildIndices(uint16_t* out) {
    constexpr unsigned corners[]={0,1,2,2,1,3};
    for (unsigned i=0;i<MaxQuads;++i)
        for (auto k:corners) *out++=uint16_t(4*i+k);
}

// A stationary shot, including its second eye, can use the uploaded
// geometry verbatim. Compare the exact projection inputs, not rounded
// camera coordinates. The animated trails must be rebuilt at every step.
struct Projection {
    Vec3 center;
    float nx,nz,zoom,opacity,trailTime;
    bool operator==(const Projection& b) const {
        return center.x==b.center.x && center.y==b.center.y && center.z==b.center.z &&
               nx==b.nx && nz==b.nz && zoom==b.zoom && opacity==b.opacity && trailTime==b.trailTime;
    }
};

template<class Emit>
void project(const Projection& view,Emit emit) {
    const auto& [center,nx,nz,zoom,opacity,trailTime]=view;
    // The FEZ lattice has 49^3 points 100 units apart. Cull whole
    // vertical rows in the perspective frustum before visiting Y.
    constexpr uint8_t palette[][3]={{20,1,28},{108,27,44},{225,125,53},{246,231,108},
        {155,226,177},{67,246,255},{100,154,224},{214,133,180},{189,63,117},
        {98,21,88},{255,255,255}};
    constexpr float focus=120/0.767326988f; // 75 degree vertical field
    float step=6500/(80/zoom+25);
    float q=trailTime/6;
    q=q*q*q*q;
    float sat=bounded(.032f*q*q*q);
    // A 720-line fake point is four pixels wide. The line primitive
    // covers one sample on the 480-line antialiased target.
    constexpr float half=2.f/3;
    for (unsigned ix=0;ix<49;++ix) for (unsigned iz=0;iz<49;++iz) {
        float x=step*(int(ix)-24.5f)-center.x*.5f;
        float z=step*(int(iz)-24.5f)-center.z*.5f;
        float distance=249.875f-(x*nx+z*nz);
        if (distance<.1f || distance>=1000) continue;
        float proj=focus/distance;
        float u=(x*nz-z*nx)*proj;
        if (u < -204 || u>204+(q>0 ? 750*proj : 0)) continue;
        float haze=.00175f*distance;
        float brightness=expf(-haze*haze*haze)*opacity;
        float row=center.y*.5f/step+24.5f, span=121/(proj*step);
        int i0=int(fmaxf(0,ceilf(row-span))),i1=int(fminf(48,floorf(row+span)));
        for (int iy=i0;iy<=i1;++iy) {
            unsigned id=(ix*49+iy)*49+iz;
            float y=(iy-row)*proj*step;
            if (u<=204 && brightness*255>=.5f) {
                const auto& c=palette[unsigned(noise01(id)*65535)%11];
                Vec3 color{c[0]/255.f,c[1]/255.f,c[2]/255.f};
                emit(u-half,u+half,y,half,color,brightness,brightness);
            }
            if (!q) continue;
            float b=noise01(id+117649),b4=b*b*b*b;
            float value=b4+(sqrtf(b)-b4)*(.1f*q);
            float s=value*q*.5f, s2=s*s,s4=s2*s2;
            float length=proj*fminf(750,50*s4*s4*s2);
            if (length<.125f || u-length>204) continue;
            float head=fminf(u,204),tail=fmaxf(-204,u-length);
            auto strength=[&](float pos) { return value*(1.58333333f-1.33333333f*(u-pos)/length); };
            Vec3 col{1-sat,1-sat,1-sat};
            unsigned hue=unsigned(3*noise01(id+235298))%3;
            if (hue==0) col.x=1;
            if (hue==1) col.y=1;
            if (hue==2) col.z=1;
            emit(tail,head,y,.25f,col,strength(tail),strength(head));
        }
    }
}

} // namespace StarField
} // namespace fez
