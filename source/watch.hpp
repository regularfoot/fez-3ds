#pragma once
#include <stdint.h>
namespace fez {
struct Game;
namespace watch {
// Only the main thread touches Game. The monitor receives a packed copy of
// the context, so it never needs the game, sound or graphics locks.
enum Stage : uint32_t {
    Idle, Input, Update, Sound, Save, Lower, WaitGPU, Scene, DrawLeft, DrawRight, Submit,
    Trace, Film, Geometry, Lighting, ResolveLeft, ResolveRight, Combine, Swap, WaitLCD, StageCount
};
void start(bool test);
void mark(Stage stage,const Game& g);
void frame(unsigned index);
void stop();
}
}
