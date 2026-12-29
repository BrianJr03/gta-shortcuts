#pragma once

#include "ol/types.hpp"

namespace ol {

/* Decides from the buttons whether the note is wanted. */
class Hold {
  public:
    static constexpr uint64_t delay = 200'000; /* microseconds; a tap on L1 changes the weapon */

    /* `wanted` are the buttons that show the note. Any of `openers` with them opens a menu instead. */
    bool update(uint32_t held, uint32_t wanted, uint32_t openers, uint64_t now);

  private:
    uint64_t since_ = 0;
    bool isHeld_ = false;
    bool isBlocked_ = false; /* until the buttons are released */
};

} // namespace ol
