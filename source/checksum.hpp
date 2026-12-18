#pragma once
#include <stddef.h>
#include <stdint.h>

namespace fez {
inline uint32_t crc32(const void* bytes,size_t size) {
    auto* p=static_cast<const uint8_t*>(bytes);
    uint32_t hash=0xffffffff;
    for (size_t i=0;i<size;++i) {
        hash^=p[i];
        for (unsigned j=0;j<8;++j)
            hash=(hash>>1)^((hash&1) ? 0xedb88320u : 0u);
    }
    return ~hash;
}
} // namespace fez
