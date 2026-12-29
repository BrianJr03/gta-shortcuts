#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "core/shared.hpp"

namespace ol::loader {

/* Whether what stands after "only with" is on the console. */
using IsThere = std::function<bool(std::string_view what)>;

/* Reads the text of shortcuts.txt. Whatever is not understood is left out rather than refused. */
Note readList(std::string_view text, const IsThere &isThere);

/* Whether this is the list that an older version made, without a single change. */
bool isOldDefault(std::string_view text);

/* A path that exists, or the start of a name in the folder of VIModLoader or in one of its folders. */
bool isOnConsole(std::string_view what, const std::string &modsFolder);

} // namespace ol::loader
