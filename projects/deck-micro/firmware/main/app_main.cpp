#include "console_bridge.h"
#include "cyd_clock.h"
#include "cyd_hal.h"
#include "deck_profiles.h"
#include "deck_protocol.h"
#include "deck_transport_uart.h"
#include "deck_ui.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#include <cstdio>
#include <cstring>

namespace {

constexpr const char *kSdDeckDir = "/sdcard/deck";
constexpr uint64_t kLinkTimeoutMs = 15000;
constexpr uint64_t kFlashHoldMs = 700;

deck_store_t s_store{};
deck_ui_view_t s_view{};
deck_msg_t s_rx{};
char s_tx[DECK_MAX_LINE_LEN]{};

int s_profile_idx = 0;
uint32_t s_seq = 1;
uint32_t s_pending_seq = 0;
bool s_has_nvs = false;
bool s_uart_ok = false;

uint64_t s_last_rx_ms = 0;
uint64_t s_last_ping_ms = 0;
uint64_t s_flash_until_ms = 0;
uint64_t s_last_touch_ms = 0;

void theme_nvs(bool save) {
    nvs_handle_t h{};
    uint8_t val = 0;
    if (s_has_nvs && nvs_open("deck_ui", save ? NVS_READWRITE : NVS_READONLY, &h) == ESP_OK) {
        if (save) {
            val = s_view.light_theme ? 1 : 0;
            nvs_set_u8(h, "light", val);
            nvs_commit(h);
        } else if (nvs_get_u8(h, "light", &val) == ESP_OK) {
            s_view.light_theme = (val != 0);
        }
        nvs_close(h);
    }
}

void sync_view_profile() {
    if (s_profile_idx < 0 || s_profile_idx >= s_store.profile_count) s_profile_idx = 0;
    const deck_profile_t *p = &s_store.profiles[s_profile_idx];
    s_view.profile = p;
    s_view.cols = p->cols ? p->cols : 3;
    s_view.rows = p->rows ? p->rows : 2;
    s_view.page_count = p->page_count ? p->page_count : 1;
    if (s_view.active_page >= s_view.page_count) s_view.active_page = 0;
    std::snprintf(s_view.host_badge, sizeof(s_view.host_badge), "%s", p->title);
}

void render_rect(deck_rect_t r) {
    if (s_view.sleeping || r.w <= 0 || r.h <= 0) return;
    cyd::hal_render_region(r.x, r.y, r.w, r.h, deck_ui_pixel, &s_view);
}

void send_hello_ack() {
    deck_hello_ack_t ack{};
    ack.proto = DECK_PROTO_VERSION;
    std::snprintf(ack.app_ver, sizeof(ack.app_ver), "%s", DECK_APP_VERSION);
    if (s_view.profile) {
        std::snprintf(ack.active_profile, sizeof(ack.active_profile), "%s", s_view.profile->profile_id);
    }
    ack.page = s_view.active_page;
    int n = deck_protocol_encode_hello_ack(s_tx, sizeof(s_tx), &ack);
    if (n > 0) deck_transport_uart_send(s_tx, n);
}

void send_tap(int slot, uint64_t now_ms) {
    if (!s_view.profile || s_view.active_page >= s_view.profile->page_count) return;
    const deck_tile_t *t = &s_view.profile->pages[s_view.active_page].tiles[slot];
    if (!t->present || t->action_id[0] == '\0') return;

    deck_tap_t tap{};
    tap.seq = s_seq++;
    if (!s_seq) s_seq = 1;
    std::snprintf(tap.profile, sizeof(tap.profile), "%s", s_view.profile->profile_id);
    std::snprintf(tap.action_id, sizeof(tap.action_id), "%s", t->action_id);

    s_pending_seq = tap.seq;
    s_view.flash_slot = int8_t(slot);
    s_view.flash_state = DECK_FLASH_PENDING;
    s_flash_until_ms = now_ms + kFlashHoldMs;
    render_rect(deck_ui_tile_rect(s_view.cols, s_view.rows, uint8_t(slot)));

    int n = deck_protocol_encode_tap(s_tx, sizeof(s_tx), &tap);
    if (n > 0) {
        deck_transport_uart_send(s_tx, n);
    }
}

void handle_inbound(const deck_msg_t &msg, uint64_t now_ms, bool &full_dirty, bool &hdr_dirty) {
    s_last_rx_ms = now_ms;
    if (!s_view.linked) {
        s_view.linked = true;
        hdr_dirty = true;
    }

    switch (msg.type) {
    case DECK_MSG_HELLO: {
        const char *target = msg.data.hello.profile[0] ? msg.data.hello.profile : msg.data.hello.host_id;
        int idx = deck_store_find(&s_store, target);
        if (idx < 0) {
            idx = deck_store_load_profile(&s_store, kSdDeckDir, target);
        }
        if (idx >= 0 && idx != s_profile_idx) {
            s_profile_idx = idx;
            s_view.active_page = 0;
            sync_view_profile();
            full_dirty = true;
        }
        send_hello_ack();
        break;
    }
    case DECK_MSG_ACK: {
        if (s_view.flash_slot >= 0 && msg.data.ack.seq == s_pending_seq) {
            s_view.flash_state = msg.data.ack.ok ? DECK_FLASH_OK : DECK_FLASH_ERR;
            s_flash_until_ms = now_ms + kFlashHoldMs;
            render_rect(deck_ui_tile_rect(s_view.cols, s_view.rows, uint8_t(s_view.flash_slot)));
        }
        break;
    }
    case DECK_MSG_STATE: {
        uint32_t mask = deck_store_apply_state(&s_store, &msg.data.state,
                                               s_profile_idx, s_view.active_page);
        for (uint8_t slot = 0; slot < DECK_MAX_TILES_PER_PAGE; ++slot) {
            if (mask & (1U << slot)) {
                render_rect(deck_ui_tile_rect(s_view.cols, s_view.rows, slot));
            }
        }
        break;
    }
    case DECK_MSG_PING: {
        int n = deck_protocol_encode_pong(s_tx, sizeof(s_tx), msg.data.ping.ts);
        if (n > 0) deck_transport_uart_send(s_tx, n);
        break;
    }
    default:
        break;
    }
}

void update_clock_text(bool &hdr_dirty) {
    char next_clk[8] = "--:--";
    auto snap = cyd::clock::snapshot();
    if (snap.valid) {
        std::snprintf(next_clk, sizeof(next_clk), "%02d:%02d", snap.civil.hour, snap.civil.minute);
    }
    if (std::strcmp(next_clk, s_view.clock_text) != 0) {
        std::strcpy(s_view.clock_text, next_clk);
        hdr_dirty = true;
    }
}

} // namespace

