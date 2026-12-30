#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "core/shared.hpp"

/* Buttons that a person changed in a mod itself. The mods keep them in files of their own, which are only read here. */

namespace ol::loader {

/* The text of a file on the console, or nothing when it isn't there. */
using ReadFile = std::function<std::optional<std::string>(const char *path)>;

/* What the mods have saved. Empty: not known, so the list says it. */
struct SavedButtons {
    std::string replay;          /* GTA Replay, once Mission Replay: "L1 + Square" */
    std::string openLeonidaMenu;
    std::string kerosene;
    std::string emotes;

    struct Power {
        std::string_view row; /* its name in the list, in small letters; empty: opens the mod's menu */
        std::string buttons;
    };
    static constexpr int32_t mostPowers = 8;
    Power superGta[mostPowers];

    friend bool operator==(const SavedButtons &a, const SavedButtons &b);
};

/* The number behind "key=" in an ini file. */
std::optional<int32_t> iniNumber(std::string_view text, std::string_view key);

SavedButtons readSaved(const ReadFile &read);

/* Puts them in place of what the list says, in the rows with the names that the first list gives these mods. Also finds out
 * which buttons open a menu together with those that show the note. */
void applySaved(Note &note, const SavedButtons &saved);

} // namespace ol::loader
