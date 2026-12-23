#pragma once
#include <stddef.h>
#include <stdint.h>

namespace fez {
// Room tables span tens of MiB. Keep the same on-disk CRC for manifests,
// settings and journals without eight conditional steps for each byte.
struct CRC32Table {
    uint32_t entries[256]{};
    constexpr CRC32Table() {
        for (unsigned i=0;i<256;++i) {
            uint32_t h=i;
            for (unsigned j=0;j<8;++j)
                h=(h>>1)^((h&1) ? 0xedb88320u : 0u);
            entries[i]=h;
        }
    }
};
inline uint32_t crc32(const void* bytes,size_t size) {
    static constexpr CRC32Table crc{};
    auto* p=static_cast<const uint8_t*>(bytes);
    uint32_t hash=0xffffffff;
    for (size_t i=0;i<size;++i) hash=(hash>>8)^crc.entries[(hash^p[i])&255];
    return ~hash;
}
} // namespace fez
