#pragma once
#include "pad.hpp"

namespace testpad {
inline void arrival(Game& g,unsigned level,unsigned entry) {
    // Reordering independent fixtures must not change watcher reactions.
    g.machines.seed=Mechanisms{}.seed;
    g.newGame();
    g.location=level;
    g.entry=entry;
    g.fez=g.dotDone=g.metElder=g.mailRead=true;
    g.flow.screen=Screen::Play;
    g.page=-1;
    g.pending=0;
    g.reset();
    g.player.pose(Idle);
    g.lockDoor=false;
    g.progress.visit(level);
    // Repeat visits. The atlas tests the first-time conversations.
    g.progress.hints|=(1u<<BlackHoleHelp)|(1u<<FirstBit)|(1u<<Door32Help)|
                       (1u<<Door64Help)|(1u<<FractalHelp)|(1u<<ArchHelp);
}
inline bool reached(const Game& g,char goal,unsigned index) {
    const auto& r=g.room();
    if (goal=='i') return g.taken(index);
    return goal=='d' && g.player.door(r)==int(index) && !g.cinematic() && !g.turning() &&
           !r.pivotObstructs(r.doors[index]) && !g.sealedDoor(index) &&
           (!r.doors[index].passage() || g.nearPassage(index));
}
// Single-room tapes must stay in play throughout. A round trip explicitly
// lists every scene change, including the return to the original room.
struct RouteProgress {
    unsigned level;
    const unsigned* next=nullptr;
    unsigned remaining=0;
    bool advance(const Game& g) {
        if (g.falls || g.player.sinking) return false;
        if (g.location!=level) {
            if (!remaining || g.location!=*next) return false;
            level=*next++;
            --remaining;
        }
        return remaining || g.phase==Playing;
    }
    bool complete(const Game& g,unsigned origin) const {
        return !remaining && g.location==origin && g.phase==Playing;
    }
};
}
