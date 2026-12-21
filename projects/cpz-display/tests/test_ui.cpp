#include "ui.h"
#include <cassert>
#include <cstdint>

using namespace cpz;

static void check_scene(const UiView &v) {
    ui_prepare(v);
    uint64_t checksum = 0;
    for (int y = 0; y < SCREEN_H; ++y) {
        for (int x = 0; x < SCREEN_W; ++x) {
            checksum += ui_pixel(x, y, nullptr);
        }
    }
    assert(checksum > 0);
    // Out-of-bounds pixels stay safe
    assert(ui_pixel(-1, 0, nullptr) == 0);
    assert(ui_pixel(SCREEN_W, SCREEN_H, nullptr) == 0);

    Button btns[4]{};
    const unsigned n = ui_buttons(v, btns, 4);
    assert(n == 4);
    for (unsigned i = 0; i < n; ++i) {
        assert(btns[i].rect.x >= 0 && btns[i].rect.y >= 0);
        assert(btns[i].rect.x + btns[i].rect.w <= SCREEN_W);
        assert(btns[i].rect.y + btns[i].rect.h <= SCREEN_H);
        for (unsigned j = i + 1; j < n; ++j) {
            const bool overlap_x = btns[i].rect.x < btns[j].rect.x + btns[j].rect.w &&
                                   btns[j].rect.x < btns[i].rect.x + btns[i].rect.w;
            const bool overlap_y = btns[i].rect.y < btns[j].rect.y + btns[j].rect.h &&
                                   btns[j].rect.y < btns[i].rect.y + btns[i].rect.h;
            assert(!(overlap_x && overlap_y));
        }
    }
}

int main() {
    UiView v{};
    v.baud = 921600;
    v.console_ok = true;
    v.light = false;
    check_scene(v);

    assert(ui_hit(v, 50, 145) == UiAction::baud);
    assert(ui_hit(v, 160, 145) == UiAction::mirror);
    assert(ui_hit(v, 260, 145) == UiAction::theme);
    assert(ui_hit(v, 160, 200) == UiAction::console);
    assert(ui_hit(v, 10, 10) == UiAction::none);

    v.light = true;
    v.linked = true;
    v.mode = LinkMode::MIRROR;
    v.frames_rx = 1234;
    v.crc_errors = 2;
    v.keys_rx = 5;
    v.last_key = {1, 0, 30, 'a'};
    v.console_ok = false;
    check_scene(v);
    assert(ui_hit(v, 160, 200) == UiAction::none);

    return 0;
}
