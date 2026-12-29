#pragma once

namespace ol::version {

inline constexpr char menuName[] = "GTA Shortcuts";
inline constexpr char menu[] = MS_VERSION;

} // namespace ol::version

namespace ol::files {

/* On the console. */
inline constexpr char folder[] = "/data/mod-shortcuts";
inline constexpr char list[] = "/data/mod-shortcuts/shortcuts.txt";
inline constexpr char log[] = "/data/mod-shortcuts/loader.log";
inline constexpr char previousLog[] = "/data/mod-shortcuts/loader.prev.log";
inline constexpr char lock[] = "/data/mod-shortcuts/loader.lock";
inline constexpr char mods[] = "/data/GTAVI-MODS"; /* of VIModLoader; a mod that is off is not in it */

} // namespace ol::files
