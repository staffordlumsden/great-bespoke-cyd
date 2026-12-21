#include "deck_ui.h"
#include <cassert>
#include <cstdio>
#include <cstring>

int main() {
    deck_store_t store{};
    deck_store_init(&store);

    deck_ui_view_t v{};
    v.profile = &store.profiles[0];
    v.cols = 3;
    v.rows = 2;
    v.active_page = 0;
    v.page_count = 2;
    v.linked = true;
    v.flash_slot = -1;
    std::strcpy(v.host_badge, "Mac Desktop");
    std::strcpy(v.clock_text, "11:30");

    /* 1. Verify all 3x2 tile rects stay within grid bounds & generous height */
    for (uint8_t slot = 0; slot < 6; ++slot) {
        deck_rect_t r = deck_ui_tile_rect(3, 2, slot);
        assert(r.x >= 0 && r.x + r.w <= DECK_SCREEN_W);
        assert(r.y >= DECK_GRID_TOP && r.y + r.h <= DECK_GRID_BOTTOM + 1);
        assert(r.w >= 90 && r.h >= 75);
        int cx = r.x + r.w / 2;
        int cy = r.y + r.h / 2;
        assert(deck_ui_hit_test(&v, cx, cy) == DECK_HIT_TILE_BASE + slot);
    }

    /* 2. Header Console button hit target */
    deck_rect_t con = deck_ui_console_rect();
    assert(deck_ui_hit_test(&v, con.x + con.w / 2, con.y + con.h / 2) == DECK_HIT_CONSOLE);

    /* 3. Footer buttons hit target (height >= 34 px with expanded hit top) */
    assert((DECK_SCREEN_H - DECK_FOOTER_HIT_TOP) >= 34);
    const deck_hit_t btns[4] = {DECK_HIT_PREV, DECK_HIT_HOST, DECK_HIT_THEME, DECK_HIT_NEXT};
    for (auto b : btns) {
        deck_rect_t r = deck_ui_footer_btn_rect(b);
        assert(r.x >= 0 && r.x + r.w <= DECK_SCREEN_W);
        assert(deck_ui_hit_test(&v, r.x + r.w / 2, r.y + r.h / 2) == b);
    }

    /* 4. Out-of-bounds touch returns NONE */
    assert(deck_ui_hit_test(&v, -1, 10) == DECK_HIT_NONE);
    assert(deck_ui_hit_test(&v, 320, 10) == DECK_HIT_NONE);
    assert(deck_ui_hit_test(&v, 10, 240) == DECK_HIT_NONE);

    /* 5. Full raster pass in both dark and mint/blue light themes (no crashes/UB) */
    uint64_t dark_sum = 0, light_sum = 0;
    v.light_theme = false;
    v.flash_slot = 0;
    v.flash_state = DECK_FLASH_OK;
    for (int y = 0; y < DECK_SCREEN_H; ++y) {
        for (int x = 0; x < DECK_SCREEN_W; ++x) {
            dark_sum += deck_ui_pixel(x, y, &v);
        }
    }
    v.light_theme = true;
    v.cols = 4;
    v.rows = 2;
    v.flash_state = DECK_FLASH_ERR;
    for (int y = 0; y < DECK_SCREEN_H; ++y) {
        for (int x = 0; x < DECK_SCREEN_W; ++x) {
            light_sum += deck_ui_pixel(x, y, &v);
        }
    }
    assert(dark_sum != 0 && light_sum != 0 && dark_sum != light_sum);

    std::puts("PASS: deck_ui 320x240 bounds, hit-map & dual-theme raster (153,600 px)");
    return 0;
}