extern "C" void app_main() {
    esp_log_level_set("*", ESP_LOG_NONE);
    s_has_nvs = (nvs_flash_init() == ESP_OK);

    const auto board = cyd::hal_init();
    if (s_has_nvs) cyd::clock::init();

    deck_store_init(&s_store);
    if (board.sd == ESP_OK && board.fat32) {
        deck_store_load_dir(&s_store, kSdDeckDir);
    }
    int fb = deck_store_find(&s_store, s_store.settings.fallback_profile);
    s_profile_idx = (fb >= 0) ? fb : 0;

    s_view = {};
    s_view.flash_slot = -1;
    theme_nvs(false);
    sync_view_profile();

    bool healthy = s_has_nvs && board.display == ESP_OK && board.touch == ESP_OK;
    deck::confirm_first_boot(healthy);

    s_uart_ok = deck_transport_uart_init(s_store.settings.baud);
    s_last_touch_ms = cyd::hal_uptime_ms();

    bool pressed = false;
    unsigned released = 0;
    int tx = 0, ty = 0;
    bool full_dirty = true;
    bool hdr_dirty = false;
    uint64_t next_clock_ms = 0;

    for (;;) {
        uint64_t now_ms = cyd::hal_uptime_ms();

        /* Non-blocking NDJSON inbound polling. */
        while (s_uart_ok && deck_transport_uart_poll(&s_rx)) {
            handle_inbound(s_rx, now_ms, full_dirty, hdr_dirty);
        }

        /* Link timeout & keepalive. */
        if (s_view.linked && (now_ms - s_last_rx_ms > kLinkTimeoutMs)) {
            s_view.linked = false;
            hdr_dirty = true;
        }
        if (s_uart_ok && (now_ms - s_last_ping_ms >= 5000)) {
            s_last_ping_ms = now_ms;
            int n = deck_protocol_encode_ping(s_tx, sizeof(s_tx), now_ms);
            if (n > 0) deck_transport_uart_send(s_tx, n);
        }

        /* Clear expired press/ack flash with dirty-rect redraw. */
        if (s_view.flash_slot >= 0 && now_ms >= s_flash_until_ms) {
            int8_t old_slot = s_view.flash_slot;
            s_view.flash_slot = -1;
            s_view.flash_state = DECK_FLASH_NONE;
            render_rect(deck_ui_tile_rect(s_view.cols, s_view.rows, uint8_t(old_slot)));
        }

        /* Clock tick check (header dirty-rect only). */
        if (now_ms >= next_clock_ms) {
            update_clock_text(hdr_dirty);
            next_clock_ms = now_ms + 1000;
        }

        /* Release-gated resistive touch handling. */
        int x = 0, y = 0;
        bool down = (board.touch == ESP_OK) && cyd::hal_touch_poll(x, y);
        if (down) {
            if (!pressed) {
                tx = x;
                ty = y;
                pressed = true;
            }
            released = 0;
        } else if (pressed && ++released >= 3) {
            pressed = false;
            s_last_touch_ms = now_ms;
            if (s_view.sleeping) {
                s_view.sleeping = false;
                cyd::hal_display_resume();
                full_dirty = true;
            } else {
                deck_hit_t hit = deck_ui_hit_test(&s_view, tx, ty);
                if (hit == DECK_HIT_CONSOLE) {
                    if (deck::console_available()) {
                        cyd::hal_sd_unmount();
                        deck::return_to_console();
                    }
                } else if (hit == DECK_HIT_PREV && s_view.page_count > 1) {
                    s_view.active_page = uint8_t((s_view.active_page + s_view.page_count - 1) % s_view.page_count);
                    full_dirty = true;
                } else if (hit == DECK_HIT_NEXT && s_view.page_count > 1) {
                    s_view.active_page = uint8_t((s_view.active_page + 1) % s_view.page_count);
                    full_dirty = true;
                } else if (hit == DECK_HIT_HOST && s_store.profile_count > 1) {
                    s_profile_idx = (s_profile_idx + 1) % s_store.profile_count;
                    s_view.active_page = 0;
                    sync_view_profile();
                    full_dirty = true;
                } else if (hit == DECK_HIT_THEME) {
                    s_view.light_theme = !s_view.light_theme;
                    theme_nvs(true);
                    full_dirty = true;
                } else if (hit >= DECK_HIT_TILE_BASE) {
                    int slot = int(hit) - int(DECK_HIT_TILE_BASE);
                    send_tap(slot, now_ms);
                }
            }
        }

        /* Idle display suspend (0 = disabled). */
        if (!s_view.sleeping && !pressed && s_store.settings.idle_dim_ms > 0 &&
            (now_ms - s_last_touch_ms >= s_store.settings.idle_dim_ms)) {
            s_view.sleeping = true;
            cyd::hal_display_suspend();
        }

        /* Flicker-free rendering: full frame only when page/profile/theme changes. */
        if (!s_view.sleeping && board.display == ESP_OK) {
            if (full_dirty) {
                cyd::hal_render(deck_ui_pixel, &s_view);
                full_dirty = false;
                hdr_dirty = false;
            } else if (hdr_dirty) {
                render_rect(deck_ui_header_rect());
                hdr_dirty = false;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(15));
    }
}
