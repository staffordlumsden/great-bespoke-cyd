#include "deck_ui.h"
#include "pixel_fonts.h"

#include <cstdio>
#include <cstring>

namespace {

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

struct Palette {
    uint16_t bg;
    uint16_t header;
    uint16_t surface;
    uint16_t surface_active;
    uint16_t edge;
    uint16_t text;
    uint16_t muted;
    uint16_t blue;
    uint16_t green;
    uint16_t amber;
    uint16_t red;
    uint16_t disabled;
};

constexpr Palette kDark = {
    rgb565(0x08, 0x11, 0x15), /* bg */
    rgb565(0x10, 0x1D, 0x24), /* header */
    rgb565(0x17, 0x2B, 0x32), /* surface */
    rgb565(0x1B, 0x3F, 0x4E), /* surface_active */
    rgb565(0x29, 0x41, 0x4A), /* edge */
    rgb565(0xE4, 0xEE, 0xF0), /* text */
    rgb565(0x91, 0xA9, 0xB0), /* muted */
    rgb565(0x42, 0xA5, 0xF5), /* blue */
    rgb565(0x66, 0xCF, 0x8E), /* green */
    rgb565(0xFF, 0xAE, 0x42), /* amber */
    rgb565(0xEF, 0x6B, 0x72), /* red */
    rgb565(0x4D, 0x62, 0x69), /* disabled */
};

constexpr Palette kLight = {
    rgb565(0xA9, 0xDC, 0xC2), /* bg */
    rgb565(0xB9, 0xE4, 0xDA), /* header */
    rgb565(0xD6, 0xEF, 0xE7), /* surface */
    rgb565(0xBC, 0xE6, 0xE2), /* surface_active */
    rgb565(0x83, 0xB6, 0xB6), /* edge */
    rgb565(0x0C, 0x3D, 0x48), /* text */
    rgb565(0x37, 0x6E, 0x73), /* muted */
    rgb565(0x14, 0x7B, 0xA4), /* blue */
    rgb565(0x21, 0x79, 0x5C), /* green */
    rgb565(0xC6, 0x6B, 0x16), /* amber */
    rgb565(0xB9, 0x3F, 0x50), /* red */
    rgb565(0x77, 0x9B, 0x9B), /* disabled */
};

const Palette &palette_for(const deck_ui_view_t *v) {
    return (v && v->light_theme) ? kLight : kDark;
}

bool in_rect(deck_rect_t r, int x, int y) {
    return x >= r.x && x < (r.x + r.w) && y >= r.y && y < (r.y + r.h);
}

bool on_border(deck_rect_t r, int x, int y, int t) {
    if (!in_rect(r, x, y)) return false;
    return (x - r.x) < t || (r.x + r.w - 1 - x) < t ||
           (y - r.y) < t || (r.y + r.h - 1 - y) < t;
}

bool in_circle(int cx, int cy, int rad, int x, int y) {
    int dx = x - cx;
    int dy = y - cy;
    return (dx * dx + dy * dy) <= (rad * rad);
}

int glyph_index(const cyd_fonts::Font &font, char ch) {
    unsigned char uc = static_cast<unsigned char>(ch);
    if (uc < font.first || uc > font.last) uc = '?';
    return int(uc - font.first);
}

int text_width(const cyd_fonts::Font &font, const char *s) {
    if (!s) return 0;
    int w = 0;
    for (; *s != '\0'; ++s) {
        w += font.glyphs[glyph_index(font, *s)].advance;
    }
    return w;
}

bool text_pixel(const cyd_fonts::Font &font, const char *s, int ox, int oy, int x, int y, int max_w) {
    if (!s || !*s) return false;
    /* Quick vertical reject. */
    if (y < oy || y >= oy + font.ascent + 2) return false;
    int pen_x = ox;
    int baseline_y = oy + font.ascent;
    int right_limit = max_w > 0 ? (ox + max_w) : DECK_SCREEN_W;

    for (const char *p = s; *p != '\0'; ++p) {
        const auto &g = font.glyphs[glyph_index(font, *p)];
        if (pen_x + g.advance > right_limit) break;
        int gx = pen_x + g.x;
        int gy = baseline_y + g.y;
        if (x >= gx && x < gx + g.width && y >= gy && y < gy + g.height) {
            int local_x = x - gx;
            int local_y = y - gy;
            int bit_idx = local_y * g.width + local_x;
            uint8_t byte = font.bitmap[g.offset + (bit_idx >> 3)];
            if ((byte & (0x80U >> (bit_idx & 7))) != 0) {
                return true;
            }
        }
        pen_x += g.advance;
        if (pen_x > x) break;
    }
    return false;
}

uint16_t parse_tile_accent(const char *color, const Palette &pal, bool active) {
    if (color && color[0] != '\0') {
        if (std::strcmp(color, "green") == 0) return pal.green;
        if (std::strcmp(color, "amber") == 0) return pal.amber;
        if (std::strcmp(color, "red") == 0) return pal.red;
        if (std::strcmp(color, "blue") == 0) return pal.blue;
    }
    return active ? pal.green : pal.blue;
}

} // namespace

