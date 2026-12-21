#include "cpz_protocol.h"
#include <cstring>

namespace cpz {
namespace {
inline uint16_t read_u16_le(const uint8_t *p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}
inline uint32_t read_u32_le(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
inline void write_u16_le(uint8_t *p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
}
inline void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}
} // namespace

uint16_t crc16_ccitt_false(const uint8_t *data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b) {
            if (crc & 0x8000U) {
                crc = static_cast<uint16_t>((crc << 1) ^ 0x1021U);
            } else {
                crc = static_cast<uint16_t>(crc << 1);
            }
        }
    }
    return crc;
}

size_t encode_frame(uint8_t msg_type, uint8_t seq, const uint8_t *payload,
                    uint16_t payload_len, uint8_t *out, size_t out_cap) {
    if (!out || payload_len > MAX_PAYLOAD ||
        out_cap < static_cast<size_t>(payload_len) + FRAME_OVERHEAD) {
        return 0;
    }
    if (payload_len > 0 && !payload) {
        return 0;
    }
    out[0] = PREAMBLE_0;
    out[1] = PREAMBLE_1;
    out[2] = msg_type;
    out[3] = seq;
    write_u16_le(out + 4, payload_len);
    if (payload_len > 0) {
        std::memcpy(out + 6, payload, payload_len);
    }
    const uint16_t crc = crc16_ccitt_false(out + 2, 4 + payload_len);
    write_u16_le(out + 6 + payload_len, crc);
    return static_cast<size_t>(payload_len) + FRAME_OVERHEAD;
}

size_t encode_heartbeat(uint8_t seq, uint32_t uptime_ms, LinkMode mode,
                        uint8_t *out, size_t out_cap) {
    uint8_t payload[5]{};
    write_u32_le(payload, uptime_ms);
    payload[4] = static_cast<uint8_t>(mode);
    return encode_frame(static_cast<uint8_t>(MsgType::HEARTBEAT), seq, payload,
                        sizeof(payload), out, out_cap);
}

size_t encode_ack(uint8_t seq, uint8_t ack_seq, AckStatus status,
                  uint8_t *out, size_t out_cap) {
    const uint8_t payload[2] = {ack_seq, static_cast<uint8_t>(status)};
    return encode_frame(static_cast<uint8_t>(MsgType::ACK_NACK), seq, payload,
                        sizeof(payload), out, out_cap);
}

size_t encode_touch(uint8_t seq, TouchState state, uint16_t x, uint16_t y,
                    uint8_t *out, size_t out_cap) {
    uint8_t payload[5]{};
    payload[0] = static_cast<uint8_t>(state);
    write_u16_le(payload + 1, x);
    write_u16_le(payload + 3, y);
    return encode_frame(static_cast<uint8_t>(MsgType::TOUCH_EVENT), seq, payload,
                        sizeof(payload), out, out_cap);
}

size_t encode_mode_set(uint8_t seq, LinkMode mode, uint8_t flags,
                       uint8_t *out, size_t out_cap) {
    const uint8_t payload[2] = {static_cast<uint8_t>(mode), flags};
    return encode_frame(static_cast<uint8_t>(MsgType::MODE_SET), seq, payload,
                        sizeof(payload), out, out_cap);
}

bool parse_rect_header(const uint8_t *payload, size_t len, RectHeader &out) {
    if (!payload || len < 8) {
        return false;
    }
    out.x = read_u16_le(payload + 0);
    out.y = read_u16_le(payload + 2);
    out.w = read_u16_le(payload + 4);
    out.h = read_u16_le(payload + 6);
    if (out.w == 0 || out.h == 0) {
        return false;
    }
    if (static_cast<int>(out.x) + static_cast<int>(out.w) > SCREEN_W ||
        static_cast<int>(out.y) + static_cast<int>(out.h) > SCREEN_H) {
        return false;
    }
    return true;
}

bool validate_raw_rect(const uint8_t *payload, size_t len, RectHeader &out) {
    if (!parse_rect_header(payload, len, out)) {
        return false;
    }
    const size_t expected = 8 + static_cast<size_t>(out.w) * static_cast<size_t>(out.h) * 2;
    return len == expected;
}

