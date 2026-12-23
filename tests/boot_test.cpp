#include "boot_screen.hpp"
#include "light_mask.hpp"
#include <cassert>
#include <cstdlib>
#include <vector>
#include <string>

using namespace fez;
int main() {
    // Simulate alternating LCD pages, including skipped progress values.
    constexpr int size=400*240*3;
    std::vector<uint8_t> pixels(size+2,91);
    boot::Display screen{pixels.data()+1,400};
    boot::backdrop(screen);
    std::vector<uint8_t> art(size);
    FILE* input=fopen("build/loading.bgr","rb");
    assert(input && fread(art.data(),1,size,input)==size && fgetc(input)==EOF);
    fclose(input);
    boot::illustration(screen,art.data());
    assert(!memcmp(screen.pixels,art.data(),size));
    for (unsigned i:{0u,1u,9u,14u,46u,50u,75u,100u,3u}) {
        boot::meter(screen,i,art.data());
        auto fresh=art;
        boot::meter({fresh.data(),400},i,art.data());
        assert(!memcmp(screen.pixels,fresh.data(),size));
        char label[8];
        snprintf(label,sizeof(label),"%u%%",i);
        auto labelOnly=art;
        boot::Display expected{labelOnly.data(),400};
        expected.text(boot::meterCenter,214,label,0x14769f);
        expected.text(boot::meterCenter,212,label,0xfffdf1);
        for (int x=0;x<400;++x) {
            const int off=3*(240*x+5);
            assert(!memcmp(screen.pixels+off,labelOnly.data()+off,235*3));
        }
        assert(pixels.front()==91 && pixels.back()==91);
        for (unsigned x=0;x<400;++x) {
            unsigned off=1+3*(240*x+239-237);
            assert((pixels[off+2]>100)==(x<4*i));
        }
        if (const char* path=getenv("FEZ_LCD")) {
            auto* file=fopen((std::string(path)+"/boot-"+std::to_string(i)+".raw").c_str(),"wb");
            assert(file && fwrite(screen.pixels,size,1,file)==1 && fclose(file)==0);
        }
    }
    Vertex v[16]{};
    v[1].x=16; v[5].z=-16; v[9].x=-16; v[13].z=16;
    light::orient(v,4);
    for (unsigned i=0;i<16;++i) {
        unsigned key=i<8 ? 255 : i<12 ? 153 : 77;
        assert(v[i].r==key && v[i].g==key && v[i].b==key);
    }
    // Each movable batch has one bit for the original world normal.
    // Turning the object changes the incident light, turning the view does not.
    constexpr float keys[]={1,1,.6f,.3f};
    for (unsigned side=0;side<4;++side) {
        for (int turns=-4;turns<=4;++turns) {
            Vec3 a{0,turns*float(M_PI/2),0};
            auto face=light::rotateFace((1u<<side)|0x2f0u,a);
            assert(fabsf(light::faceKey(face)-keys[(side+turns)&3])<.00001f);
        }
    }
    assert(light::lerpRgb(0xff001020,0xff204080,.5f)==0xff102850);
    assert(light::lerpRgb(0xff204080,0xff001020,1)==0xff001020);
    Header school{};
    school.ambient=.81f; school.diffuse=.93f;
    light::Basis basis; basis.constant(school);
    light::orient(v,4,basis);
    assert(v[0].r==237 && v[5].r==237 && v[9].r==219 && v[15].r==206);
    Vec3 a=light::ambient(.35f,{31.f/255,245.f/255,1},0,false);
    auto front=light::shadow(a,{1,1,1},0);
    auto left=light::shadow(a,{1,1,1},3);
    assert(front.y>.56f && front.y<.57f && left.y>.27f && left.y<.29f);
    assert(light::shadow(.6f,.63f,.3f)==0 && light::shadow(0,0,1)==0);
    assert(light::shadow(.6f,.63f,1)>0);
    // A non-symmetric synthetic mask catches flips, clipping and wrapping.
    startup::Lights lights{};
    lights.mask[6*16+1]=4;
    light::Stamp dot{-70,100,128};
    std::vector<uint8_t> mask(65536+2,91);
    dot.write(mask.data()+1,lights);
    assert(mask.front()==91 && mask.back()==91);
    auto lit=[&](unsigned x,unsigned y){return mask[1+light::Stamp::offset(x,y)]==255;};
    assert(lit(74,70) && lit(4,170) && !lit(74,185) && !lit(4,69));
    dot={180,-250,127};
    dot.write(mask.data()+1,lights);
    assert(lit(74,70) && !lit(4,170) && mask[0]==91 && mask.back()==91);
    light::Stamp solo{};
    for (unsigned pitch=16;pitch<=32;pitch+=4) {
        solo.pitch=pitch;
        solo.write(mask.data()+1,lights);
        unsigned side=pitch*8,margin=(256-side)/2;
        for (unsigned y=0;y<256;++y) for (unsigned x=0;x<256;++x)
            assert(lit(x,y)==(x>=margin && y>=margin && x<256-margin && y<256-margin &&
                (2*(x-margin)+1)*64/side==10 && (2*(y-margin)+1)*64/side==6));
        assert(mask[0]==91 && mask.back()==91);
    }
    using P=light::PlayerPalette;
    assert(light::playerColor(0xffffffff,P::Sewer)==0xd7e894ff);
    assert(light::playerColor(0x000000ff,P::Sewer)==0x204631ff);
    assert(light::playerColor(0xf8fcf8ff,P::Normal)==0xf8fcf8ff);
    assert(light::playerColor(0xd80008ff,P::Cmy)==0xee008dff);
    assert(light::playerColor(0xa0b088ff,P::Cmy)==0xffffffff);
    assert(light::playerColor(0xd80008ff,P::Lava)==0x9e0005ff);
    assert(light::playerColor(0xf8b018ff,P::Lava)==0xd00100ff);
    assert(light::playerColor(0xa0b088ff,P::Lava)==0x650100ff);
    assert(light::playerColor(0xf8fcf8ff,P::Lava)==0xfe0100ff);
    assert(light::playerColor(0x000000ff,P::Lava)==0x000000ff);
    for (P p:{P::Normal,P::Sewer,P::Lava,P::Cmy})
        for (unsigned a=0;a<256;++a)
            assert((light::playerColor(0xffffff00|a,p)&255)==a);
    puts("OK: boot indicator, clipped player and companion light masks, sewer, lava and CMY player palettes");
}
