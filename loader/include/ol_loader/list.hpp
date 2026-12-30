#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "core/shared.hpp"

namespace ol::loader {

std::string lower(std::string_view text);

/* The buttons of a text such as "L1 + Square", or 0 when one of them isn't known. */
uint32_t buttonsOf(std::string_view text);

/* Whether what stands after "only with" is on the console. */
using IsThere = std::function<bool(std::string_view what)>;

/* Reads the text of shortcuts.txt. Whatever is not understood is left out rather than refused. */
Note readList(std::string_view text, const IsThere &isThere);

/* The condition of the entry for GTA Sliders. Older versions looked for this file; now it means that GTA Sliders answers and
 * its menu is on, as the file stays behind when GTA Sliders is stopped or the console restarts. */
inline constexpr std::string_view bodyMenuMark = "/data/body-sliders/menu-on";

/* readList with what is true right now. A list without the entry for GTA Sliders gets it here, not in the person's file. */
Note liveList(std::string_view text, bool isBodyMenuOn, const IsThere &isThere);

/* False when the list says "ports = off". */
bool wantsPages(std::string_view text);

/* Whether this is the list that an older version made, without a single change. */
bool isOldDefault(std::string_view text);

/* A path that exists, or the start of a name in the folder of VIModLoader or in one of its folders. */
bool isOnConsole(std::string_view what, const std::string &modsFolder);

} // namespace ol::loader
