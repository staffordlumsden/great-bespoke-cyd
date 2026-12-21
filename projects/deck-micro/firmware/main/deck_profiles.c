#include "deck_profiles.h"
#include "cJSON.h"

#include <stdio.h>
#include <string.h>

static char s_file_buf[DECK_MAX_FILE_BYTES + 1];
static deck_profile_t s_tmp_profile;
static deck_profile_t s_parsed_profile;

static void copy_cstr(char *dst, size_t cap, const char *src) {
    if (!cap) return;
    dst[0] = '\0';
    if (!src) return;
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void copy_jstr(char *dst, size_t cap, const cJSON *item) {
    if (!cap) return;
    dst[0] = '\0';
    if (!item || !cJSON_IsString(item) || !item->valuestring) return;
    copy_cstr(dst, cap, item->valuestring);
}

static void populate_builtin_fallback(deck_profile_t *p) {
    memset(p, 0, sizeof(*p));
    p->loaded = true;
    copy_cstr(p->profile_id, sizeof(p->profile_id), "default");
    copy_cstr(p->title, sizeof(p->title), "Default Deck");
    p->cols = 3;
    p->rows = 2;
    p->page_count = 1;
    copy_cstr(p->pages[0].name, sizeof(p->pages[0].name), "Core");

    static const struct {
        const char *label;
        const char *action;
        bool stateful;
    } defaults[6] = {
        {"Mute", "audio.mic_toggle", true},
        {"Terminal", "app.open_terminal", false},
        {"Build", "dev.run_build", false},
        {"Status", "sys.status_ping", true},
        {"Lock", "sys.lock_screen", false},
        {"Reload", "deck.refresh_state", false},
    };
    for (int i = 0; i < 6; ++i) {
        deck_tile_t *t = &p->pages[0].tiles[i];
        t->slot = (uint8_t)i;
        t->present = true;
        t->stateful = defaults[i].stateful;
        copy_cstr(t->label, sizeof(t->label), defaults[i].label);
        copy_cstr(t->action_id, sizeof(t->action_id), defaults[i].action);
    }
}

void deck_store_init(deck_store_t *store) {
    if (!store) return;
    memset(store, 0, sizeof(*store));
    store->settings.baud = 115200;
    copy_cstr(store->settings.fallback_profile, sizeof(store->settings.fallback_profile), "default");
    store->settings.backlight = 100;
    store->settings.idle_dim_ms = 300000;
    populate_builtin_fallback(&store->profiles[0]);
    store->profile_count = 1;
}

bool deck_settings_parse_json(const char *json, deck_settings_t *settings) {
    if (!json || !settings) return false;
    cJSON *root = cJSON_Parse(json);
    if (!root || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }

    const cJSON *baud = cJSON_GetObjectItemCaseSensitive(root, "baud");
    if (cJSON_IsNumber(baud) && (baud->valueint == 115200 || baud->valueint == 460800)) {
        settings->baud = (uint32_t)baud->valueint;
    }
    const cJSON *fb = cJSON_GetObjectItemCaseSensitive(root, "fallback_profile");
    if (cJSON_IsString(fb) && fb->valuestring && deck_valid_id(fb->valuestring)) {
        copy_cstr(settings->fallback_profile, sizeof(settings->fallback_profile), fb->valuestring);
    }
    const cJSON *bl = cJSON_GetObjectItemCaseSensitive(root, "backlight");
    if (cJSON_IsNumber(bl) && bl->valueint >= 10 && bl->valueint <= 100) {
        settings->backlight = (uint8_t)bl->valueint;
    }
    const cJSON *idle = cJSON_GetObjectItemCaseSensitive(root, "idle_dim_s");
    if (cJSON_IsNumber(idle) && idle->valueint >= 0 && idle->valueint <= 86400) {
        settings->idle_dim_ms = (uint32_t)idle->valueint * 1000U;
    }
    cJSON_Delete(root);
    return true;
}

bool deck_profile_parse_json(const char *json, deck_profile_t *out) {
    if (!json || !out) return false;
    cJSON *root = cJSON_Parse(json);
    if (!root || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }

    deck_profile_t *tmp_p = &s_tmp_profile;
    memset(tmp_p, 0, sizeof(*tmp_p));
#define tmp (*tmp_p)
    copy_jstr(tmp.profile_id, sizeof(tmp.profile_id),
              cJSON_GetObjectItemCaseSensitive(root, "profile_id"));
    if (!deck_valid_id(tmp.profile_id)) {
        cJSON_Delete(root);
        return false;
    }
    copy_jstr(tmp.title, sizeof(tmp.title),
              cJSON_GetObjectItemCaseSensitive(root, "title"));
    if (tmp.title[0] == '\0') {
        copy_cstr(tmp.title, sizeof(tmp.title), tmp.profile_id);
    }

    tmp.cols = 3;
    tmp.rows = 2;
    const cJSON *grid = cJSON_GetObjectItemCaseSensitive(root, "grid");
    if (cJSON_IsObject(grid)) {
        const cJSON *cols = cJSON_GetObjectItemCaseSensitive(grid, "cols");
        const cJSON *rows = cJSON_GetObjectItemCaseSensitive(grid, "rows");
        if (cJSON_IsNumber(cols) && cols->valueint >= 1 && cols->valueint <= 4) {
            tmp.cols = (uint8_t)cols->valueint;
        }
        if (cJSON_IsNumber(rows) && rows->valueint >= 1 && rows->valueint <= 2) {
            tmp.rows = (uint8_t)rows->valueint;
        }
    }

    const cJSON *pages = cJSON_GetObjectItemCaseSensitive(root, "pages");
    if (!cJSON_IsArray(pages) || cJSON_GetArraySize(pages) == 0) {
        cJSON_Delete(root);
        return false;
    }

    int page_total = cJSON_GetArraySize(pages);
    if (page_total > DECK_MAX_PAGES) page_total = DECK_MAX_PAGES;
    for (int pi = 0; pi < page_total; ++pi) {
        const cJSON *pj = cJSON_GetArrayItem(pages, pi);
        if (!cJSON_IsObject(pj)) continue;
        deck_page_t *page = &tmp.pages[tmp.page_count];
        copy_jstr(page->name, sizeof(page->name), cJSON_GetObjectItemCaseSensitive(pj, "name"));
        if (page->name[0] == '\0') {
            snprintf(page->name, sizeof(page->name), "P%d", tmp.page_count + 1);
        }
        const cJSON *tiles = cJSON_GetObjectItemCaseSensitive(pj, "tiles");
        if (cJSON_IsArray(tiles)) {
            int max_slots = tmp.cols * tmp.rows;
            if (max_slots > DECK_MAX_TILES_PER_PAGE) max_slots = DECK_MAX_TILES_PER_PAGE;
            int nt = cJSON_GetArraySize(tiles);
            for (int ti = 0; ti < nt; ++ti) {
                const cJSON *tj = cJSON_GetArrayItem(tiles, ti);
                if (!cJSON_IsObject(tj)) continue;
                const cJSON *slot_j = cJSON_GetObjectItemCaseSensitive(tj, "slot");
                int slot = cJSON_IsNumber(slot_j) ? slot_j->valueint : ti;
                if (slot < 0 || slot >= max_slots) continue;
                char action_buf[DECK_MAX_ID_LEN];
                copy_jstr(action_buf, sizeof(action_buf),
                          cJSON_GetObjectItemCaseSensitive(tj, "action_id"));
                if (!deck_valid_id(action_buf)) continue;
                deck_tile_t *t = &page->tiles[slot];
                t->slot = (uint8_t)slot;
                t->present = true;
                t->stateful = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(tj, "stateful"));
                copy_jstr(t->label, sizeof(t->label), cJSON_GetObjectItemCaseSensitive(tj, "label"));
                if (t->label[0] == '\0') {
                    copy_cstr(t->label, sizeof(t->label), action_buf);
                }
                copy_cstr(t->action_id, sizeof(t->action_id), action_buf);
                copy_jstr(t->color, sizeof(t->color), cJSON_GetObjectItemCaseSensitive(tj, "color"));
            }
        }
        tmp.page_count++;
    }

    cJSON_Delete(root);
    if (tmp_p->page_count == 0) {
        return false;
    }
    tmp_p->loaded = true;
    *out = *tmp_p;
#undef tmp
    return true;
}

