#pragma once
#include "cpz_protocol.h"
#include <cstdint>

namespace cpz {

struct RectPacket {
    bool is_rle = false;
    uint8_t seq = 0;
    uint16_t len = 0;
    uint8_t payload[MAX_PAYLOAD]{};
};

struct BridgeStats {
    uint32_t frames_rx = 0;
    uint32_t crc_errors = 0;
    uint32_t keys_rx = 0;
    uint64_t last_rx_ms = 0;
};

bool bridge_init(uint32_t baud);
bool bridge_set_baud(uint32_t baud);
uint32_t bridge_get_baud();

void bridge_set_mode(LinkMode mode);
LinkMode bridge_get_mode();

BridgeStats bridge_stats();

// Pop next queued rect for rendering (waits up to wait_ms).
// Caller MUST return the packet with bridge_release_rect(pkt).
RectPacket *bridge_take_rect(uint32_t wait_ms);
void bridge_release_rect(RectPacket *pkt);

bool bridge_poll_mode(ModeSet &out);
bool bridge_poll_key(KeyEvent &out);

void bridge_send_touch(TouchState state, uint16_t x, uint16_t y);
void bridge_send_mode(LinkMode mode, uint8_t flags);

} // namespace cpz
