#include "deck_protocol.h"
#include "cJSON.h"

#include <stdio.h>
#include <string.h>

static void copy_str(char *dst, size_t cap, const cJSON *item) {
    if (!cap) return;
    dst[0] = '\0';
    if (!item || !cJSON_IsString(item) || !item->valuestring) return;
    size_t n = strlen(item->valuestring);
    if (n >= cap) n = cap - 1;
    memcpy(dst, item->valuestring, n);
    dst[n] = '\0';
}

static bool safe_json_str(char *dst, size_t cap, const char *src) {
    if (!dst || !cap || !src) return false;
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') {
            if (j + 2 >= cap) return false;
            dst[j++] = '\\';
            dst[j++] = (char)c;
        } else if (c >= 32 && c <= 126) {
            if (j + 1 >= cap) return false;
            dst[j++] = (char)c;
        }
    }
    dst[j] = '\0';
    return true;
}

void deck_framer_init(deck_line_framer_t *framer) {
    if (!framer) return;
    memset(framer, 0, sizeof(*framer));
}

deck_line_status_t deck_framer_feed(deck_line_framer_t *framer, uint8_t ch) {
    if (!framer) return DECK_LINE_NONE;

    if (ch == '\n') {
        if (framer->dropping) {
            framer->dropping = false;
            framer->len = 0;
            framer->buf[0] = '\0';
            framer->dropped_lines++;
            return DECK_LINE_TOO_LONG;
        }
        while (framer->len > 0 && framer->buf[framer->len - 1] == '\r') {
            framer->len--;
        }
        framer->buf[framer->len] = '\0';
        size_t final_len = framer->len;
        framer->len = 0;
        return final_len > 0 ? DECK_LINE_READY : DECK_LINE_NONE;
    }

    if (framer->dropping) {
        return DECK_LINE_NONE;
    }

    if (framer->len + 1 >= DECK_MAX_LINE_LEN) {
        framer->dropping = true;
        framer->len = 0;
        framer->buf[0] = '\0';
        return DECK_LINE_NONE;
    }

    framer->buf[framer->len++] = (char)ch;
    return DECK_LINE_NONE;
}

bool deck_valid_id(const char *id) {
    if (!id || id[0] == '\0') return false;
    size_t len = 0;
    for (const unsigned char *p = (const unsigned char *)id; *p != '\0'; ++p) {
        unsigned char c = *p;
        bool ok = (c >= 'A' && c <= 'Z') ||
                  (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') ||
                  c == '.' || c == '_' || c == '-';
        if (!ok) return false;
        if (c == '.' && p[1] == '.') return false;
        len++;
        if (len >= DECK_MAX_ID_LEN) return false;
    }
    return true;
}

bool deck_protocol_parse(const char *line, deck_msg_t *out) {
    if (!line || !out) return false;
    size_t len = strnlen(line, DECK_MAX_LINE_LEN);
    if (len == 0 || len >= DECK_MAX_LINE_LEN) return false;

    memset(out, 0, sizeof(*out));
    cJSON *root = cJSON_Parse(line);
    if (!root || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }

    const cJSON *type_item = cJSON_GetObjectItemCaseSensitive(root, "type");
    if (!cJSON_IsString(type_item) || !type_item->valuestring) {
        cJSON_Delete(root);
        return false;
    }

    const char *type = type_item->valuestring;
    bool ok = false;

    if (strcmp(type, "hello") == 0) {
        out->type = DECK_MSG_HELLO;
        const cJSON *proto = cJSON_GetObjectItemCaseSensitive(root, "proto");
        out->data.hello.proto = cJSON_IsNumber(proto) ? proto->valueint : 0;
        copy_str(out->data.hello.host_id, sizeof(out->data.hello.host_id),
                 cJSON_GetObjectItemCaseSensitive(root, "host_id"));
        copy_str(out->data.hello.os, sizeof(out->data.hello.os),
                 cJSON_GetObjectItemCaseSensitive(root, "os"));
        copy_str(out->data.hello.profile, sizeof(out->data.hello.profile),
                 cJSON_GetObjectItemCaseSensitive(root, "profile"));
        const cJSON *tok = cJSON_GetObjectItemCaseSensitive(root, "token_ok");
        out->data.hello.token_ok = cJSON_IsTrue(tok);
        ok = out->data.hello.proto == DECK_PROTO_VERSION &&
             deck_valid_id(out->data.hello.host_id) &&
             (out->data.hello.profile[0] == '\0' || deck_valid_id(out->data.hello.profile));
    } else if (strcmp(type, "ack") == 0) {
        out->type = DECK_MSG_ACK;
        const cJSON *seq = cJSON_GetObjectItemCaseSensitive(root, "seq");
        const cJSON *res = cJSON_GetObjectItemCaseSensitive(root, "ok");
        if (cJSON_IsNumber(seq) && seq->valuedouble >= 0 && cJSON_IsBool(res)) {
            out->data.ack.seq = (uint32_t)seq->valuedouble;
            out->data.ack.ok = cJSON_IsTrue(res);
            copy_str(out->data.ack.error, sizeof(out->data.ack.error),
                     cJSON_GetObjectItemCaseSensitive(root, "error"));
            ok = true;
        }
    } else if (strcmp(type, "state") == 0) {
        out->type = DECK_MSG_STATE;
        copy_str(out->data.state.profile, sizeof(out->data.state.profile),
                 cJSON_GetObjectItemCaseSensitive(root, "profile"));
        const cJSON *tiles = cJSON_GetObjectItemCaseSensitive(root, "tiles");
        if (cJSON_IsArray(tiles) &&
            (out->data.state.profile[0] == '\0' || deck_valid_id(out->data.state.profile))) {
            int count = cJSON_GetArraySize(tiles);
            if (count > DECK_MAX_STATE_TILES) count = DECK_MAX_STATE_TILES;
            for (int i = 0; i < count; ++i) {
                const cJSON *item = cJSON_GetArrayItem(tiles, i);
                if (!cJSON_IsObject(item)) continue;
                deck_state_tile_t *t = &out->data.state.tiles[out->data.state.tile_count];
                copy_str(t->id, sizeof(t->id), cJSON_GetObjectItemCaseSensitive(item, "id"));
                if (!deck_valid_id(t->id)) continue;
                copy_str(t->label, sizeof(t->label), cJSON_GetObjectItemCaseSensitive(item, "label"));
                t->active = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "active"));
                copy_str(t->color, sizeof(t->color), cJSON_GetObjectItemCaseSensitive(item, "color"));
                out->data.state.tile_count++;
            }
            ok = true;
        }
    } else if (strcmp(type, "ping") == 0) {
        out->type = DECK_MSG_PING;
        const cJSON *ts = cJSON_GetObjectItemCaseSensitive(root, "ts");
        out->data.ping.ts = (cJSON_IsNumber(ts) && ts->valuedouble >= 0) ? (uint64_t)ts->valuedouble : 0;
        ok = true;
    } else if (strcmp(type, "pong") == 0) {
        out->type = DECK_MSG_PONG;
        const cJSON *ts = cJSON_GetObjectItemCaseSensitive(root, "ts");
        out->data.ping.ts = (cJSON_IsNumber(ts) && ts->valuedouble >= 0) ? (uint64_t)ts->valuedouble : 0;
        ok = true;
    }

    cJSON_Delete(root);
    if (!ok) {
        memset(out, 0, sizeof(*out));
    }
    return ok;
}

