#pragma once
#include "cpz_protocol.h"
#include <cstdint>

namespace cpz {

enum class UiAction {
    none,
    baud,
    mirror,
    theme,
    console,
};

struct UiView {
    bool light = false;
    bool linked = false;
    bool console_ok = true;
    LinkMode mode = LinkMode::KEYBOARD;
    uint32_t baud = 921600;
    uint32_t frames_rx = 0;
    uint32_t crc_errors = 0;
    uint32_t keys_rx = 0;
    uint64_t now_ms = 0;
    uint64_t last_rx_ms = 0;
    int64_t epoch = 0;
    KeyEvent last_key{};
};

struct Rect {
    int x, y, w, h;
    bool contains(int px, int py) const {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
};

struct Button {
    Rect rect;
    UiAction action;
};

int text_width(const char *text, unsigned face = 1);
unsigned ui_buttons(const UiView &v, Button *out, unsigned cap);
UiAction ui_hit(const UiView &v, int x, int y);
void ui_prepare(const UiView &view);
uint16_t ui_pixel(int x, int y, void *user);

} // namespace cpz
