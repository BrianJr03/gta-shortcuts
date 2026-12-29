#pragma once

#include "ol/types.hpp"

namespace ol {

/* True from the moment the player can play until the next loading screen. */
bool isInPlay();

/* Microseconds since the game started, or 0 without a clock. */
uint64_t clockMicroseconds();

} // namespace ol
