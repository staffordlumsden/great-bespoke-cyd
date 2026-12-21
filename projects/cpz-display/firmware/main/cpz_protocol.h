#pragma once
#include <cstddef>
#include <cstdint>

namespace cpz {

constexpr uint8_t PREAMBLE_0 = 0xAA;
constexpr uint8_t PREAMBLE_1 = 0x55;
constexpr size_t MAX_PAYLOAD = 16384;
constexpr size_t FRAME_OVERHEAD = 8; // 2 preamble + 4 header + 2 crc16
constexpr size_t MAX_FRAME_BYTES = MAX_PAYLOAD + FRAME_OVERHEAD;
constexpr int SCREEN_W = 320;
constexpr int SCREEN_H = 240;

enum class MsgType : uint8_t {
    DISP_RECT_RAW = 0x01,
    DISP_RECT_RLE = 0x02,
    KEY_EVENT = 0x03,
    TOUCH_EVENT = 0x04,
    MODE_SET = 0x05,
    HEARTBEAT = 0x06,
    ACK_NACK = 0x07,
};

enum class LinkMode : uint8_t {
    KEYBOARD = 0,
    MIRROR = 1,
};

enum class AckStatus : uint8_t {
    OK = 0,
    CRC_ERR = 1,
    BUSY = 2,
};

enum class TouchState : uint8_t {
    UP = 0,
    DOWN = 1,
    MOVE = 2,
};

struct RectHeader {
    uint16_t x = 0;
    uint16_t y = 0;
    uint16_t w = 0;
    uint16_t h = 0;
};

struct KeyEvent {
    uint8_t state = 0;
    uint8_t mods = 0;
    uint16_t keycode = 0;
    uint8_t ascii = 0;
};

struct TouchEvent {
    uint8_t state = 0;
    uint16_t x = 0;
    uint16_t y = 0;
};

struct ModeSet {
    uint8_t mode = 0;
    uint8_t flags = 0;
};

struct Heartbeat {
    uint32_t uptime_ms = 0;
    uint8_t current_mode = 0;
};

struct FrameView {
    uint8_t msg_type = 0;
    uint8_t seq = 0;
    uint16_t length = 0;
    const uint8_t *payload = nullptr;
};

uint16_t crc16_ccitt_false(const uint8_t *data, size_t len);

// Encodes a CPZ-CYD v1 frame into `out` (must have >= payload_len + FRAME_OVERHEAD bytes).
// Returns total encoded frame bytes, or 0 on invalid arguments.
size_t encode_frame(uint8_t msg_type, uint8_t seq, const uint8_t *payload,
                    uint16_t payload_len, uint8_t *out, size_t out_cap);

size_t encode_heartbeat(uint8_t seq, uint32_t uptime_ms, LinkMode mode,
                        uint8_t *out, size_t out_cap);
size_t encode_ack(uint8_t seq, uint8_t ack_seq, AckStatus status,
                  uint8_t *out, size_t out_cap);
size_t encode_touch(uint8_t seq, TouchState state, uint16_t x, uint16_t y,
                    uint8_t *out, size_t out_cap);
size_t encode_mode_set(uint8_t seq, LinkMode mode, uint8_t flags,
                       uint8_t *out, size_t out_cap);

bool parse_rect_header(const uint8_t *payload, size_t len, RectHeader &out);
bool validate_raw_rect(const uint8_t *payload, size_t len, RectHeader &out);
bool validate_rle_rect(const uint8_t *payload, size_t len, RectHeader &out);
bool parse_key_event(const uint8_t *payload, size_t len, KeyEvent &out);
bool parse_mode_set(const uint8_t *payload, size_t len, ModeSet &out);
bool parse_heartbeat(const uint8_t *payload, size_t len, Heartbeat &out);

// Streaming parser for CPZ-CYD v1 frames. Caller supplies a scratch buffer of
// size >= MAX_PAYLOAD + 4 (for header + payload) to keep task stacks tiny.
class FrameParser {
  public:
    FrameParser(uint8_t *scratch, size_t scratch_cap);

    void reset();

    // Feeds one byte. Returns true when a CRC-verified frame is ready in `out`.
    // Sets `crc_error` true if a frame completed header+payload but failed CRC.
    bool feed(uint8_t byte, FrameView &out, bool &crc_error, uint8_t &bad_seq);

  private:
    enum class State : uint8_t {
        WAIT_AA,
        WAIT_55,
        READ_HDR,
        READ_PAYLOAD,
        READ_CRC_LO,
        READ_CRC_HI,
    };

    uint8_t *buf_ = nullptr;
    size_t cap_ = 0;
    State state_ = State::WAIT_AA;
    uint16_t expected_len_ = 0;
    size_t pos_ = 0;
    uint8_t crc_lo_ = 0;
};

} // namespace cpz
