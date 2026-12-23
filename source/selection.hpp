#pragma once
#include <math.h>

namespace fez {
// LCD coordinates, independent of the language and line count.
struct MenuBox {
    float x=0,y=0,w=0,h=0;
    bool present() const { return w>0 && h>0; }
};

struct MenuSelector {
    MenuBox rect{},target{};
    void advance(unsigned ticks) {
        if (!rect.present() || !target.present()) { rect=target; return; }
        // One 30% step per update, also when a late frame spans multiple
        // game ticks. Reversing direction starts from the current extent.
        while (ticks--) {
            auto approach=[](float& value,float goal) {
                value+=.3f*(goal-value);
                if (fabsf(goal-value)<1.f/64) value=goal;
            };
            approach(rect.x,target.x); approach(rect.y,target.y);
            approach(rect.w,target.w); approach(rect.h,target.h);
        }
    }
};

// The cube has two independently selectable faces. A move flips four
// nested wire frames around the local vertical or horizontal axis.
struct CubeSelector {
    static constexpr float Duration=.15f;
    float elapsed=Duration;
    int dx=0,dy=0;
    void move(int direction,int columns) {
        dx=direction%columns;
        dy=direction/columns;
        elapsed=0;
    }
    void advance(float dt) { elapsed=fminf(Duration,elapsed+dt); }
    struct Layer {
        float x,y,z,radius,cosine,sine;
    };
    Layer layer(unsigned face,unsigned slot,unsigned index,float clock) const {
        constexpr float pi=3.14159265358979323846f;
        int n=face==1 ? 3 : 2;
        float pitch=(face==1 ? 28 : 40)/16.f;
        float size=(face==1 ? 22 : 30)/16.f;
        float start=(face==1 ? 36 : 44)/16.f-4;
        float u=elapsed/Duration;
        // The original applies the easing successively inside the loop.
        for (unsigned j=0;j<=index;++j) u=sinf(u*pi*.5f);
        float x=start+(int(slot)%n-dx*(1-u))*pitch;
        float y=-start-(int(slot)/n-dy*(1-u))*pitch;
        float wave=1+.1f*sinf(clock*5)/(index+1);
        float r=.625f*size*(.95f-.05f*index)*wave;
        float a=elapsed<Duration ? u*pi : 0;
        return {x,y,3.5625f+size*.5f*sinf(a),r,cosf(a),sinf(a)*(dx+dy)};
    }
};
} // namespace fez