static bool read_file_bounded(const char *path, char *out, size_t max_bytes) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    size_t n = fread(out, 1, max_bytes, f);
    bool overflow = !feof(f) && n == max_bytes;
    fclose(f);
    if (overflow || n == 0) return false;
    out[n] = '\0';
    return true;
}

int deck_store_find(const deck_store_t *store, const char *profile_id) {
    if (!store || !profile_id || profile_id[0] == '\0') return -1;
    for (int i = 0; i < store->profile_count; ++i) {
        if (store->profiles[i].loaded &&
            strcmp(store->profiles[i].profile_id, profile_id) == 0) {
            return i;
        }
    }
    return -1;
}

int deck_store_load_profile(deck_store_t *store, const char *base_dir, const char *id) {
    if (!store || !base_dir || !deck_valid_id(id)) return -1;
    int existing = deck_store_find(store, id);

    char path[256];
    int pn = snprintf(path, sizeof(path), "%s/profiles/%s.json", base_dir, id);
    if (pn <= 0 || (size_t)pn >= sizeof(path)) return existing;

    if (!read_file_bounded(path, s_file_buf, DECK_MAX_FILE_BYTES)) {
        return existing;
    }

    if (!deck_profile_parse_json(s_file_buf, &s_parsed_profile)) {
        return existing;
    }

    if (existing >= 0) {
        store->profiles[existing] = s_parsed_profile;
        return existing;
    }
    if (store->profile_count < DECK_MAX_PROFILES) {
        int idx = store->profile_count++;
        store->profiles[idx] = s_parsed_profile;
        return idx;
    }
    /* Replace slot 1..N-1 if full, preserving slot 0 fallback if needed. */
    store->profiles[DECK_MAX_PROFILES - 1] = s_parsed_profile;
    return DECK_MAX_PROFILES - 1;
}

