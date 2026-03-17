#pragma once
#include <stdint.h>

namespace ui {

enum Screen : uint8_t {
    SCREEN_STATUS = 0,
    SCREEN_CONFIG = 1,
    SCREEN_TEST   = 2,
};

void init();
void update();

void setScreen(Screen scr);
Screen getScreen();

void setDirty();   // Force full redraw on next update

} // namespace ui
