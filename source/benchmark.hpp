#pragma once
#include <stdint.h>
#include <stdio.h>
namespace fez {
struct Game;
namespace bench {
#ifdef FEZ_PHYSICS_TEST
bool fullRiftPass();
void focus(Game& g);
void effects(bool composed,unsigned visible,unsigned quads);
void summary();
#else
inline bool fullRiftPass() { return false; }
#endif
enum Segment { Simulation,Sound,Setup,Sky,Terrain,Residents,Environment,Collectibles,
               Contact,PlayerSprite,Shadows,Liquid,Rain,Grade,Prizes,Effects,Submit,SegmentCount };
#ifdef FEZ_DIAGNOSTICS
// Compare the same input sequence in the same process, without opening a
// save slot. Timings are kept in RAM until the last frame has finished.
void reset(bool enabled);
void input(unsigned frame,Game& g,uint32_t& down,uint32_t& held);
float slider();
bool reference();
unsigned samples();
bool stop(unsigned frame);
bool mark(unsigned frame,char (&name)[32]);
void split(Segment segment);
void wait();
void begin();
void end(bool stereo,unsigned samples);
void report(FILE* out);
void overlap(unsigned waitMicroseconds);
void geometry(unsigned triangles,unsigned calls);
#else
inline bool reference() { return false; }
inline unsigned samples() { return 0; }
inline void geometry(unsigned,unsigned) {}
inline void overlap(unsigned) {}
inline void split(Segment) {}
#endif
}
}