int deck_protocol_encode_hello_ack(char *out, size_t cap, const deck_hello_ack_t *msg) {
    if (!out || !cap || !msg) return -1;
    char ver[32], prof[DECK_MAX_ID_LEN * 2];
    if (!safe_json_str(ver, sizeof(ver), msg->app_ver) ||
        !safe_json_str(prof, sizeof(prof), msg->active_profile)) {
        return -1;
    }
    int n = snprintf(out, cap,
                     "{\"type\":\"hello_ack\",\"proto\":%d,\"app_ver\":\"%s\",\"active_profile\":\"%s\",\"page\":%d}\n",
                     msg->proto > 0 ? msg->proto : DECK_PROTO_VERSION,
                     ver, prof, msg->page >= 0 ? msg->page : 0);
    return (n > 0 && (size_t)n < cap) ? n : -1;
}

int deck_protocol_encode_tap(char *out, size_t cap, const deck_tap_t *msg) {
    if (!out || !cap || !msg || !deck_valid_id(msg->action_id)) return -1;
    if (msg->profile[0] != '\0' && !deck_valid_id(msg->profile)) return -1;
    char prof[DECK_MAX_ID_LEN * 2], act[DECK_MAX_ID_LEN * 2];
    if (!safe_json_str(prof, sizeof(prof), msg->profile) ||
        !safe_json_str(act, sizeof(act), msg->action_id)) {
        return -1;
    }
    int n = snprintf(out, cap,
                     "{\"type\":\"tap\",\"seq\":%lu,\"profile\":\"%s\",\"action_id\":\"%s\"}\n",
                     (unsigned long)msg->seq, prof, act);
    return (n > 0 && (size_t)n < cap) ? n : -1;
}

int deck_protocol_encode_ping(char *out, size_t cap, uint64_t ts) {
    if (!out || !cap) return -1;
    int n = snprintf(out, cap, "{\"type\":\"ping\",\"ts\":%llu}\n", (unsigned long long)ts);
    return (n > 0 && (size_t)n < cap) ? n : -1;
}

int deck_protocol_encode_pong(char *out, size_t cap, uint64_t ts) {
    if (!out || !cap) return -1;
    int n = snprintf(out, cap, "{\"type\":\"pong\",\"ts\":%llu}\n", (unsigned long long)ts);
    return (n > 0 && (size_t)n < cap) ? n : -1;
}
