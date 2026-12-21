#include "serial_bridge.h"
#include "cyd_hal.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <atomic>
#include <cstring>

namespace cpz {
namespace {

constexpr size_t UART_RX_BUF = 32768;
constexpr size_t UART_TX_BUF = 2048;
constexpr size_t RECT_POOL_COUNT = 3;

uint8_t parser_scratch[4 + MAX_PAYLOAD]{};
uint8_t rx_chunk[1024]{};
RectPacket rect_pool[RECT_POOL_COUNT]{};

QueueHandle_t free_rect_q = nullptr;
QueueHandle_t pending_rect_q = nullptr;
QueueHandle_t mode_q = nullptr;
QueueHandle_t key_q = nullptr;

std::atomic<uint32_t> current_baud{921600};
std::atomic<uint8_t> current_mode{static_cast<uint8_t>(LinkMode::KEYBOARD)};
std::atomic<uint32_t> stat_frames_rx{0};
std::atomic<uint32_t> stat_crc_errors{0};
std::atomic<uint32_t> stat_keys_rx{0};
std::atomic<uint64_t> stat_last_rx_ms{0};
std::atomic<uint8_t> tx_seq{0};

bool initialized = false;

void write_frame_bytes(const uint8_t *buf, size_t len) {
    if (buf && len > 0) {
        uart_write_bytes(UART_NUM_0, reinterpret_cast<const char *>(buf), len);
    }
}

void send_ack_frame(uint8_t ack_seq, AckStatus status) {
    uint8_t out[16];
    const uint8_t seq = tx_seq.fetch_add(1, std::memory_order_relaxed);
    const size_t n = encode_ack(seq, ack_seq, status, out, sizeof(out));
    write_frame_bytes(out, n);
}

void send_heartbeat_frame() {
    uint8_t out[16];
    const uint8_t seq = tx_seq.fetch_add(1, std::memory_order_relaxed);
    const uint32_t up = static_cast<uint32_t>(cyd::hal_uptime_ms());
    const auto mode = static_cast<LinkMode>(current_mode.load(std::memory_order_relaxed));
    const size_t n = encode_heartbeat(seq, up, mode, out, sizeof(out));
    write_frame_bytes(out, n);
}

void handle_frame(const FrameView &f) {
    stat_frames_rx.fetch_add(1, std::memory_order_relaxed);
    stat_last_rx_ms.store(cyd::hal_uptime_ms(), std::memory_order_relaxed);

    const auto type = static_cast<MsgType>(f.msg_type);
    switch (type) {
    case MsgType::HEARTBEAT: {
        Heartbeat hb{};
        if (parse_heartbeat(f.payload, f.length, hb)) {
            send_heartbeat_frame();
        }
        break;
    }

    case MsgType::MODE_SET: {
        ModeSet ms{};
        if (parse_mode_set(f.payload, f.length, ms)) {
            current_mode.store(ms.mode, std::memory_order_relaxed);
            xQueueOverwrite(mode_q, &ms);
            send_ack_frame(f.seq, AckStatus::OK);
        }
        break;
    }

    case MsgType::KEY_EVENT: {
        KeyEvent ke{};
        if (parse_key_event(f.payload, f.length, ke)) {
            stat_keys_rx.fetch_add(1, std::memory_order_relaxed);
            xQueueSend(key_q, &ke, 0);
        }
        break;
    }

    case MsgType::DISP_RECT_RAW:
    case MsgType::DISP_RECT_RLE: {
        const bool is_rle = (type == MsgType::DISP_RECT_RLE);
        RectHeader rh{};
        const bool valid = is_rle ? validate_rle_rect(f.payload, f.length, rh)
                                  : validate_raw_rect(f.payload, f.length, rh);
        if (!valid) {
            send_ack_frame(f.seq, AckStatus::CRC_ERR);
            break;
        }
        RectPacket *pkt = nullptr;
        if (xQueueReceive(free_rect_q, &pkt, 0) != pdTRUE || !pkt) {
            send_ack_frame(f.seq, AckStatus::BUSY);
            break;
        }
        pkt->is_rle = is_rle;
        pkt->seq = f.seq;
        pkt->len = f.length;
        if (f.length > 0 && f.payload) {
            std::memcpy(pkt->payload, f.payload, f.length);
        }
        if (xQueueSend(pending_rect_q, &pkt, 0) != pdTRUE) {
            xQueueSend(free_rect_q, &pkt, 0);
            send_ack_frame(f.seq, AckStatus::BUSY);
            break;
        }
        send_ack_frame(f.seq, AckStatus::OK);
        break;
    }

    default:
        break;
    }
}

void uart_rx_task(void *) {
    FrameParser parser(parser_scratch, sizeof(parser_scratch));
    for (;;) {
        const int n = uart_read_bytes(UART_NUM_0, rx_chunk, sizeof(rx_chunk),
                                      pdMS_TO_TICKS(10));
        if (n <= 0) {
            continue;
        }
        for (int i = 0; i < n; ++i) {
            FrameView frame{};
            bool crc_err = false;
            uint8_t bad_seq = 0;
            if (parser.feed(rx_chunk[i], frame, crc_err, bad_seq)) {
                handle_frame(frame);
            } else if (crc_err) {
                stat_crc_errors.fetch_add(1, std::memory_order_relaxed);
                send_ack_frame(bad_seq, AckStatus::CRC_ERR);
            }
        }
    }
}

} // namespace

bool bridge_init(uint32_t baud) {
    if (initialized) {
        return true;
    }
    uart_config_t cfg{};
    cfg.baud_rate = static_cast<int>(baud);
    cfg.data_bits = UART_DATA_8_BITS;
    cfg.parity = UART_PARITY_DISABLE;
    cfg.stop_bits = UART_STOP_BITS_1;
    cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    cfg.source_clk = UART_SCLK_DEFAULT;

    if (uart_driver_install(UART_NUM_0, UART_RX_BUF, UART_TX_BUF, 0, nullptr, 0) != ESP_OK) {
        // Driver might already be installed; attempt reconfig
        if (uart_set_baudrate(UART_NUM_0, baud) != ESP_OK) {
            return false;
        }
    } else {
        uart_param_config(UART_NUM_0, &cfg);
    }
    current_baud.store(baud, std::memory_order_relaxed);

    free_rect_q = xQueueCreate(RECT_POOL_COUNT, sizeof(RectPacket *));
    pending_rect_q = xQueueCreate(RECT_POOL_COUNT, sizeof(RectPacket *));
    mode_q = xQueueCreate(1, sizeof(ModeSet));
    key_q = xQueueCreate(16, sizeof(KeyEvent));
    if (!free_rect_q || !pending_rect_q || !mode_q || !key_q) {
        return false;
    }
    for (size_t i = 0; i < RECT_POOL_COUNT; ++i) {
        RectPacket *ptr = &rect_pool[i];
        xQueueSend(free_rect_q, &ptr, 0);
    }

    if (xTaskCreatePinnedToCore(uart_rx_task, "cpz_uart_rx", 4096, nullptr, 6,
                                nullptr, 0) != pdPASS) {
        return false;
    }
    initialized = true;
    return true;
}

bool bridge_set_baud(uint32_t baud) {
    if (uart_set_baudrate(UART_NUM_0, baud) != ESP_OK) {
        return false;
    }
    current_baud.store(baud, std::memory_order_relaxed);
    return true;
}

uint32_t bridge_get_baud() {
    return current_baud.load(std::memory_order_relaxed);
}

void bridge_set_mode(LinkMode mode) {
    current_mode.store(static_cast<uint8_t>(mode), std::memory_order_relaxed);
}

LinkMode bridge_get_mode() {
    return static_cast<LinkMode>(current_mode.load(std::memory_order_relaxed));
}

BridgeStats bridge_stats() {
    BridgeStats s{};
    s.frames_rx = stat_frames_rx.load(std::memory_order_relaxed);
    s.crc_errors = stat_crc_errors.load(std::memory_order_relaxed);
    s.keys_rx = stat_keys_rx.load(std::memory_order_relaxed);
    s.last_rx_ms = stat_last_rx_ms.load(std::memory_order_relaxed);
    return s;
}

RectPacket *bridge_take_rect(uint32_t wait_ms) {
    if (!pending_rect_q) {
        return nullptr;
    }
    RectPacket *pkt = nullptr;
    if (xQueueReceive(pending_rect_q, &pkt, pdMS_TO_TICKS(wait_ms)) == pdTRUE) {
        return pkt;
    }
    return nullptr;
}

void bridge_release_rect(RectPacket *pkt) {
    if (free_rect_q && pkt) {
        xQueueSend(free_rect_q, &pkt, portMAX_DELAY);
    }
}

bool bridge_poll_mode(ModeSet &out) {
    return mode_q && xQueueReceive(mode_q, &out, 0) == pdTRUE;
}

bool bridge_poll_key(KeyEvent &out) {
    return key_q && xQueueReceive(key_q, &out, 0) == pdTRUE;
}

void bridge_send_touch(TouchState state, uint16_t x, uint16_t y) {
    if (!initialized) {
        return;
    }
    uint8_t out[16];
    const uint8_t seq = tx_seq.fetch_add(1, std::memory_order_relaxed);
    const size_t n = encode_touch(seq, state, x, y, out, sizeof(out));
    write_frame_bytes(out, n);
}

void bridge_send_mode(LinkMode mode, uint8_t flags) {
    if (!initialized) {
        return;
    }
    uint8_t out[16];
    const uint8_t seq = tx_seq.fetch_add(1, std::memory_order_relaxed);
    const size_t n = encode_mode_set(seq, mode, flags, out, sizeof(out));
    write_frame_bytes(out, n);
}

} // namespace cpz
