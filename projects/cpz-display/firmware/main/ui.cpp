#include "ui.h"
#include "pixel_fonts.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace cpz {
namespace {

const cyd_fonts::Font &font(unsigned f) {
    return f == 0   ? cyd_fonts::pixelfont_7x5_thin
           : f == 2 ? cyd_fonts::pixelfont_13x7_semibold
                    : cyd_fonts::pixelfont_11x5_thin;
}

constexpr uint16_t rgb(unsigned c) {
    return static_cast<uint16_t>((((c >> 19) & 31) << 11) |
                                 (((c >> 10) & 63) << 5) |
                                 ((c >> 3) & 31));
}

struct Command {
    Rect rect;
    uint16_t colour;
    bool label = false;
    unsigned face = 0;
    char text[65]{};
};

Command commands[96]{};
unsigned command_count = 0;

struct Scene {
    const UiView &v;
    uint16_t bg, header, surface, edge, fg, muted, blue, green, amber, red, disabled;

    explicit Scene(const UiView &view) : v(view) {
        bg = rgb(v.light ? 0xA9DCC2 : 0x081115);
        header = rgb(v.light ? 0xB9E4DA : 0x101D24);
        surface = rgb(v.light ? 0xD6EFE7 : 0x172B32);
        edge = rgb(v.light ? 0x83B6B6 : 0x29414A);
        fg = rgb(v.light ? 0x0C3D48 : 0xE4EEF0);
        muted = rgb(v.light ? 0x376E73 : 0x91A9B0);
        blue = rgb(v.light ? 0x147BA4 : 0x42A5F5);
        green = rgb(v.light ? 0x21795C : 0x66CF8E);
        amber = rgb(v.light ? 0xC66B16 : 0xFFAE42);
        red = rgb(v.light ? 0xB93F50 : 0xEF6B72);
        disabled = rgb(v.light ? 0x779B9B : 0x4D6269);
        box(0, 0, SCREEN_W, SCREEN_H, bg);
    }

    void box(int left, int top, int w, int h, uint16_t c) {
        if (command_count < 96) {
            commands[command_count++] = {{left, top, w, h}, c, false, 0, {}};
        }
    }

    void text(const char *s, int left, int top, uint16_t c, unsigned face = 1,
              int right = 312) {
        if (command_count >= 96 || !s) {
            return;
        }
        auto &cmd = commands[command_count++];
        cmd = {{left, top, std::max(0, right - left), font(face).ascent + 3},
               c,
               true,
               face,
               {}};
        std::snprintf(cmd.text, sizeof(cmd.text), "%s", s);
    }

    void button(const char *title, const char *sub, Rect r, uint16_t accent,
                bool enabled = true) {
        box(r.x, r.y, r.w, r.h, edge);
        box(r.x + 1, r.y + 1, r.w - 2, r.h - 2, surface);
        const uint16_t title_col = enabled ? accent : disabled;
        const uint16_t sub_col = enabled ? muted : disabled;
        const int tx = r.x + std::max(4, (r.w - text_width(title, 1)) / 2);
        if (sub && sub[0]) {
            text(title, tx, r.y + 10, title_col, 1, r.x + r.w - 4);
            const int sx = r.x + std::max(4, (r.w - text_width(sub, 0)) / 2);
            text(sub, sx, r.y + 29, sub_col, 0, r.x + r.w - 4);
        } else {
            text(title, tx, r.y + (r.h - 11) / 2, title_col, 1, r.x + r.w - 4);
        }
    }

