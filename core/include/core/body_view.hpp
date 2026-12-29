#pragma once

#include "ol/types.hpp"

/* Draws the menu of GTA Sliders into the movie of the game's HUD. Only from the render thread. */

namespace ol {

void resetBodyView();

/* The movie is gone, with everything in it. */
void dropBodyView();

/* On every render of the HUD, after updateBodyMenu. */
void renderBodyMenu(uint64_t now);

} // namespace ol
