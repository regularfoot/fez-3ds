#include "lcd_sample.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace fez::probe;

int main(int argc,char** argv) {
    assert(argc==2);
    std::vector<uint8_t> lcd(400*240*3);
    for (unsigned i=0;i<lcd.size();i+=3) {
        lcd[i]=i%251;
        lcd[i+1]=i%149;
        lcd[i+2]=i%199;
    }
    auto put=[&](unsigned x,unsigned y,int b,int g,int r) {
        unsigned i=3*(x*240+239-y);
        lcd[i]=b; lcd[i+1]=g; lcd[i+2]=r;
    };
    put(0,0,240,174,0);
    put(399,239,238,176,2);
    put(390,227,237,174,0);
    put(19,4,64,196,174);
    LcdSample out{};
    auto* f=std::fopen(argv[1],"wb");
    assert(f && std::fwrite(lcd.data(),1,lcd.size(),f)==lcd.size());
    for (unsigned i=0;i<3;++i) {
        unsigned scene=i==0 ? 38 : i==1 ? 95 : 3;
        size_t bytes=out.measure(lcd.data(),scene,4+i,14,i&1,i!=2,i==0);
        assert(bytes==16+2880+(i==2 ? 0 : 12000));
        assert(std::fwrite(&out,1,bytes,f)==bytes);
    }
    assert(std::fclose(f)==0);
}

