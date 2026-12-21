#include "console_bridge.h"
#include "cpz_protocol.h"
#include "cyd_clock.h"
#include "cyd_hal.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "serial_bridge.h"
#include "ui.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

constexpr uint32_t BAUD_CHOICES[3] = {921600, 2000000, 115200};
constexpr size_t RENDER_STRIP_CAP = cyd::DISPLAY_WIDTH * cyd::STRIP_ROWS; // 2560 px

uint16_t render_strip[RENDER_STRIP_CAP]{};
cpz::UiView view{};
bool has_nvs = false;
uint8_t baud_index = 0;

void load_prefs() {
    nvs_handle_t h{};
    if (!has_nvs || nvs_open("cpz_disp", NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    uint8_t light = 0;
    if (nvs_get_u8(h, "light", &light) == ESP_OK) {
        view.light = (light != 0);
    }
    uint8_t b_idx = 0;
    if (nvs_get_u8(h, "baud_idx", &b_idx) == ESP_OK && b_idx < 3) {
        baud_index = b_idx;
    }
    nvs_close(h);
}

void save_prefs() {
    nvs_handle_t h{};
    if (!has_nvs || nvs_open("cpz_disp", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_u8(h, "light", view.light ? 1 : 0);
    nvs_set_u8(h, "baud_idx", baud_index);
    nvs_commit(h);
    nvs_close(h);
}

void clear_screen_black() {
    std::memset(render_strip, 0, sizeof(render_strip));
    for (int y = 0; y < cpz::SCREEN_H; y += cyd::STRIP_ROWS) {
        const int rows = std::min(cyd::STRIP_ROWS, cpz::SCREEN_H - y);
        cyd::hal_render_rect(0, y, cpz::SCREEN_W, rows, render_strip);
    }
}

void render_raw_packet(const cpz::RectHeader &rect, const uint8_t *pixels) {
    const int max_rows = std::max(1, static_cast<int>(RENDER_STRIP_CAP) / rect.w);
    const size_t row_bytes = static_cast<size_t>(rect.w) * 2;
    int y_off = 0;
    while (y_off < rect.h) {
        const int rows = std::min(max_rows, static_cast<int>(rect.h) - y_off);
        const int px_count = rows * rect.w;
        const uint8_t *src = pixels + static_cast<size_t>(y_off) * row_bytes;
        for (int i = 0; i < px_count; ++i) {
            const uint8_t hi = src[i * 2];
            const uint8_t lo = src[i * 2 + 1];
            render_strip[i] = static_cast<uint16_t>((uint16_t(hi) << 8) | lo);
        }
        cyd::hal_render_rect(rect.x, rect.y + y_off, rect.w, rows, render_strip);
        y_off += rows;
    }
}

void render_rle_packet(const cpz::RectHeader &rect, const uint8_t *rle,
                       size_t rle_len) {
    const int max_rows = std::max(1, static_cast<int>(RENDER_STRIP_CAP) / rect.w);
    int y_off = 0;
    int strip_rows = std::min(max_rows, static_cast<int>(rect.h));
    int strip_target = strip_rows * rect.w;
    int idx = 0;

    for (size_t pos = 0; pos + 2 < rle_len && y_off < rect.h; pos += 3) {
        uint8_t count = rle[pos];
        const uint16_t px =
            static_cast<uint16_t>((uint16_t(rle[pos + 1]) << 8) | rle[pos + 2]);
        while (count > 0 && y_off < rect.h) {
            const int take = std::min<int>(count, strip_target - idx);
            for (int k = 0; k < take; ++k) {
                render_strip[idx++] = px;
            }
            count = static_cast<uint8_t>(count - take);
            if (idx == strip_target) {
                cyd::hal_render_rect(rect.x, rect.y + y_off, rect.w, strip_rows,
                                     render_strip);
                y_off += strip_rows;
                idx = 0;
                strip_rows = std::min(max_rows, static_cast<int>(rect.h) - y_off);
                strip_target = strip_rows * rect.w;
            }
        }
    }
}

void draw_hold_progress(uint64_t held_ms) {
    // Draw small unobtrusive exit-progress bar in top-right corner after 1.0s hold
    const int bar_w = 88;
    const int bar_h = 12;
    const int x0 = cpz::SCREEN_W - bar_w - 6;
    const int y0 = 6;
    const float frac = std::clamp(static_cast<float>(held_ms - 1000) / 1500.0f, 0.0f, 1.0f);
    const int fill_w = static_cast<int>(std::lround(frac * (bar_w - 4)));

    for (int r = 0; r < bar_h; ++r) {
        for (int c = 0; c < bar_w; ++c) {
            const bool border = (r == 0 || r == bar_h - 1 || c == 0 || c == bar_w - 1);
            const bool inside = (r >= 2 && r < bar_h - 2 && c >= 2 && c < 2 + fill_w);
            render_strip[r * bar_w + c] = border ? 0xE73C : (inside ? 0xFD20 : 0x10A2);
        }
    }
    cyd::hal_render_rect(x0, y0, bar_w, bar_h, render_strip);
}

void draw_standby_ui() {
    cpz::ui_prepare(view);
    cyd::hal_render(cpz::ui_pixel, nullptr);
}

void handle_standby_action(cpz::UiAction act, bool &mirror_active, bool &dirty) {
    switch (act) {
    case cpz::UiAction::baud:
        baud_index = static_cast<uint8_t>((baud_index + 1) % 3);
        view.baud = BAUD_CHOICES[baud_index];
        cpz::bridge_set_baud(view.baud);
        save_prefs();
        dirty = true;
        break;
    case cpz::UiAction::mirror:
        mirror_active = true;
        view.mode = cpz::LinkMode::MIRROR;
        cpz::bridge_set_mode(cpz::LinkMode::MIRROR);
        cpz::bridge_send_mode(cpz::LinkMode::MIRROR, 1);
        clear_screen_black();
        dirty = false;
        break;
    case cpz::UiAction::theme:
        view.light = !view.light;
        save_prefs();
        dirty = true;
        break;
    case cpz::UiAction::console:
        if (cpz::console_available()) {
            cyd::hal_sd_unmount();
            cpz::return_to_console();
        }
        break;
    default:
        break;
    }
}

} // namespace

extern "C" void app_main() {
    esp_log_level_set("*", ESP_LOG_NONE);
    has_nvs = (nvs_flash_init() == ESP_OK);
    const auto board = cyd::hal_init();
    if (has_nvs) {
        cyd::clock::init();
    }
    load_prefs();

    view.baud = BAUD_CHOICES[baud_index];
    view.console_ok = cpz::console_available();

    const bool healthy =
        has_nvs && board.display == ESP_OK && board.touch == ESP_OK;
    cpz::confirm_first_boot(healthy);

    cpz::bridge_init(view.baud);

    bool mirror_active = false;
    bool standby_dirty = true;
    uint64_t last_ui_refresh = 0;

    // Touch tracking state
    bool touch_down = false;
    int start_x = 0, start_y = 0, last_x = 0, last_y = 0;
    uint64_t down_ms = 0;
    uint64_t last_release_ms = 0;
    uint64_t last_progress_draw = 0;
    bool progress_shown = false;

    for (;;) {
        const uint64_t now = cyd::hal_uptime_ms();
        view.now_ms = now;

        // 1. Drain mode requests from host
        cpz::ModeSet ms{};
        if (cpz::bridge_poll_mode(ms)) {
            const auto new_mode = static_cast<cpz::LinkMode>(ms.mode);
            view.mode = new_mode;
            if (new_mode == cpz::LinkMode::MIRROR) {
                if (!mirror_active || (ms.flags & 0x01U)) {
                    clear_screen_black();
                }
                mirror_active = true;
                standby_dirty = false;
            } else {
                mirror_active = false;
                standby_dirty = true;
            }
        }

        // 2. Drain key events (if host sends KEY_EVENT in KEYBOARD mode)
        cpz::KeyEvent ke{};
        while (cpz::bridge_poll_key(ke)) {
            view.last_key = ke;
            if (!mirror_active) {
                standby_dirty = true;
            }
        }

        // 3. Render pending display rectangles (automatically enters MIRROR if rect arrives)
        int burst = 0;
        while (burst < 8) {
            cpz::RectPacket *pkt =
                cpz::bridge_take_rect(mirror_active ? (burst == 0 ? 10 : 0) : 0);
            if (!pkt) {
                break;
            }
            if (!mirror_active) {
                mirror_active = true;
                view.mode = cpz::LinkMode::MIRROR;
                cpz::bridge_set_mode(cpz::LinkMode::MIRROR);
                clear_screen_black();
            }
            cpz::RectHeader rh{};
            if (cpz::parse_rect_header(pkt->payload, pkt->len, rh)) {
                if (pkt->is_rle) {
                    render_rle_packet(rh, pkt->payload + 8, pkt->len - 8);
                } else {
                    render_raw_packet(rh, pkt->payload + 8);
                }
            }
            cpz::bridge_release_rect(pkt);
            ++burst;
        }

        // 4. Refresh link stats
        const auto stats = cpz::bridge_stats();
        const bool was_linked = view.linked;
        view.linked = (stats.last_rx_ms > 0) && (now - stats.last_rx_ms < 5000);
        if (!mirror_active &&
            (view.linked != was_linked ||
             stats.frames_rx != view.frames_rx ||
             stats.crc_errors != view.crc_errors ||
             stats.keys_rx != view.keys_rx)) {
            standby_dirty = true;
        }
        view.frames_rx = stats.frames_rx;
        view.crc_errors = stats.crc_errors;
        view.keys_rx = stats.keys_rx;
        view.last_rx_ms = stats.last_rx_ms;

        // 5. Touch handling
        int tx = 0, ty = 0;
        if (cyd::hal_touch_poll(tx, ty)) {
            if (!touch_down) {
                touch_down = true;
                start_x = last_x = tx;
                start_y = last_y = ty;
                down_ms = now;
                progress_shown = false;
                if (mirror_active) {
                    cpz::bridge_send_touch(cpz::TouchState::DOWN,
                                           static_cast<uint16_t>(tx),
                                           static_cast<uint16_t>(ty));
                }
            } else {
                const int dx = tx - start_x;
                const int dy = ty - start_y;
                if (mirror_active) {
                    if (std::abs(tx - last_x) >= 2 || std::abs(ty - last_y) >= 2) {
                        last_x = tx;
                        last_y = ty;
                        cpz::bridge_send_touch(cpz::TouchState::MOVE,
                                               static_cast<uint16_t>(tx),
                                               static_cast<uint16_t>(ty));
                    }
                    // Stationary hold >= 2.5s exits mirror safely back to Standby menu
                    if (dx * dx + dy * dy <= 256) {
                        const uint64_t held = now - down_ms;
                        if (held >= 2500) {
                            mirror_active = false;
                            view.mode = cpz::LinkMode::KEYBOARD;
                            cpz::bridge_set_mode(cpz::LinkMode::KEYBOARD);
                            cpz::bridge_send_mode(cpz::LinkMode::KEYBOARD, 0);
                            standby_dirty = true;
                            touch_down = false;
                            last_release_ms = now;
                        } else if (held >= 1000 && now - last_progress_draw >= 100) {
                            draw_hold_progress(held);
                            last_progress_draw = now;
                            progress_shown = true;
                        }
                    } else {
                        down_ms = now; // Moved far enough to count as drag, not exit-hold
                    }
                }
            }
        } else if (touch_down) {
            touch_down = false;
            if (mirror_active) {
                cpz::bridge_send_touch(cpz::TouchState::UP,
                                       static_cast<uint16_t>(last_x),
                                       static_cast<uint16_t>(last_y));
                if (progress_shown) {
                    // Request host full redraw if progress pill was painted
                    cpz::bridge_send_mode(cpz::LinkMode::MIRROR, 1);
                }
            } else if (now - last_release_ms >= 220) {
                const auto act = cpz::ui_hit(view, start_x, start_y);
                if (act != cpz::UiAction::none) {
                    handle_standby_action(act, mirror_active, standby_dirty);
                }
            }
            last_release_ms = now;
            progress_shown = false;
        }

        // 6. Repaint standby UI when needed
        if (!mirror_active && standby_dirty && now - last_ui_refresh >= 120) {
            draw_standby_ui();
            standby_dirty = false;
            last_ui_refresh = now;
        } else if (!mirror_active) {
            vTaskDelay(pdMS_TO_TICKS(15));
        }
    }
}
