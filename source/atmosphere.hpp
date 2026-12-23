#pragma once
#include <stdint.h>
#include <math.h>
#include "cloud_field.hpp"

namespace fez {
// Shared by both eyes. Keep the four views alive across camera turns,
// with a separate random stream from physics, puzzle events and rain.
struct Atmosphere {
    CloudField clouds;
    // LiquidHost keeps the break-up of the shore and the five-second
    // shafts alive as the camera moves. Only tick these once per frame.
    struct WaterLight {
        struct Shaft { float x,z,width,length,speed,age; };
        static constexpr unsigned Capacity=32;
        Shaft shafts[Capacity];
        unsigned count=0;
        float spacing=1,clock=0,delta=0;
        uint32_t seed=0x5c123u;
        float random() {
            seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
            return float(seed&65535)/65536.f;
        }
        void reset() {
            count=0;
            spacing=(10+unsigned(12*random()))/16.f;
        }
        void tick(float dt,bool toxic,float radius,float x,float z,float turn) {
            float old=.125f*sinf(.5f*clock);
            clock+=dt;
            if (clock>2*M_PI) clock-=float(2*M_PI);
            // The original adds the difference from the previous tide
            // to the current authored water level, including moving water.
            delta=.125f*sinf(.5f*clock)-old;
            if (toxic) return;
            if (count<Capacity && random()<.03f) {
                auto& s=shafts[count++];
                s={x+radius*(random()-.5f),z+radius*(random()-.5f),
                   .1f+1.15f*random(),2+2*random(),.5f+random(),0};
            }
            if (!count) return;
            float dx=.4f*dt*cosf(turn*float(M_PI/2)),dz=-.4f*dt*sinf(turn*float(M_PI/2));
            for (unsigned i=0;i<count;) {
                auto& s=shafts[i];
                s.age+=dt;
                s.x+=dx*s.speed;
                s.z+=dz*s.speed;
                if (s.age>5) s=shafts[--count];
                else ++i;
            }
        }
    } water;
    struct Ray {
        float x,width,length,opacity,speed,age;
        unsigned layer;
    };
    struct Face { Ray rays[15]; unsigned count=0; };
    Face faces[4];
    struct Neon { float time; unsigned left; bool off; };
    Neon signs[128];
    uint32_t seed=1;
    float flashIn=0;
    unsigned flashes=0;
    bool flash=false,waterfront=false;
    float random() {
        seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
        return float(seed&65535)/65536.f;
    }
    void add(float radius,bool initial) {
        auto& face=faces[unsigned(random()*4)];
        if (face.count==15) return;
        auto& r=face.rays[face.count++];
        r.x=radius*(random()-.5f);
        r.width=.75f+3.25f*random();
        r.length=4+8*random();
        r.opacity=.125f+.375f*random();
        r.layer=unsigned(random()*4);
        r.speed=.25f*(.25f+r.layer*(1.25f/3))*(.25f+1.75f*random());
        r.age=initial ? random()*8 : 0;
    }
    void sunlight(float dt,float radius,unsigned side,bool wide,bool orbit) {
        if (!waterfront) {
            waterfront=true;
            for (auto& f:faces) f.count=0;
            for (unsigned i=0;i<60;++i) add(radius*(wide ? 2 : 1),true);
        }
        if (orbit) { add(2*radius,false); add(2*radius,false); }
        else if (random()<.25f) add(radius,false);
        for (unsigned j=0;j<4;++j) {
            if (!orbit && j!=side) continue;
            auto& f=faces[j];
            for (unsigned i=0;i<f.count;) {
                auto& r=f.rays[i];
                r.age+=dt;
                r.x+=r.speed*dt;
                if (r.age>8) r=f.rays[--f.count];
                else ++i;
            }
        }
    }
    void grid(float dt) {
        if ((flashIn-=dt)>0) return;
        if (!flashes) flashes=2+unsigned(random()*4);
        flashIn=.05f+random()*.2f;
        flash=!flash;
        if (!--flashes) {
            flash=false;
            flashIn=2+2*random();
        }
    }
    bool toggle(unsigned index,float dt) {
        auto& n=signs[index];
        if ((n.time-=dt)>0) return false;
        if (!n.left) n.left=4+unsigned(random()*14);
        bool visible=!n.off;
        n.off=!n.off;
        float t=random()*.45f;
        n.time=t*t;
        if (!--n.left) {
            n.off=false;
            n.time=3+random()*5;
        }
        return visible;
    }
};
} // namespace fez
