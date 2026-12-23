#pragma once
#include <math.h>
#include <stdint.h>

namespace fez {
// All skies with cloud masks in the game use density 1, an 8 x 8
// stratified distribution around the level. Share phase and parallax
// per band. Both eyes see exactly the same set of visible clouds.
struct CloudField {
    static constexpr unsigned Side=8,Count=Side*Side,MaxMasks=8;
    struct Band { float angle,y; };
    struct Puff {
        float sinPhi,cosPhi,localY,x,y,z,visibility;
        unsigned char layer,mask;
    };
    Puff items[Count]{};
    Band bands[3]{};
    unsigned first=0,masks=0;
    float wind=0,parallax=0,stable=0,lastX=0,lastY=0;
    bool legacy=false;

    void start(unsigned index,unsigned count,float speed,float scroll,bool old,unsigned level) {
        masks=count;
        if (!masks) return;
        first=index;
        legacy=old;
        wind=old ? speed/.13f : speed;
        parallax=old ? 1 : scroll;
        stable=lastX=lastY=0;
        for (auto& b:bands) b={};
        // Isolated from physics, puzzle RNG and the time of frame capture.
        uint32_t seed=0x75bce51du+level*0x9e3779b9u;
        auto sample=[&]() {
            seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
            return (seed&65535)/65536.f;
        };
        float phi0=sample(),y0=sample();
        for (unsigned i=0;i<Count;++i) {
            Puff& p=items[i];
            p.mask=static_cast<unsigned char>(sample()*count);
            float phi=(phi0+(i/Side+sample())/Side)*float(2*M_PI);
            p.sinPhi=sinf(phi); p.cosPhi=cosf(phi);
            float y=y0+(i%Side+sample())/Side;
            p.localY=(y-floorf(y)-.5f)*38.4f;
            p.layer=static_cast<unsigned char>(sample()*3);
            p.visibility=0;
        }
    }

    void tick(float dt,float width,float depth,float across,float height,float span,
              float turn,bool following) {
        if (!masks) return;
        float nx=sinf(turn*float(M_PI/2)),nz=cosf(turn*float(M_PI/2));
        bool track=following && stable>=1;
        stable=following ? fminf(stable+dt,1.f) : 0;
        float dx=track ? (across-lastX)*2.25f/(span+32) : 0;
        float dy=track ? height-lastY : 0;
        lastX=across; lastY=height;
        float drift=dt*(260.f/360.f)*wind*.025f*32/fmaxf(1,span);
        float s[3],c[3];
        for (unsigned i=0;i<3;++i) {
            Band& b=bands[i];
            float follow=1-parallax*(.8f-.2f*i);
            b.angle-=drift*(1-.4f*i)+follow*dx;
            if (fabsf(b.angle)>float(2*M_PI)) b.angle=fmodf(b.angle,float(2*M_PI));
            b.y+=follow*dy;
            s[i]=sinf(b.angle); c[i]=cosf(b.angle);
        }
        float rx=width*.5f+12.8f,rz=depth*.5f+12.8f;
        for (auto& p:items) {
            unsigned i=p.layer;
            float x=rx*(p.sinPhi*c[i]+p.cosPhi*s[i]);
            float z=rz*(p.cosPhi*c[i]-p.sinPhi*s[i]);
            float fade=(x*nx+z*nz<=0) ? 5*dt : -5*dt;
            p.visibility=fminf(1,fmaxf(0,p.visibility+fade));
            if (!p.visibility) continue;
            p.x=x+width*.5f;
            p.z=z+depth*.5f;
            float y=p.localY+bands[i].y-height;
            p.y=height+y-38.4f*floorf((y+19.2f)/38.4f);
        }
    }
};
}

