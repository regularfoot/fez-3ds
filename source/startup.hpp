#pragma once
#include "packed.hpp"
#include "checksum.hpp"

namespace fez::startup {
// One-bit, 16 trixels per world unit. The importer takes this from the
// owner's copy and records which levels really request the player light.
struct Lights {
    uint8_t mask[128*128/8]{};
    bool enabled[LocationCount]{};
    bool lit(unsigned x,unsigned y) const {
        return x<128 && y<128 && ((mask[16*y+x/8]>>(x%8))&1);
    }
};

// Only the tables used by Room::read are packed. The game still streams
// geometry from the original per-room files starting at room.meshOffset.
class Bundle {
    struct Header { char magic[4]; uint32_t count,tableCRC,maskCRC; };
    struct Entry { uint32_t size,checksum,halo; };
    static_assert(sizeof(Header)==16 && sizeof(Entry)==12);
    Entry table[LocationCount];
    FILE* file=nullptr;
    void* scratch=nullptr;
    unsigned next=0;
public:
    Bundle()=default;
    Bundle(const Bundle&)=delete;
    Bundle& operator=(const Bundle&)=delete;
    ~Bundle() { close(); }
    void close() {
        if (file) fclose(file);
        file=nullptr;
        free(scratch);
        scratch=nullptr;
    }
    bool open(FILE* input,Lights& lights) {
        file=input;
        Header h{};
        if (!file || fread(&h,sizeof(h),1,file)!=1 || memcmp(h.magic,"F3B1",4) ||
            h.count!=LocationCount || fread(table,sizeof(table),1,file)!=1 ||
            crc32(table,sizeof(table))!=h.tableCRC ||
            fread(lights.mask,sizeof(lights.mask),1,file)!=1 ||
            crc32(lights.mask,sizeof(lights.mask))!=h.maskCRC) return false;
        unsigned capacity=0;
        for (unsigned i=0;i<LocationCount;++i) {
            const auto& e=table[i];
            if (!e.size || e.size>2*1024*1024 || e.halo>1) return false;
            lights.enabled[i]=e.halo;
            if (e.size>capacity) capacity=e.size;
        }
        // One temporary allocation on the ordinary heap, released before
        // allocating GPU meshes. Avoid both per-level churn and stack use.
        scratch=malloc(capacity);
        return scratch!=nullptr;
    }
    bool read(unsigned i,Room& room) {
        if (!file || !scratch || i!=next || i>=LocationCount) return false;
        const auto& e=table[i];
        if (!packed::read(file,scratch,e.size) || crc32(scratch,e.size)!=e.checksum) return false;
        FILE* bytes=fmemopen(scratch,e.size,"rb");
        if (!bytes) return false;
        bool ok=room.read(bytes) && room.info.location==i && room.meshOffset==long(e.size);
        fclose(bytes);
        if (!ok) return false;
        if (++next==LocationCount) {
            if (fgetc(file)!=EOF || ferror(file)) return false;
            close();
        }
        return true;
    }
};
} // namespace fez::startup
