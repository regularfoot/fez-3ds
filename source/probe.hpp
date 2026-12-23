#pragma once
#include "room.hpp"
#include <3ds.h>

namespace fez::audio { struct Mix; }
namespace fez::probe {
enum Mode { Off, Capture, Route, Stress, Adventure, Pages, Expedition, Intro, LightCheck, Startup, Rooms, Endings, Gateways, Speed, Glasses, Selectors, Survey, Titles, Grips, ParlorView, InteriorViews, ViewReturn };
#ifdef FEZ_DIAGNOSTICS
void rightStick(unsigned frame,Mode mode,circlePosition& pos);
Mode requested();
void survey(unsigned frame,Game& game);
bool skipDraw(unsigned frame);
bool fresh();
bool boot();
bool journal();
bool reference();
void submitted(const u8* bottomPage);
float depth(unsigned frame, Mode mode);
void keys(unsigned frame, Mode mode, Game& game, u32& down, u32& held);
void record(unsigned frame, Mode mode, const Game& game);
void trackBuffer(const Game& game);
void trackSound(const audio::Mix& msg);
void finish(const Game& game);
bool done(unsigned frame, Mode mode);
#else
// The public build never interprets replay tapes or writes frame dumps.
inline void survey(unsigned,Game&) {}
inline constexpr Mode requested() { return Off; }
inline void rightStick(unsigned,Mode,circlePosition&) {}
inline bool skipDraw(unsigned) { return false; }
inline bool fresh() { return false; }
inline bool boot() { return false; }
inline bool journal() { return false; }
inline bool reference() { return false; }
inline void submitted(const u8*) {}
inline float depth(unsigned,Mode) { return 0; }
inline void keys(unsigned,Mode,Game&,u32&,u32&) {}
inline void record(unsigned,Mode,const Game&) {}
inline void trackBuffer(const Game&) {}
inline void trackSound(const audio::Mix&) {}
inline void finish(const Game&) {}
inline bool done(unsigned,Mode) { return false; }
#endif
} // namespace fez::probe
