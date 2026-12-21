#ifndef DECK_PROTOCOL_H
#define DECK_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DECK_PROTO_VERSION      1
#define DECK_APP_VERSION        "0.1.0"
#define DECK_MAX_LINE_LEN       1024
#define DECK_MAX_ID_LEN         48
#define DECK_MAX_LABEL_LEN      24
#define DECK_MAX_OS_LEN         16
#define DECK_MAX_ERROR_LEN      64
#define DECK_MAX_COLOR_LEN      12
#define DECK_MAX_STATE_TILES    8

typedef enum {
    DECK_MSG_NONE = 0,
    DECK_MSG_HELLO,
    DECK_MSG_HELLO_ACK,
    DECK_MSG_TAP,
    DECK_MSG_ACK,
    DECK_MSG_STATE,
    DECK_MSG_PING,
    DECK_MSG_PONG
} deck_msg_type_t;

typedef struct {
    int proto;
    char host_id[DECK_MAX_ID_LEN];
    char os[DECK_MAX_OS_LEN];
    char profile[DECK_MAX_ID_LEN];
    bool token_ok;
} deck_hello_t;

typedef struct {
    int proto;
    char app_ver[16];
    char active_profile[DECK_MAX_ID_LEN];
    int page;
} deck_hello_ack_t;

typedef struct {
    uint32_t seq;
    char profile[DECK_MAX_ID_LEN];
    char action_id[DECK_MAX_ID_LEN];
} deck_tap_t;

typedef struct {
    uint32_t seq;
    bool ok;
    char error[DECK_MAX_ERROR_LEN];
} deck_ack_t;

typedef struct {
    char id[DECK_MAX_ID_LEN];
    char label[DECK_MAX_LABEL_LEN];
    bool active;
    char color[DECK_MAX_COLOR_LEN];
} deck_state_tile_t;

typedef struct {
    char profile[DECK_MAX_ID_LEN];
    uint8_t tile_count;
    deck_state_tile_t tiles[DECK_MAX_STATE_TILES];
} deck_state_t;

typedef struct {
    uint64_t ts;
} deck_ping_t;

typedef struct {
    deck_msg_type_t type;
    union {
        deck_hello_t hello;
        deck_hello_ack_t hello_ack;
        deck_tap_t tap;
        deck_ack_t ack;
        deck_state_t state;
        deck_ping_t ping;
    } data;
} deck_msg_t;

typedef enum {
    DECK_LINE_NONE = 0,
    DECK_LINE_READY,
    DECK_LINE_TOO_LONG
} deck_line_status_t;

typedef struct {
    char buf[DECK_MAX_LINE_LEN];
    size_t len;
    bool dropping;
    uint32_t dropped_lines;
} deck_line_framer_t;

void deck_framer_init(deck_line_framer_t *framer);

/* Feeds one byte into the NDJSON line framer.
 * Returns DECK_LINE_READY when a complete non-empty line is in framer->buf
 * (NUL-terminated, trailing CR stripped). On overflow, drops bytes until '\n'
 * and returns DECK_LINE_TOO_LONG once at the newline. */
deck_line_status_t deck_framer_feed(deck_line_framer_t *framer, uint8_t ch);

/* Validates an opaque identifier (host_id, profile_id, action_id).
 * Allows ASCII [A-Za-z0-9._-], non-empty, rejects "..", '/', '\\'. */
bool deck_valid_id(const char *id);

/* Parses one NUL-terminated NDJSON line into out. Returns true on success. */
bool deck_protocol_parse(const char *line, deck_msg_t *out);

/* Serialises outbound messages as single-line NDJSON ending in '\n'.
 * Returns bytes written (excluding NUL), or -1 on error / buffer too small. */
int deck_protocol_encode_hello_ack(char *out, size_t cap, const deck_hello_ack_t *msg);
int deck_protocol_encode_tap(char *out, size_t cap, const deck_tap_t *msg);
int deck_protocol_encode_ping(char *out, size_t cap, uint64_t ts);
int deck_protocol_encode_pong(char *out, size_t cap, uint64_t ts);

#ifdef __cplusplus
}
#endif

#endif /* DECK_PROTOCOL_H */
