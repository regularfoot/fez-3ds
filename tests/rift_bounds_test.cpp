#include "rift_bounds.hpp"
#include <cassert>
#include <cstdio>

int main() {
    fez::RiftBounds stars{};
    stars.reset();
    stars.box[0].include({-12,-1,-8,2});
    stars.box[1].include({-5,-2,-2,1});
    stars.box[5].include({1,1,3,7});
    stars.box[6].include({-8,0,-5,1}); // connects two earlier rectangles
    stars.box[15].include({11,-1,12,1}); // outside both eyes
    stars.pack(10,6,.25f);
    assert(stars.count==2);
    for (int x=-40;x<=40;++x) for (int y=-24;y<=24;++y) {
        unsigned hits=0;
        for (unsigned i=0;i<stars.count;++i) {
            auto a=stars.box[i];
            assert(a.l>=-10 && a.r<=10 && a.b>=-6 && a.t<=6);
            hits+=x>=4*a.l && x<=4*a.r && y>=4*a.b && y<=4*a.t;
        }
        assert(hits==unsigned((x<=-7 && y>=-9 && y<=9) || (x>=3 && x<=13 && y>=3)));
    }
    stars.reset();
    for (unsigned i=0;i<16;++i) stars.box[i].include({float(i),0,i+.5f,1});
    stars.pack(16,6,.1f);
    assert(stars.count==16);
    stars.reset();
    stars.pack(16,6,.1f);
    assert(!stars.count);
    puts("OK: disjoint star passes, stereo padding, clipped and empty bounds");
}
