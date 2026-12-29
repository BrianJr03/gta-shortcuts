#include "core/hold.hpp"

#include "core/buttons.hpp"

namespace ol {

bool Hold::update(uint32_t held, uint32_t wanted, uint32_t openers, uint64_t now) {
    if (wanted == 0 || (held & wanted) != wanted) {
        isHeld_ = false;
        isBlocked_ = false;
        return false;
    }
    if (!isHeld_) {
        isHeld_ = true;
        since_ = now;
        /* Then they belong to another shortcut, or turn the pages of a mod's own wheel. */
        const uint32_t others = buttons::r1 | buttons::r3 | buttons::padLeft | openers;
        isBlocked_ = (held & others & ~wanted) != 0;
    }
    /* L1 + R3 opens a menu in some mods, whether they are on the list or not. R1 stays allowed: it goes to the wheel's second page. */
    if ((held & (buttons::r3 | openers) & ~wanted) != 0) {
        isBlocked_ = true;
    }
    return !isBlocked_ && now - since_ >= delay;
}

} // namespace ol