bool deck_store_load_dir(deck_store_t *store, const char *base_dir) {
    if (!store || !base_dir) return false;
    deck_store_init(store);

    char path[256];
    bool loaded_any = false;
    int pn = snprintf(path, sizeof(path), "%s/settings.json", base_dir);
    if (pn > 0 && (size_t)pn < sizeof(path)) {
        if (read_file_bounded(path, s_file_buf, DECK_MAX_FILE_BYTES)) {
            if (deck_settings_parse_json(s_file_buf, &store->settings)) {
                loaded_any = true;
            }
        }
    }

    if (store->settings.fallback_profile[0] != '\0') {
        if (deck_store_load_profile(store, base_dir, store->settings.fallback_profile) >= 0) {
            loaded_any = true;
        }
    }

    static const char *const common_ids[] = {"mac_home", "mac_work", "linux_homelab"};
    for (size_t i = 0; i < sizeof(common_ids) / sizeof(common_ids[0]); ++i) {
        if (deck_store_find(store, common_ids[i]) >= 0) continue;
        if (deck_store_load_profile(store, base_dir, common_ids[i]) >= 0) {
            loaded_any = true;
        }
    }

    return loaded_any;
}

uint32_t deck_store_apply_state(deck_store_t *store, const deck_state_t *state,
                                int active_profile_idx, int active_page) {
    if (!store || !state) return 0;
    int idx = state->profile[0] ? deck_store_find(store, state->profile) : active_profile_idx;
    if (idx < 0 || idx >= store->profile_count) return 0;

    deck_profile_t *p = &store->profiles[idx];
    uint32_t changed_mask = 0;

    for (uint8_t si = 0; si < state->tile_count; ++si) {
        const deck_state_tile_t *st = &state->tiles[si];
        for (uint8_t pi = 0; pi < p->page_count; ++pi) {
            for (int ti = 0; ti < DECK_MAX_TILES_PER_PAGE; ++ti) {
                deck_tile_t *t = &p->pages[pi].tiles[ti];
                if (!t->present || strcmp(t->action_id, st->id) != 0) continue;
                bool changed = (t->active != st->active);
                t->active = st->active;
                if (st->label[0] != '\0' && strcmp(t->label, st->label) != 0) {
                    copy_cstr(t->label, sizeof(t->label), st->label);
                    changed = true;
                }
                if (st->color[0] != '\0' && strcmp(t->color, st->color) != 0) {
                    copy_cstr(t->color, sizeof(t->color), st->color);
                    changed = true;
                }
                if (changed && idx == active_profile_idx && (int)pi == active_page) {
                    changed_mask |= (1U << ti);
                }
            }
        }
    }
    return changed_mask;
}
