#pragma once

/* Tells real play apart from loading, including the flyover shown before the player appears. The
 * result is isInPlay(). */

namespace ol {

void resetPlay();

/* Call on every render of the HUD. */
void updatePlay();

} // namespace ol
