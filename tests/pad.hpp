#pragma once
#include "room.hpp"

namespace testpad {
using namespace fez;
enum Pad : unsigned short { A=1,B=2,Select=4,Start=8,Right=16,Left=32,Up=64,Down=128,
                            R=256,L=512,X=1024,Y=2048,View=16384 };
inline Input decode(unsigned held,unsigned last) {
    unsigned down=held&~last;
    Input in{};
    in.move=(held&Right) ? 1 : (held&Left) ? -1 : 0;
    in.climb=(held&Up) ? 1 : (held&Down) ? -1 : 0;
    in.jump=down&A;
    in.jumpHeld=held&A;
    in.back=down&B;
    in.interact=down&X;
    in.interactHeld=held&X;
    in.inventory=down&Y;
    in.map=down&Select;
    in.start=down&Start;
    in.view=down&View;
    in.drop=in.jump && (held&Down);
    in.turn=(down&R) ? 1 : (down&L) ? -1 : 0;
    in.code=(down&A) ? 64 : (down&R) ? 32 : (down&L) ? 16 : (down&Right) ? 8 :
            (down&Left) ? 4 : (down&Down) ? 2 : (down&Up) ? 1 : 0;
    return in;
}
}