bool validate_rle_rect(const uint8_t *payload, size_t len, RectHeader &out) {
    if (!parse_rect_header(payload, len, out)) {
        return false;
    }
    if (len < 11 || ((len - 8) % 3) != 0) {
        return false;
    }
    const size_t expected_pixels =
        static_cast<size_t>(out.w) * static_cast<size_t>(out.h);
    size_t decoded_pixels = 0;
    for (size_t i = 8; i + 2 < len; i += 3) {
        const uint8_t run = payload[i];
        if (run == 0) {
            return false;
        }
        decoded_pixels += run;
        if (decoded_pixels > expected_pixels) {
            return false;
        }
    }
    return decoded_pixels == expected_pixels;
}

bool parse_key_event(const uint8_t *payload, size_t len, KeyEvent &out) {
    if (!payload || len != 5) {
        return false;
    }
    out.state = payload[0];
    out.mods = payload[1];
    out.keycode = read_u16_le(payload + 2);
    out.ascii = payload[4];
    return true;
}

bool parse_mode_set(const uint8_t *payload, size_t len, ModeSet &out) {
    if (!payload || len != 2 || payload[0] > 1) {
        return false;
    }
    out.mode = payload[0];
    out.flags = payload[1];
    return true;
}

bool parse_heartbeat(const uint8_t *payload, size_t len, Heartbeat &out) {
    if (!payload || len != 5) {
        return false;
    }
    out.uptime_ms = read_u32_le(payload);
    out.current_mode = payload[4];
    return true;
}

FrameParser::FrameParser(uint8_t *scratch, size_t scratch_cap)
    : buf_(scratch), cap_(scratch_cap) {
    reset();
}

void FrameParser::reset() {
    state_ = State::WAIT_AA;
    expected_len_ = 0;
    pos_ = 0;
    crc_lo_ = 0;
}

bool FrameParser::feed(uint8_t byte, FrameView &out, bool &crc_error,
                       uint8_t &bad_seq) {
    crc_error = false;
    bad_seq = 0;
    if (!buf_ || cap_ < 4 + MAX_PAYLOAD) {
        return false;
    }

    switch (state_) {
    case State::WAIT_AA:
        if (byte == PREAMBLE_0) {
            state_ = State::WAIT_55;
        }
        return false;

    case State::WAIT_55:
        if (byte == PREAMBLE_1) {
            pos_ = 0;
            state_ = State::READ_HDR;
        } else if (byte != PREAMBLE_0) {
            state_ = State::WAIT_AA;
        }
        return false;

    case State::READ_HDR:
        buf_[pos_++] = byte;
        if (pos_ == 4) {
            expected_len_ = read_u16_le(buf_ + 2);
            if (expected_len_ > MAX_PAYLOAD) {
                reset();
                if (byte == PREAMBLE_0) {
                    state_ = State::WAIT_55;
                }
                return false;
            }
            if (expected_len_ == 0) {
                state_ = State::READ_CRC_LO;
            } else {
                state_ = State::READ_PAYLOAD;
            }
        }
        return false;

    case State::READ_PAYLOAD:
        buf_[pos_++] = byte;
        if (pos_ == static_cast<size_t>(4) + expected_len_) {
            state_ = State::READ_CRC_LO;
        }
        return false;

    case State::READ_CRC_LO:
        crc_lo_ = byte;
        state_ = State::READ_CRC_HI;
        return false;

    case State::READ_CRC_HI: {
        const uint16_t rx_crc =
            static_cast<uint16_t>(crc_lo_) | (static_cast<uint16_t>(byte) << 8);
        const uint16_t calc_crc = crc16_ccitt_false(buf_, 4 + expected_len_);
        if (rx_crc == calc_crc) {
            out.msg_type = buf_[0];
            out.seq = buf_[1];
            out.length = expected_len_;
            out.payload = expected_len_ > 0 ? (buf_ + 4) : nullptr;
            reset();
            return true;
        }
        crc_error = true;
        bad_seq = buf_[1];
        reset();
        if (byte == PREAMBLE_0) {
            state_ = State::WAIT_55;
        }
        return false;
    }
    }
    reset();
    return false;
}

} // namespace cpz
