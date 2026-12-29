#pragma once

#include "core/shared.hpp"

/*
 * The menu of GTA Sliders. It only looks at the buttons and asks: the program "GTA Sliders.elf" does the work, and the
 * loader brings the two together. Without that program, or with its switch off, the menu never opens.
 */

namespace ol {

void resetBodyMenu();

/* On every reading of the controller. Opens and closes the menu, and returns the buttons to hide from the game. */
uint32_t padForBodyMenu(uint32_t held, uint64_t now);

/* On every render of the HUD, on the render thread like all that follows. `isPlaying`: in the world and not paused. */
void updateBodyMenu(uint32_t held, bool isPlaying, uint64_t now);

bool isBodyMenuOpen();

/* What the menu shows now. */
struct BodyRow {
    char name[40];
    char value[40];
    bool isSlider;
    bool opensPage;
    float from; /* the slider: where 0% and the value are, from 0 to 1 */
    float to;
};

struct BodyPage {
    static constexpr int32_t mostRows = 14;

    const char *title;
    const char *hint;
    const char *text;
    int32_t selected;
    int32_t count;
    BodyRow rows[mostRows];
};

const BodyPage &bodyPage();

} // namespace ol
