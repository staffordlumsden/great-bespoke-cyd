#include "cpz_protocol.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>

using namespace cpz;

int main() {
    // 1. Standard CRC-16/CCITT-FALSE check ("123456789" -> 0x29B1)
    const uint8_t tv[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    assert(crc16_ccitt_false(tv, sizeof(tv)) == 0x29B1);

    // 2. Encode & parse HEARTBEAT amidst ESP32 ROM boot log garbage
    uint8_t hb_frame[32]{};
    const size_t hb_len = encode_heartbeat(42, 1234567, LinkMode::MIRROR, hb_frame, sizeof(hb_frame));
    assert(hb_len == 5 + FRAME_OVERHEAD);

    std::vector<uint8_t> stream;
    const char *boot_log = "ets Jul 29 2019 12:21:46\r\nrst:0x1 (POWERON_RESET)\r\n\xAA\x00";
    stream.insert(stream.end(), reinterpret_cast<const uint8_t *>(boot_log),
                  reinterpret_cast<const uint8_t *>(boot_log) + std::strlen(boot_log));
    stream.insert(stream.end(), hb_frame, hb_frame + hb_len);

    uint8_t scratch[4 + MAX_PAYLOAD]{};
    FrameParser parser(scratch, sizeof(scratch));
    FrameView view{};
    bool crc_err = false;
    uint8_t bad_seq = 0;
    int got_frames = 0;

    for (uint8_t b : stream) {
        if (parser.feed(b, view, crc_err, bad_seq)) {
            ++got_frames;
            assert(view.msg_type == static_cast<uint8_t>(MsgType::HEARTBEAT));
            assert(view.seq == 42);
            Heartbeat hb{};
            assert(parse_heartbeat(view.payload, view.length, hb));
            assert(hb.uptime_ms == 1234567);
            assert(hb.current_mode == static_cast<uint8_t>(LinkMode::MIRROR));
        }
        assert(!crc_err);
    }
    assert(got_frames == 1);

    // 3. Corrupted CRC triggers crc_error with bad_seq, then recovers on next valid frame
    uint8_t bad_frame[32]{};
    std::memcpy(bad_frame, hb_frame, hb_len);
    bad_frame[hb_len - 1] ^= 0xFF;

    bool saw_crc_err = false;
    for (size_t i = 0; i < hb_len; ++i) {
        assert(!parser.feed(bad_frame[i], view, crc_err, bad_seq));
        if (crc_err) {
            saw_crc_err = true;
            assert(bad_seq == 42);
        }
    }
    assert(saw_crc_err);

    // Recovery after bad frame
    uint8_t ack_frame[16]{};
    const size_t ack_len = encode_ack(7, 42, AckStatus::BUSY, ack_frame, sizeof(ack_frame));
    assert(ack_len == 2 + FRAME_OVERHEAD);
    bool got_ack = false;
    for (size_t i = 0; i < ack_len; ++i) {
        if (parser.feed(ack_frame[i], view, crc_err, bad_seq)) {
            got_ack = true;
            assert(view.msg_type == static_cast<uint8_t>(MsgType::ACK_NACK));
            assert(view.seq == 7);
            assert(view.length == 2);
            assert(view.payload[0] == 42);
            assert(view.payload[1] == static_cast<uint8_t>(AckStatus::BUSY));
        }
    }
    assert(got_ack);

    // 4. Validate RAW and RLE rect payloads & bounds rejection
    uint8_t raw_payload[8 + 4 * 2] = {
        10, 0, 20, 0, 2, 0, 2, 0,
        0xF8, 0x00, 0x07, 0xE0, 0x00, 0x1F, 0xFF, 0xFF};
    RectHeader rh{};
    assert(validate_raw_rect(raw_payload, sizeof(raw_payload), rh));
    assert(rh.x == 10 && rh.y == 20 && rh.w == 2 && rh.h == 2);
    assert(!validate_raw_rect(raw_payload, sizeof(raw_payload) - 1, rh));

    uint8_t rle_payload[8 + 2 * 3] = {
        0, 0, 0, 0, 16, 0, 16, 0,
        200, 0x12, 0x34,
        56, 0xAB, 0xCD};
    assert(validate_rle_rect(rle_payload, sizeof(rle_payload), rh));
    assert(rh.w == 16 && rh.h == 16);

    // Zero run length must fail
    rle_payload[8] = 0;
    assert(!validate_rle_rect(rle_payload, sizeof(rle_payload), rh));

    // Out-of-bounds rect must fail
    uint8_t oob[8 + 2] = {65, 1, 0, 0, 1, 0, 1, 0, 0, 0}; // x=321
    assert(!validate_raw_rect(oob, sizeof(oob), rh));

    // 5. TOUCH_EVENT and KEY_EVENT round-trips
    uint8_t touch_frame[16]{};
    const size_t t_len = encode_touch(9, TouchState::DOWN, 319, 239, touch_frame, sizeof(touch_frame));
    assert(t_len == 5 + FRAME_OVERHEAD);
    bool got_touch = false;
    for (size_t i = 0; i < t_len; ++i) {
        if (parser.feed(touch_frame[i], view, crc_err, bad_seq)) {
            got_touch = true;
            assert(view.msg_type == static_cast<uint8_t>(MsgType::TOUCH_EVENT));
            assert(view.length == 5);
            assert(view.payload[0] == static_cast<uint8_t>(TouchState::DOWN));
            assert((view.payload[1] | (view.payload[2] << 8)) == 319);
            assert((view.payload[3] | (view.payload[4] << 8)) == 239);
        }
    }
    assert(got_touch);

    return 0;
}
