#pragma once
#include "room.hpp"

namespace fez {
struct Panel;
const char* startRenderer(Game& game);
const uint16_t* mapPixels();
bool render(const Game& game, const Panel& panel, float inspect, float depth, bool fullBright, bool adaptive);
void submitFrame(const Game& game);
unsigned screenSamples();
void stopRenderer();
void rendererStats(FILE* log);
#ifdef FEZ_DIAGNOSTICS
constexpr unsigned ViewReturnFrames=736;
void resetProbeViews();
void recordViewTiming(unsigned frame,uint64_t readbackTicks);
#endif
} // namespace fez
