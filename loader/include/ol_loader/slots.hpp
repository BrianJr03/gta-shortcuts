#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

#include "ol_loader/game.hpp"

namespace ol::loader {

/* What the places in the game's data hold that this mod and others change. */
struct Slots {
    uint64_t render = 0;
    uint64_t pad = 0;
    uint64_t script = 0; /* never changed here: other mods refuse a function in it that they don't know */

    friend bool operator==(const Slots &, const Slots &) = default;
};

/* Nothing when one can't be read. */
std::optional<Slots> readSlots(const Game &game);

/*
 * Other mods go in step by step, over many seconds. For a moment one may have a piece of code in a slot that it erases
 * right after, and what goes in then would go on calling it. So this waits until they have all been left alone for long.
 */
class Settling {
  public:
    using milliseconds = std::chrono::milliseconds;

    explicit Settling(milliseconds needed) : needed_(needed) {}

    /* Tell it regularly. `isPlaying`: story mode is up and runs. True once nothing has changed for long enough. */
    bool update(bool isPlaying, const std::optional<Slots> &now, milliseconds passed) {
        const bool isSame = isPlaying && now && now == last_;
        last_ = now;
        quiet_ = isSame ? quiet_ + passed : milliseconds{0};
        return quiet_ >= needed_;
    }

  private:
    milliseconds needed_;
    milliseconds quiet_{0};
    std::optional<Slots> last_;
};

} // namespace ol::loader
