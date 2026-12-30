#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "core/shared.hpp"

/* The web pages of mods, which are opened from a phone or a computer at the PS5's address and a port. */

namespace ol::loader {

/* The pages that can be opened right now. A port is 0 while its mod doesn't run. */
struct WebPages {
    std::string address; /* of this PS5 in its network, such as 192.168.1.20; empty: not connected */
    uint16_t sliders = 0;
    uint16_t replay = 0;
    uint16_t viceTuner = 0;

    friend bool operator==(const WebPages &a, const WebPages &b) = default;
};

/* The port in ViceTuner's config.txt, or the one it comes with. */
uint16_t viceTunerPort(std::string_view config);

/* Whether a program on this PS5 listens there. It is only knocked on: nothing is sent. */
bool isListening(uint16_t port);

WebPages findPages(std::string_view viceTunerConfig);

/* Puts them below the mods, unless the list says "ports = off". */
void addPages(Note &note, std::string_view list, const WebPages &pages);

} // namespace ol::loader
