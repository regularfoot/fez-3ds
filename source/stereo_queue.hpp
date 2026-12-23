#pragma once
#include <3ds.h>
#include <citro3d.h>

// GX_BindQueue has no getter. Remember the public queue selected by
// citro3d so we can restore it after recording the first eye. No changes
// to the library's entries, callback or display-transfer bookkeeping.
extern "C" void __real_GX_BindQueue(gxCmdQueue_s* queue);

namespace fez {
struct StereoQueue {
    gxCmdEntry_s entries[16]{};
    gxCmdQueue_s first{};
    gxCmdQueue_s* output=nullptr;
    unsigned submitted=0,partial=0,frames=0;
    bool bound=false,running=false;
    u32* base=nullptr;

    // FrameBegin has waited for both transfers. Left colour/depth clear
    // and left lists go to a private queue without a display callback.
    // GPU-visible memory is either immutable or indexed by eye.
    void begin(bool enabled) {
        submitted=partial=0;
        if (!enabled || !output || output->numEntries) return;
        first.entries=entries;
        first.maxEntries=sizeof(entries)/sizeof(entries[0]);
        gxCmdQueueClear(&first);
        GPUCMD_GetBuffer(&base,nullptr,nullptr);
        __real_GX_BindQueue(&first);
        bound=true;
    }
    void start() {
        if (!running && first.numEntries) {
            gxCmdQueueRun(&first);
            running=true;
        }
    }
    // A flush makes the completed prefix immutable. The remainder of
    // the left eye is appended to the same GX queue in order.
    void submitPrefix(u8 flags) {
        if (!bound) return;
        C3D_FrameSplit(flags);
        u32* rest;
        GPUCMD_GetBuffer(&rest,nullptr,nullptr);
        partial=unsigned(rest-base);
        start();
    }
    void handoff() {
        if (!bound) return;
        __real_GX_BindQueue(output);
        bound=false;
        start();
        ++frames;
    }
    void complete() {
        if (bound) handoff();
        if (!running) return;
        // The two eyes share a depth buffer. The second clear, draw and
        // both display transfers stay queued until the first is retired.
        u64 begin=svcGetSystemTick();
        gxCmdQueueWait(&first,-1);
        gxCmdQueueStop(&first);
        submitted=unsigned((svcGetSystemTick()-begin)*1000000/SYSCLOCK_ARM11);
        running=false;
    }
};
static StereoQueue stereoQueue;
} // namespace fez

extern "C" void __wrap_GX_BindQueue(gxCmdQueue_s* queue) {
    fez::stereoQueue.output=queue;
    __real_GX_BindQueue(queue);
}