extern "C" {

deck_rect_t deck_ui_header_rect(void) {
    return deck_rect_t{0, 0, DECK_SCREEN_W, DECK_HEADER_H};
}

deck_rect_t deck_ui_footer_rect(void) {
    return deck_rect_t{0, DECK_FOOTER_TOP, DECK_SCREEN_W, DECK_SCREEN_H - DECK_FOOTER_TOP};
}

deck_rect_t deck_ui_console_rect(void) {
    return deck_rect_t{268, 2, 48, 26};
}

deck_rect_t deck_ui_footer_btn_rect(deck_hit_t btn) {
    /* Four equal buttons across 320 px with 4 px outer margin and 4 px gaps. */
    const int w = 75;
    const int y = DECK_FOOTER_TOP + 1;
    const int h = DECK_SCREEN_H - DECK_FOOTER_TOP - 2;
    switch (btn) {
    case DECK_HIT_PREV:  return deck_rect_t{4, y, w, h};
    case DECK_HIT_HOST:  return deck_rect_t{83, y, w, h};
    case DECK_HIT_THEME: return deck_rect_t{162, y, w, h};
    case DECK_HIT_NEXT:  return deck_rect_t{241, y, w, h};
    default:             return deck_rect_t{0, 0, 0, 0};
    }
}

deck_rect_t deck_ui_tile_rect(uint8_t cols, uint8_t rows, uint8_t slot) {
    if (cols < 1) cols = 1;
    if (cols > 4) cols = 4;
    if (rows < 1) rows = 1;
    if (rows > 2) rows = 2;
    if (slot >= cols * rows) return deck_rect_t{0, 0, 0, 0};

    int col = slot % cols;
    int row = slot / cols;
    int avail_w = DECK_SCREEN_W - 2 * DECK_MARGIN_X - (cols - 1) * DECK_GUTTER;
    int avail_h = (DECK_GRID_BOTTOM - DECK_GRID_TOP + 1) - (rows - 1) * DECK_GUTTER;
    int tile_w = avail_w / cols;
    int tile_h = avail_h / rows;
    int x = DECK_MARGIN_X + col * (tile_w + DECK_GUTTER);
    int y = DECK_GRID_TOP + row * (tile_h + DECK_GUTTER);
    return deck_rect_t{int16_t(x), int16_t(y), int16_t(tile_w), int16_t(tile_h)};
}

deck_hit_t deck_ui_hit_test(const deck_ui_view_t *view, int x, int y) {
    if (!view || x < 0 || x >= DECK_SCREEN_W || y < 0 || y >= DECK_SCREEN_H) {
        return DECK_HIT_NONE;
    }

    /* Header Console-return trigger (generous hit box covering top-right corner). */
    if (y < DECK_HEADER_H + 2 && x >= 262) {
        return DECK_HIT_CONSOLE;
    }

    /* Footer nav strip (expanded top hit box to DECK_FOOTER_HIT_TOP for >=34 px target). */
    if (y >= DECK_FOOTER_HIT_TOP) {
        if (x < 81)  return DECK_HIT_PREV;
        if (x < 160) return DECK_HIT_HOST;
        if (x < 239) return DECK_HIT_THEME;
        return DECK_HIT_NEXT;
    }

    /* Tile grid. */
    uint8_t cols = view->cols ? view->cols : 3;
    uint8_t rows = view->rows ? view->rows : 2;
    uint8_t max_slots = uint8_t(cols * rows);
    for (uint8_t i = 0; i < max_slots; ++i) {
        deck_rect_t r = deck_ui_tile_rect(cols, rows, i);
        if (in_rect(r, x, y)) {
            return static_cast<deck_hit_t>(DECK_HIT_TILE_BASE + i);
        }
    }
    return DECK_HIT_NONE;
}

uint16_t deck_ui_pixel(int x, int y, void *user) {
    const auto *v = static_cast<const deck_ui_view_t *>(user);
    const Palette &pal = palette_for(v);
    if (!v) return pal.bg;

    /* ── Header bar (y: 0..29) ── */
    if (y < DECK_HEADER_H) {
        if (y == DECK_HEADER_H - 1) return pal.edge;

        /* Console button */
        deck_rect_t con = deck_ui_console_rect();
        if (in_rect(con, x, y)) {
            if (on_border(con, x, y, 1)) return pal.edge;
            const char *lbl = "CON";
            int tw = text_width(cyd_fonts::pixelfont_7x5_thin, lbl);
            int tx = con.x + (con.w - tw) / 2;
            int ty = con.y + (con.h - cyd_fonts::pixelfont_7x5_thin.ascent) / 2;
            if (text_pixel(cyd_fonts::pixelfont_7x5_thin, lbl, tx, ty, x, y, con.w)) {
                return pal.text;
            }
            return pal.surface;
        }

        /* UART link indicator dot */
        if (in_circle(12, 14, 4, x, y)) {
            return v->linked ? pal.green : pal.amber;
        }

        /* Host badge */
        const char *badge = v->host_badge[0] ? v->host_badge : "DECK";
        if (text_pixel(cyd_fonts::pixelfont_11x5_thin, badge, 22, 9, x, y, 118)) {
            return pal.text;
        }

        /* Page indicator */
        char pg[16];
        unsigned ap = unsigned(v->active_page) + 1U;
        unsigned pc = v->page_count ? unsigned(v->page_count) : 1U;
        std::snprintf(pg, sizeof(pg), "%u/%u", ap, pc);
        if (text_pixel(cyd_fonts::pixelfont_7x5_thin, pg, 152, 11, x, y, 40)) {
            return pal.muted;
        }

        /* Clock */
        const char *clk = v->clock_text[0] ? v->clock_text : "--:--";
        int cw = text_width(cyd_fonts::pixelfont_11x5_thin, clk);
        if (text_pixel(cyd_fonts::pixelfont_11x5_thin, clk, 260 - cw, 9, x, y, 60)) {
            return pal.text;
        }

        return pal.header;
    }

    /* ── Footer bar (y: 210..239) ── */
    if (y >= DECK_FOOTER_TOP) {
        if (y == DECK_FOOTER_TOP) return pal.edge;

        static const deck_hit_t kBtns[4] = {
            DECK_HIT_PREV, DECK_HIT_HOST, DECK_HIT_THEME, DECK_HIT_NEXT
        };
        static const char *const kLabels[4] = {
            "PREV", "HOST", "THEME", "NEXT"
        };

        for (int i = 0; i < 4; ++i) {
            deck_rect_t r = deck_ui_footer_btn_rect(kBtns[i]);
            if (in_rect(r, x, y)) {
                if (on_border(r, x, y, 1)) return pal.edge;
                const char *lbl = kLabels[i];
                int tw = text_width(cyd_fonts::pixelfont_7x5_thin, lbl);
                int tx = r.x + (r.w - tw) / 2;
                int ty = r.y + (r.h - cyd_fonts::pixelfont_7x5_thin.ascent) / 2;
                if (text_pixel(cyd_fonts::pixelfont_7x5_thin, lbl, tx, ty, x, y, r.w - 4)) {
                    return pal.text;
                }
                return pal.surface;
            }
        }
        return pal.header;
    }

    /* ── Tile grid (y: 34..205) ── */
    uint8_t cols = v->cols ? v->cols : 3;
    uint8_t rows = v->rows ? v->rows : 2;
    uint8_t max_slots = uint8_t(cols * rows);
    const deck_page_t *page = (v->profile && v->active_page < v->profile->page_count)
                                  ? &v->profile->pages[v->active_page]
                                  : nullptr;

    for (uint8_t i = 0; i < max_slots; ++i) {
        deck_rect_t r = deck_ui_tile_rect(cols, rows, i);
        if (!in_rect(r, x, y)) continue;

        const deck_tile_t *tile = (page && page->tiles[i].present) ? &page->tiles[i] : nullptr;
        bool is_flashing = (v->flash_slot == int8_t(i)) && (v->flash_state != DECK_FLASH_NONE);

        uint16_t fill = pal.surface;
        uint16_t border = pal.edge;
        int border_w = 1;

        if (!tile) {
            fill = pal.bg;
            border = pal.disabled;
        } else {
            uint16_t accent = parse_tile_accent(tile->color, pal, tile->active);
            if (tile->active) {
                fill = pal.surface_active;
                border = accent;
                border_w = 2;
            }
            if (is_flashing) {
                border_w = 2;
                if (v->flash_state == DECK_FLASH_PENDING) border = pal.amber;
                else if (v->flash_state == DECK_FLASH_OK) border = pal.green;
                else if (v->flash_state == DECK_FLASH_ERR) border = pal.red;
            }
        }

        if (on_border(r, x, y, border_w)) return border;

        if (tile) {
            /* Top accent strip (3 px) for stateful/active indicator */
            if (tile->stateful && (y - r.y) >= border_w && (y - r.y) < border_w + 4 &&
                (x - r.x) >= 10 && (r.x + r.w - x) > 10) {
                return tile->active ? parse_tile_accent(tile->color, pal, true) : pal.disabled;
            }

            /* Primary tile label (13x7 semibold for 3x2, 11x5 thin for 4x2) */
            const auto &font = (cols <= 3) ? cyd_fonts::pixelfont_13x7_semibold
                                           : cyd_fonts::pixelfont_11x5_thin;
            const char *lbl = tile->label;
            int tw = text_width(font, lbl);
            int max_lw = r.w - 8;
            if (tw > max_lw) tw = max_lw;
            int tx = r.x + (r.w - tw) / 2;
            int ty = r.y + (r.h - font.ascent) / 2 - (tile->stateful || is_flashing ? 5 : 0);
            if (text_pixel(font, lbl, tx, ty, x, y, max_lw)) {
                return pal.text;
            }

            /* Secondary status micro-label (OK / ERR / WAIT / ON / OFF) */
            const char *sub = nullptr;
            uint16_t sub_col = pal.muted;
            if (is_flashing) {
                if (v->flash_state == DECK_FLASH_PENDING) { sub = "..."; sub_col = pal.amber; }
                else if (v->flash_state == DECK_FLASH_OK) { sub = "OK"; sub_col = pal.green; }
                else if (v->flash_state == DECK_FLASH_ERR) { sub = "ERR"; sub_col = pal.red; }
            } else if (tile->stateful) {
                sub = tile->active ? "ON" : "OFF";
                sub_col = tile->active ? pal.green : pal.muted;
            }
            if (sub) {
                int sw = text_width(cyd_fonts::pixelfont_7x5_thin, sub);
                int sx = r.x + (r.w - sw) / 2;
                int sy = r.y + r.h - 14;
                if (text_pixel(cyd_fonts::pixelfont_7x5_thin, sub, sx, sy, x, y, r.w - 8)) {
                    return sub_col;
                }
            }
        }
        return fill;
    }

    return pal.bg;
}

} // extern "C"
