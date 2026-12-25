#pragma once
#include <stdint.h>

namespace fez {
// The LCD framebuffer is BGR8, column-major. Four pixels span exactly
// three aligned words on ARM11. Retain the red bytes from the left eye.
inline void combineEyes(uint32_t* left,const uint32_t* right,unsigned groups) {
    for (unsigned i=0;i<groups;++i,left+=3,right+=3) {
        left[0]=(left[0]&0x00ff0000u)|(right[0]&0xff00ffffu);
        left[1]=(left[1]&0x0000ff00u)|(right[1]&0xffff00ffu);
        left[2]=(left[2]&0xff0000ffu)|(right[2]&0x00ffff00u);
    }
}
}
