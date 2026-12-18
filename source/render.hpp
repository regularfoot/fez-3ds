#pragma once
#include "room.hpp"

namespace fez {
struct Panel;
const char* startRenderer(Game& game);
const uint16_t* mapPixels();
bool render(const Game& game, const Panel& panel, float inspect, float depth, bool fullBright=false);
void submitFrame();
void stopRenderer();
void rendererStats(FILE* log);
} // namespace fez
