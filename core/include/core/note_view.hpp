#pragma once

#include "core/shared.hpp"

/* Draws the note into the movie of the game's HUD. Only from the render thread. */

namespace ol {

void resetNoteView();

/* The movie is gone, with everything in it. */
void dropNoteView();

/* On every render of the HUD. `now` in microseconds. */
void renderNote(const Note &note, bool isShown, uint64_t now);

} // namespace ol
