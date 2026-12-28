#pragma once
#include <stdint.h>

namespace fez {
// Only the upper LCD is a render target. The lower page is presented
// independently when it is writable. GPU events can wake this wait too.
template<class Count,class Wait>
inline void waitForTopRefresh(Count top,Wait wait) {
    const uint32_t previous=top();
    while (top()==previous) wait();
}

// Return at most once per upper LCD refresh. Keep FEZ's
// original fixed tick for collisions and controller tapes. Count missed
// refreshes instead of rounding an LCD interval to whole milliseconds.
struct FrameClock {
    uint32_t previous=0;
    unsigned steps=1;
    bool started=false;
    // Called after FrameBegin, including any stall on the previous GPU list.
    bool needsSecondBlank(uint32_t refresh) const {
        return started && uint32_t(refresh-previous)==1;
    }
    void sync(uint32_t refresh) {
        uint32_t elapsed=refresh-previous;
        previous=refresh;
        steps=!started || !elapsed ? 1 : elapsed>6 ? 6 : unsigned(elapsed);
        started=true;
    }
};

// Frame preparation includes the uncovered wait for the first eye.
// The completed output queue supplies the remaining GPU time. Avoid
// treating isolated audio or level-load stalls as sustained GPU load.
struct SampleBudget {
    unsigned level=4,slow=0,spare=0,cooldown=0;
    unsigned key=~0u;
    void reset(unsigned view) {
        key=view;
        level=4;
        slow=spare=cooldown=0;
    }
    static constexpr float targetMs=15.9f;
    unsigned update(unsigned view,float cpu,float gpu,float limitMs=targetMs) {
        if (key!=view) {
            reset(view);
            return level;
        }
        if (!(cpu>0 && gpu>0)) return level;
        float busy=cpu+gpu;
        if (cooldown) --cooldown;
        // A single late frame (texture upload, cache miss) is not a trend.
        // GPU cost must be significant for fewer samples to help.
        if (busy>limitMs && gpu>2.f && level>1) {
            spare=0;
            if (++slow>=3) {
                level/=2;
                slow=0;
                cooldown=180;
            }
        } else {
            if (slow) --slow;
            if (level<4 && !cooldown && cpu+2*gpu<13.f) {
                if (++spare>=90) {
                    level*=2;
                    spare=0;
                }
            } else spare=0;
        }
        return level;
    }
};

// Preserve the settled side view while the far more expensive perspective
// pass runs. The timing values describe the previous submission. Never
// charge the first frame back in either projection for the other one's GPU.
struct ViewBudget {
    SampleBudget normal,glasses;
    bool previous=false;
    unsigned returning=0;

    void reset() {
        normal.reset(~0u); glasses.reset(~0u);
        previous=false;
        returning=0;
    }

    unsigned update(unsigned view,bool first,float cpu,float gpu) {
        if (normal.key!=view) {
            normal.reset(view);
            glasses.reset(view);
            previous=first;
            returning=0;
            return normal.level;
        }
        auto& current=first ? glasses : normal;
        if (first!=previous) {
            previous=first;
            current.slow=0;
            // A just-restored view can spend the usual CPU margin on cold
            // caches. For the first eight samples use the full LCD interval.
            // Three actual overruns still lower the resolution immediately.
            returning=first ? 0u : 8u;
            return current.level;
        }
        float limit=SampleBudget::targetMs;
        if (returning && cpu>0 && gpu>0) {
            --returning;
            limit=1000.f/60;
        }
        return current.update(view,cpu,gpu,limit);
    }
};
} // namespace fez

