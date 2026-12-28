#pragma once
#include "room.hpp"

namespace fez {
// Measure an interval between two successful top-screen acquisitions.
// The previous submission can overlap the next update. The final wait
// also includes LCD sync, so it is not a measurement of GPU time alone.
struct FrameGaps {
    struct Sample {
        Vec3 pos;
        unsigned frame;
        uint8_t side,samples;
        bool airborne,stereo;
    };
    struct RoomStats {
        unsigned frames=0,late=0,missed=0,blanks=0;
        unsigned draw=0,update=0,wait=0;
        unsigned lower=0,sync=0;
        Sample worst{};
    } rooms[LocationCount]{};
    Sample last{};
    unsigned scene=0;
    uint32_t refresh=0;
    uint64_t acquired=0,submitted=0;
    bool paired=false,dirty=false;

    void interrupt() { paired=false; }

    static bool playing(const Game& g) {
        // The collision basis can finish turning several frames before
        // the camera settles. Exclude the whole arc from the running sample.
        return g.flow.screen==Screen::Play && g.phase==Playing && !g.cinematic() &&
            !g.flow.tileTurning() && !g.sight.active && !g.turning() &&
            g.viewTurn==0 && g.machines.turn==0;
    }

    void begin(const Game& g,unsigned frame,uint32_t counter,uint64_t waiting,uint64_t now,
               uint64_t lowerStart=0,uint64_t synced=0) {
        if (g.location>=LocationCount || !playing(g)) { interrupt(); return; }
        uint32_t elapsed=counter-refresh;
        if (paired && scene==g.location && elapsed && elapsed<=300 && submitted>=acquired &&
            waiting>=submitted && now>=waiting && now-acquired<=UINT32_MAX) {
            auto& row=rooms[scene];
            ++row.frames;
            dirty=true;
            if (elapsed>1) {
                ++row.late;
                row.missed+=elapsed-1;
                if (elapsed>row.blanks || (elapsed==row.blanks &&
                    now-acquired>uint64_t(row.draw)+row.update+row.wait)) {
                    row.blanks=elapsed;
                    row.draw=unsigned(submitted-acquired);
                    row.update=unsigned(waiting-submitted);
                    row.wait=unsigned(now-waiting);
                    // Attribute sub-intervals only to the same worst frame.
                    row.lower=lowerStart>=submitted && lowerStart<=waiting ? unsigned(waiting-lowerStart) : 0;
                    row.sync=synced>=waiting && synced<=now ? unsigned(synced-waiting) : 0;
                    row.worst=last;
                }
            }
        }
        const auto& p=g.player;
        if (p.hanging>=0 || p.climbing>=0 || (p.grounded && p.speed==0)) {
            interrupt();
            return;
        }
        scene=g.location;
        paired=true;
        refresh=counter;
        acquired=now;
        last={p.pos,frame,uint8_t(g.room().side),0,!p.grounded,false};
    }

    void end(uint64_t now,bool stereo,unsigned samples) {
        submitted=now;
        last.stereo=stereo;
        last.samples=uint8_t(samples);
    }

    // At most one row per room, written only after leaving gameplay.
    void report(FILE* out,unsigned ticksPerSecond) const {
        auto us=[&](unsigned ticks){return unsigned(uint64_t(ticks)*1000000/ticksPerSecond);};
        for (unsigned i=0;i<LocationCount;++i) {
            const auto& r=rooms[i];
            if (!r.frames) continue;
            if (!r.late) {
                fprintf(out,"scene=%s frames=%u late=0 missed=0\n",sceneFiles[i],r.frames);
                continue;
            }
            const auto& p=r.worst;
            fprintf(out,"scene=%s frames=%u late=%u missed=%u worstBlanks=%u frame=%u "
                "side=%u xyz=%.2f,%.2f,%.2f air=%u stereo=%u aa=%u drawUs=%u updateUs=%u waitUs=%u "
                "lowerUs=%u syncUs=%u queueUs=%u\n",
                sceneFiles[i],r.frames,r.late,r.missed,r.blanks,p.frame,unsigned(p.side),p.pos.x,p.pos.y,p.pos.z,
                unsigned(p.airborne),unsigned(p.stereo),unsigned(p.samples),us(r.draw),us(r.update),us(r.wait),
                us(r.lower),us(r.sync),us(r.wait-r.sync));
        }
    }
};
} // namespace fez
