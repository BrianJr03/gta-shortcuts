#pragma once

#include "ol/types.hpp"

/* Controller buttons, as the console reports them. */
namespace ol::buttons {

inline constexpr uint32_t l3 = 0x00000002;
inline constexpr uint32_t r3 = 0x00000004;
inline constexpr uint32_t options = 0x00000008;
inline constexpr uint32_t padUp = 0x00000010;
inline constexpr uint32_t padRight = 0x00000020;
inline constexpr uint32_t padDown = 0x00000040;
inline constexpr uint32_t padLeft = 0x00000080;
inline constexpr uint32_t l2 = 0x00000100;
inline constexpr uint32_t r2 = 0x00000200;
inline constexpr uint32_t l1 = 0x00000400;
inline constexpr uint32_t r1 = 0x00000800;
inline constexpr uint32_t triangle = 0x00001000;
inline constexpr uint32_t circle = 0x00002000;
inline constexpr uint32_t cross = 0x00004000;
inline constexpr uint32_t square = 0x00008000;
inline constexpr uint32_t touchpad = 0x00100000;

} // namespace ol::buttons
