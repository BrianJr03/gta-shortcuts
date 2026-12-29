#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/shared.hpp"

/* Brings the menu in the game together with GTA Sliders, a program of its own on the same PS5. */

namespace ol::loader {

/* What GTA Sliders answers on /menu. Nothing when any of it is not as expected. */
std::optional<BodyState> readBody(std::string_view text);

/* The address on GTA Sliders for what the menu asks, or an empty text. */
std::string pathOf(BodyAsk what, const int32_t (&numbers)[3]);

class BodyLink {
  public:
    explicit BodyLink(SharedBlock &block) : block_(block) {}

    /* Does what the menu asks for, and brings it the state once in a second. Call it all the time. */
    void poll(uint64_t milliseconds);

    [[nodiscard]] bool isOn() const { return given_.isOn != 0; }

  private:
    void refresh(bool isForced);

    SharedBlock &block_;
    BodyState given_ = {};
    uint64_t nextRefresh_ = 0;
    uint32_t done_ = 0;
};

} // namespace ol::loader
