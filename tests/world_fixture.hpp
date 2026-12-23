#pragma once
#include "room.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
using namespace fez;
Game g;

void load(const char* root) {
    assert(gomez.load(root));
    auto file=[&](const char* name) {
        auto* f=std::fopen((std::string(root)+"/"+name+".bin").c_str(),"rb");
        if (!f) std::fprintf(stderr,"Missing %s\n",name);
        assert(f);
        return f;
    };
    for (unsigned l=0;l<LocationCount;++l) {
        auto* f=file(sceneFiles[l]);
        if (!g.levels[l].read(f)) {
            std::fprintf(stderr,"Bad level %s\n",sceneFiles[l]);
            std::abort();
        }
        assert(g.levels[l].info.location==l);
        std::fclose(f);
    }
    auto* f=file("story");
    assert(g.story.read(f));
    std::fclose(f);
    assert(g.linked());
}

inline void begin(unsigned l,unsigned portal=0) {
    g.location=l;
    g.entry=portal;
    g.fez=g.dotDone=g.metElder=g.mailRead=true;
    g.flow.screen=Screen::Play;
    g.page=-1;
    g.pending=0;
    g.reset();
    g.player.pose(Idle);
    g.lockDoor=false;
}

}
