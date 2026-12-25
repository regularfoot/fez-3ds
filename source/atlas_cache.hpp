#pragma once
#include <stdlib.h>
#include <string.h>

namespace fez {
// Optional CPU copies of decoded 1024x1024 atlases. GPU textures remain
// in the existing linear allocation. Smaller heaps keep streaming.
struct AtlasCache {
    static constexpr unsigned MiB=1024*1024, Size=4*MiB, Max=8;
    static constexpr unsigned capacity(unsigned heap) {
        return heap>=84*MiB ? Max : heap>=42*MiB ? 2 : 0;
    }
    void* slots[Max]{};
    unsigned id[Max]{},limit=0,used=0,next=0,hits=0;
    bool initialized=false;
    void reserve(unsigned heap) {
        if (initialized) return;
        initialized=true;
        if (!capacity(heap)) return;
        void* spare=malloc(3*MiB);
        if (!spare) return;
        while (limit<capacity(heap)) {
            void* ptr=malloc(Size);
            if (!ptr) break;
            slots[limit++]=ptr;
        }
        free(spare);
        if (limit<2) release();
    }
    bool restore(unsigned level,void* dest) {
        for (unsigned i=0;i<used;++i) {
            if (id[i]!=level) continue;
            memcpy(dest,slots[i],Size);
            ++hits;
            return true;
        }
        return false;
    }
    void store(unsigned level,const void* source) {
        if (!limit) return;
        memcpy(slots[next],source,Size);
        id[next]=level;
        if (used<limit) ++used;
        next=(next+1)%limit;
    }
    void release() {
        while (limit) free(slots[--limit]);
        used=next=0;
    }
};
}
