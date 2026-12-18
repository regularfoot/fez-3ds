#pragma once

namespace fez {
enum class Label : unsigned {
#define TEXT(id) id,
#define TIP(id) id,
#define GAME(id) id,
#include "labels.inc"
#undef GAME
#undef TEXT
#undef TIP
    None
};
enum class Art : unsigned {
#define ART(id,key,w,h) id,
#include "art.inc"
#undef ART
    Count
};
} // namespace fez
