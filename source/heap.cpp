#ifdef __3DS__
#include <3ds.h>

// Older libctru keeps only 32 MiB for linear allocations, which can put
// the regular heap past OS_HEAP_AREA_END in the New 178 MiB layout.
// Keep automatic sizing on Old and leave the remainder for linear memory.
extern "C" {
extern u32 __ctru_heap_size;
void __real___system_allocateHeaps();
void __wrap___system_allocateHeaps() {
    constexpr u32 cap=OS_HEAP_AREA_END-OS_HEAP_AREA_BEGIN;
    if (!envGetHeapSize() && !envGetLinearHeapSize() &&
        osGetMemRegionSize(MEMREGION_APPLICATION)>cap+32*1024*1024) {
        Handle limit;
        if (R_SUCCEEDED(svcGetResourceLimit(&limit,CUR_PROCESS_HANDLE))) {
            ResourceLimitType field=RESLIMIT_COMMIT;
            s64 total=0,used=0;
            if (R_SUCCEEDED(svcGetResourceLimitLimitValues(&total,limit,&field,1)) &&
                R_SUCCEEDED(svcGetResourceLimitCurrentValues(&used,limit,&field,1)) &&
                total-used>cap+32*1024*1024) __ctru_heap_size=cap;
            svcCloseHandle(limit);
        }
    }
    __real___system_allocateHeaps();
}
}
#endif
