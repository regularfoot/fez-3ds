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
    const void* find(unsigned level) const {
        for (unsigned i=0;i<used;++i) if (id[i]==level) return slots[i];
        return nullptr;
    }
    bool restore(unsigned level,void* dest) {
        auto* source=find(level);
        if (!source) return false;
        memcpy(dest,source,Size);
        ++hits;
        return true;
    }
    // Never serve a partially decoded atlas, even if a flight is cancelled.
    void* stage(unsigned level) {
        if (!limit || find(level)) return nullptr;
        id[next]=~0u;
        return slots[next];
    }
    void store(unsigned level,const void* source) {
        if (!limit) return;
        memcpy(slots[next],source,Size);
        publish(level);
    }
    void publish(unsigned level) {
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
