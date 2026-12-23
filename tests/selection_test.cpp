#include "selection.hpp"
#include <cassert>
#include <initializer_list>
#include <cstdio>

using namespace fez;
static bool near(float a,float b) { return fabsf(a-b)<.00001f; }

int main() {
    MenuSelector m{};
    m.target={200,100,98,14};
    m.advance(0);
    assert(m.rect.present() && m.rect.y==100);
    m.target={210,120,168,34};
    MenuSelector late=m;
    m.advance(1);
    assert(near(m.rect.x,203) && near(m.rect.y,106));
    assert(near(m.rect.w,119) && near(m.rect.h,20));
    m.advance(2);
    late.advance(3);
    assert(near(m.rect.y,late.rect.y) && near(m.rect.h,late.rect.h));
    assert(near(m.rect.y,113.14f));
    m.target={200,100,98,14};
    m.advance(1);
    assert(m.rect.y<113.14f && m.rect.y>106);
    m.advance(90);
    assert(m.rect.x==200 && m.rect.y==100 && m.rect.w==98 && m.rect.h==14);
    m.target={};
    m.advance(1);
    assert(!m.rect.present());

    // First displayed pose after Right, in cube-local coordinates. The
    // four layers have different phases even within the same 17 ms tick.
    constexpr float firstX[2][4]={{-1.440102f,-1.269466f,-1.018367f,-.681597f},
                                   {-.807288f,-.563523f,-.204811f,.276290f}};
    constexpr float firstZ[2][4]={{3.925549f,4.084704f,4.227355f,4.208977f},
                                   {4.057567f,4.274597f,4.469121f,4.444060f}};
    for (unsigned f=1;f<=2;++f) {
        CubeSelector selector{};
        selector.move(1,f==1 ? 3 : 2);
        selector.advance(.017f);
        for (unsigned j=0;j<4;++j) {
            auto p=selector.layer(f,1,j,0);
            assert(near(p.x,firstX[f-1][j]) && near(p.z,firstZ[f-1][j]));
        }
        int n=f==1 ? 3 : 2;
        float pitch=f==1 ? 1.75f : 2.5f;
        for (int dir:{1,-1,n,-n}) {
            unsigned start=dir<0 ? -dir : 0,end=start+dir;
            CubeSelector c{};
            auto first=c.layer(f,start,0,0);
            auto goal=c.layer(f,end,0,0);
            c.move(dir,n);
            auto a=c.layer(f,end,0,0);
            assert(near(a.x,first.x) && near(a.y,first.y) && near(a.z,3.5625f));
            assert(near(fabsf(goal.x-a.x)+fabsf(goal.y-a.y),pitch));
            c.advance(.05f); // sin(pi/6) = 1/2, edge-on
            auto b=c.layer(f,end,0,0);
            assert(near(b.x,(a.x+goal.x)/2) && near(b.y,(a.y+goal.y)/2));
            assert(near(b.cosine,0) && near(b.sine,dir<0 ? -1.f : 1.f));
            assert(near(b.z,3.5625f+(f==1 ? 11 : 15)/16.f));
            for (unsigned j=1;j<4;++j) {
                auto p=c.layer(f,end,j,0);
                assert(p.radius<b.radius && p.z<b.z);
                assert(fabsf(goal.x-p.x)+fabsf(goal.y-p.y)<.5f*pitch);
                b=p;
            }
            c.advance(.104f);
            auto z=c.layer(f,end,0,0);
            assert(c.elapsed==CubeSelector::Duration && z.x==goal.x && z.y==goal.y);
            assert(near(z.z,a.z) && near(z.cosine,1) && near(z.sine,0));
            assert(c.layer(f,end,0,.2f).radius>z.radius);
        }
    }
    puts("OK: menu interpolation, dropped frames, reversal and 4 wire layers on both cube faces");
}
