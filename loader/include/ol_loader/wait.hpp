#pragma once

#include <cstdint>
#include <optional>

#include "ol_loader/game.hpp"
#include "ol_loader/slots.hpp"

namespace ol::loader {

/* Waits for the game to start and for every check to pass, for as long as it takes. A game that does not fit is left
 * alone until it closes. Only reads the game. */
Game waitForGame();

/* Waits until story mode is up and no other mod has changed the game for that long. Injecting while the game is still
 * bringing up its main loop can leave it on a black screen. Returns what the slots hold, or nothing when the game closed
 * before. Only reads the game. */
std::optional<Slots> waitForQuiet(const Game &game, std::chrono::seconds quiet);

} // namespace ol::loader