    void render() {
        // Header bar
        box(0, 0, SCREEN_W, 32, header);
        box(0, 31, SCREEN_W, 1, edge);
        text("CPZ Display", 10, 8, fg, 2, 180);
        text("0.1.0", 138, 12, muted, 0, 195);

        const char *badge = v.linked ? (v.mode == LinkMode::MIRROR ? "MIRROR" : "LINKED")
                                     : "WAIT";
        const uint16_t badge_col = v.linked ? green : amber;
        box(246, 6, 66, 20, surface);
        const int bx = 246 + (66 - text_width(badge, 0)) / 2;
        text(badge, bx, 12, badge_col, 0, 310);

        // Status card
        box(8, 40, 304, 76, edge);
        box(9, 41, 302, 74, surface);

        if (v.linked) {
            text("Cardputer Zero connected", 16, 48, green, 1, 304);
        } else {
            text("Waiting for Cardputer Zero", 16, 48, fg, 1, 304);
        }

        char line2[64];
        std::snprintf(line2, sizeof(line2), "Baud %lu  RX %lu  CRC %lu",
                      static_cast<unsigned long>(v.baud),
                      static_cast<unsigned long>(v.frames_rx),
                      static_cast<unsigned long>(v.crc_errors));
        text(line2, 16, 68, muted, 0, 304);

        char line3[64];
        if (v.keys_rx > 0) {
            const char ch = (v.last_key.ascii >= 32 && v.last_key.ascii <= 126)
                                ? static_cast<char>(v.last_key.ascii)
                                : '.';
            std::snprintf(line3, sizeof(line3),
                          "Keys %lu  Last code=%u '%c' st=%u",
                          static_cast<unsigned long>(v.keys_rx),
                          static_cast<unsigned>(v.last_key.keycode), ch,
                          static_cast<unsigned>(v.last_key.state));
        } else {
            std::snprintf(line3, sizeof(line3),
                          "Hold screen 2.5s in mirror to exit");
        }
        text(line3, 16, 84, blue, 0, 304);
        text("USB-UART0 bridge  CPZ-CYD v1", 16, 99, muted, 0, 304);

        // Row 1 buttons
        char baud_str[16];
        std::snprintf(baud_str, sizeof(baud_str), "%lu bps",
                      static_cast<unsigned long>(v.baud));
        button("BAUD", baud_str, {8, 124, 96, 50}, blue, true);
        button("MIRROR", "320x240", {112, 124, 96, 50}, green, true);
        button("THEME", v.light ? "Light" : "Dark", {216, 124, 96, 50}, amber,
               true);

        // Row 2 full-width Console button
        button("Return to Console",
               v.console_ok ? "Safe exit to SD launcher"
                            : "Console slot unavailable",
               {8, 182, 304, 50}, blue, v.console_ok);
    }
};

} // namespace

int text_width(const char *text, unsigned face) {
    if (!text || !text[0]) {
        return 0;
    }
    const auto &f = font(face);
    int n = 0;
    for (const auto *p = reinterpret_cast<const unsigned char *>(text); *p;
         ++p) {
        const uint16_t ch = (*p >= f.first && *p <= f.last) ? *p : '?';
        n += f.glyphs[ch - f.first].advance + 1;
    }
    return n > 0 ? n - 1 : 0;
}

unsigned ui_buttons(const UiView &v, Button *out, unsigned cap) {
    const Button items[4] = {
        {{8, 124, 96, 50}, UiAction::baud},
        {{112, 124, 96, 50}, UiAction::mirror},
        {{216, 124, 96, 50}, UiAction::theme},
        {{8, 182, 304, 50},
         v.console_ok ? UiAction::console : UiAction::none},
    };
    const unsigned count = std::min<unsigned>(4, cap);
    for (unsigned i = 0; i < count; ++i) {
        out[i] = items[i];
    }
    return count;
}

UiAction ui_hit(const UiView &v, int x, int y) {
    Button b[4];
    const unsigned n = ui_buttons(v, b, 4);
    for (unsigned i = 0; i < n; ++i) {
        if (b[i].rect.contains(x, y)) {
            return b[i].action;
        }
    }
    return UiAction::none;
}

void ui_prepare(const UiView &view) {
    command_count = 0;
    Scene s(view);
    s.render();
}

uint16_t ui_pixel(int x, int y, void *) {
    if (x < 0 || x >= SCREEN_W || y < 0 || y >= SCREEN_H) {
        return 0;
    }
    uint16_t colour = 0;
    for (unsigned i = 0; i < command_count; ++i) {
        const auto &cmd = commands[i];
        if (!cmd.rect.contains(x, y)) {
            continue;
        }
        if (!cmd.label) {
            colour = cmd.colour;
            continue;
        }
        const auto &f = font(cmd.face);
        int cursor = cmd.rect.x;
        for (const auto *p =
                 reinterpret_cast<const unsigned char *>(cmd.text);
             *p; ++p) {
            const uint16_t ch = (*p >= f.first && *p <= f.last) ? *p : '?';
            const auto &g = f.glyphs[ch - f.first];
            if (cursor + g.advance > cmd.rect.x + cmd.rect.w) {
                break;
            }
            const int gx = x - cursor - g.x;
            const int gy = y - cmd.rect.y - f.ascent - g.y;
            if (gx >= 0 && gy >= 0 && gx < g.width && gy < g.height) {
                const unsigned bit = static_cast<unsigned>(gy * g.width + gx);
                if (f.bitmap[g.offset + bit / 8] & (0x80U >> (bit % 8))) {
                    colour = cmd.colour;
                }
            }
            cursor += g.advance + 1;
            if (cursor > x) {
                break;
            }
        }
    }
    return colour;
}

} // namespace cpz
