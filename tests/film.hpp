#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace capture {

inline void require(bool ok,const char* message) {
    if (!ok) { std::fprintf(stderr,"%s\n",message); std::exit(1); }
}

// Upper LCD. Each run stores BGR and the pixel count minus one.
// In framebuffer order the bottom of each column comes first.
struct View {
    static constexpr unsigned pixels=400*240;
    uint8_t video[pixels*3];
    void read(FILE* input,bool skip=false) {
        uint32_t n=0;
        require(std::fread(&n,4,1,input)==1 && n>0 && n<=pixels,"Missing framebuffer length");
        if (skip) {
            require(std::fseek(input,4*n,SEEK_CUR)==0,"Skip framebuffer");
            return;
        }
        static uint32_t runs[pixels];
        require(std::fread(runs,4,n,input)==n,"Missing framebuffer data");
        unsigned pos=0;
        for (unsigned i=0;i<n;++i) {
            uint32_t v=runs[i];
            unsigned count=(v>>24)+1;
            require(pos+count<=pixels,"Invalid framebuffer RLE");
            while (count--) {
                for (unsigned ch=0;ch<3;++ch) video[3*pos+ch]=uint8_t(v>>(ch*8));
                ++pos;
            }
        }
        require(pos==pixels,"Short framebuffer RLE");
    }
};

} // namespace capture
