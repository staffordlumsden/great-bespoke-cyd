#pragma once

#include "deck_profiles.h"
#include <cstdint>

#ifdef __cplusplus
extern "C" {
#endif

#define DECK_SCREEN_W       320
#define DECK_SCREEN_H       240
#define DECK_HEADER_H       30
#define DECK_GRID_TOP       34
#define DECK_GRID_BOTTOM    205
#define DECK_FOOTER_TOP     210
#define DECK_FOOTER_HIT_TOP 206
#define DECK_GUTTER         6
#define DECK_MARGIN_X       4

typedef struct {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
} deck_rect_t;

typedef enum {
    DECK_HIT_NONE = 0,
    DECK_HIT_CONSOLE,
    DECK_HIT_PREV,
    DECK_HIT_HOST,
    DECK_HIT_THEME,
    DECK_HIT_NEXT,
    DECK_HIT_TILE_BASE = 16 /* DECK_HIT_TILE_BASE + slot (0..7) */
} deck_hit_t;

typedef enum {
    DECK_FLASH_NONE = 0,
    DECK_FLASH_PENDING,
    DECK_FLASH_OK,
    DECK_FLASH_ERR
} deck_flash_t;

typedef struct {
    bool light_theme;
    bool linked;
    bool sleeping;
    char host_badge[20];
    char clock_text[8];
    uint8_t active_page;
    uint8_t page_count;
    uint8_t cols;
    uint8_t rows;
    const deck_profile_t *profile;
    int8_t flash_slot;
    deck_flash_t flash_state;
    char status_note[24];
} deck_ui_view_t;

deck_rect_t deck_ui_header_rect(void);
deck_rect_t deck_ui_footer_rect(void);
deck_rect_t deck_ui_console_rect(void);
deck_rect_t deck_ui_footer_btn_rect(deck_hit_t btn);
deck_rect_t deck_ui_tile_rect(uint8_t cols, uint8_t rows, uint8_t slot);

deck_hit_t deck_ui_hit_test(const deck_ui_view_t *view, int x, int y);

/* Pixel callback compatible with cyd::hal_render and cyd::hal_render_region. */
uint16_t deck_ui_pixel(int x, int y, void *user);

#ifdef __cplusplus
}
#endif
