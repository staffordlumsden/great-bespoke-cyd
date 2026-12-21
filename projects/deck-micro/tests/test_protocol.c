#include "deck_protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void feed_str(deck_line_framer_t *f, const char *s, deck_line_status_t *last) {
    *last = DECK_LINE_NONE;
    for (size_t i = 0; s[i] != '\0'; ++i) {
        deck_line_status_t st = deck_framer_feed(f, (uint8_t)s[i]);
        if (st != DECK_LINE_NONE) *last = st;
    }
}

int main(void) {
    /* 1. ID validation */
    assert(deck_valid_id("mac_home"));
    assert(deck_valid_id("audio.mic_toggle"));
    assert(deck_valid_id("linux-homelab-01"));
    assert(!deck_valid_id(""));
    assert(!deck_valid_id("../etc/passwd"));
    assert(!deck_valid_id("a/b"));
    assert(!deck_valid_id("a\\b"));
    assert(!deck_valid_id("a b"));

    /* 2. Framer: normal line + CRLF + empty line ignore */
    deck_line_framer_t f;
    deck_framer_init(&f);
    deck_line_status_t st;
    feed_str(&f, "\n\r\n{\"type\":\"ping\",\"ts\":42}\r\n", &st);
    assert(st == DECK_LINE_READY);
    assert(strcmp(f.buf, "{\"type\":\"ping\",\"ts\":42}") == 0);

    /* 3. Framer: oversized line truncation & recovery */
    for (int i = 0; i < DECK_MAX_LINE_LEN + 25; ++i) {
        st = deck_framer_feed(&f, 'A');
        assert(st == DECK_LINE_NONE);
    }
    st = deck_framer_feed(&f, '\n');
    assert(st == DECK_LINE_TOO_LONG);
    assert(f.dropped_lines == 1);
    feed_str(&f, "{\"type\":\"pong\",\"ts\":99}\n", &st);
    assert(st == DECK_LINE_READY);

    /* 4. Parse hello */
    deck_msg_t msg;
    assert(deck_protocol_parse(
        "{\"type\":\"hello\",\"proto\":1,\"host_id\":\"mac_home\",\"os\":\"darwin\",\"profile\":\"mac_home\",\"token_ok\":true}",
        &msg));
    assert(msg.type == DECK_MSG_HELLO);
    assert(msg.data.hello.proto == 1);
    assert(strcmp(msg.data.hello.host_id, "mac_home") == 0);
    assert(msg.data.hello.token_ok == true);

    /* Wrong proto rejected */
    assert(!deck_protocol_parse("{\"type\":\"hello\",\"proto\":99,\"host_id\":\"mac_home\"}", &msg));

    /* Malformed JSON rejected cleanly */
    assert(!deck_protocol_parse("{not valid json", &msg));

    /* 5. Parse ack */
    assert(deck_protocol_parse("{\"type\":\"ack\",\"seq\":7,\"ok\":true,\"error\":\"\"}", &msg));
    assert(msg.type == DECK_MSG_ACK && msg.data.ack.seq == 7 && msg.data.ack.ok);

    /* 6. Parse state */
    assert(deck_protocol_parse(
        "{\"type\":\"state\",\"profile\":\"mac_home\",\"tiles\":[{\"id\":\"audio.mic_toggle\",\"label\":\"Muted\",\"active\":true,\"color\":\"red\"}]}",
        &msg));
    assert(msg.type == DECK_MSG_STATE);
    assert(msg.data.state.tile_count == 1);
    assert(strcmp(msg.data.state.tiles[0].id, "audio.mic_toggle") == 0);
    assert(strcmp(msg.data.state.tiles[0].label, "Muted") == 0);
    assert(msg.data.state.tiles[0].active);
    assert(strcmp(msg.data.state.tiles[0].color, "red") == 0);

    /* 7. Encode hello_ack, tap, ping, pong */
    char tx[DECK_MAX_LINE_LEN];
    deck_hello_ack_t ha = {.proto = 1, .app_ver = "0.1.0", .active_profile = "mac_home", .page = 0};
    int n = deck_protocol_encode_hello_ack(tx, sizeof(tx), &ha);
    assert(n > 0 && tx[n - 1] == '\n');
    assert(strstr(tx, "\"hello_ack\"") != NULL);

    deck_tap_t tap = {.seq = 12, .profile = "mac_home", .action_id = "app.open_terminal"};
    n = deck_protocol_encode_tap(tx, sizeof(tx), &tap);
    assert(n > 0 && strstr(tx, "\"seq\":12") != NULL);

    /* Reject invalid action_id (no raw shell injection) */
    deck_tap_t bad_tap = {.seq = 13, .profile = "mac_home", .action_id = "rm -rf /"};
    assert(deck_protocol_encode_tap(tx, sizeof(tx), &bad_tap) < 0);

    n = deck_protocol_encode_ping(tx, sizeof(tx), 12345);
    assert(n > 0 && strcmp(tx, "{\"type\":\"ping\",\"ts\":12345}\n") == 0);
    n = deck_protocol_encode_pong(tx, sizeof(tx), 12345);
    assert(n > 0 && strcmp(tx, "{\"type\":\"pong\",\"ts\":12345}\n") == 0);

    puts("PASS: deck_protocol framing, truncation, validation, parse & encode");
    return 0;
}
