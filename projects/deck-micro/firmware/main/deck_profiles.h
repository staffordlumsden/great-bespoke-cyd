#ifndef DECK_PROFILES_H
#define DECK_PROFILES_H

#include "deck_protocol.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DECK_MAX_PROFILES       4
#define DECK_MAX_PAGES          4
#define DECK_MAX_TILES_PER_PAGE 8
#define DECK_MAX_TITLE_LEN      28
#define DECK_MAX_PAGE_NAME_LEN  18
#define DECK_MAX_FILE_BYTES     8192

typedef struct {
    uint8_t slot;
    bool present;
    bool stateful;
    bool active;
    char label[DECK_MAX_LABEL_LEN];
    char action_id[DECK_MAX_ID_LEN];
    char color[DECK_MAX_COLOR_LEN];
} deck_tile_t;

typedef struct {
    char name[DECK_MAX_PAGE_NAME_LEN];
    deck_tile_t tiles[DECK_MAX_TILES_PER_PAGE];
} deck_page_t;

typedef struct {
    bool loaded;
    char profile_id[DECK_MAX_ID_LEN];
    char title[DECK_MAX_TITLE_LEN];
    uint8_t cols;
    uint8_t rows;
    uint8_t page_count;
    deck_page_t pages[DECK_MAX_PAGES];
} deck_profile_t;

typedef struct {
    uint32_t baud;
    char fallback_profile[DECK_MAX_ID_LEN];
    uint8_t backlight;
    uint32_t idle_dim_ms;
} deck_settings_t;

typedef struct {
    deck_settings_t settings;
    uint8_t profile_count;
    deck_profile_t profiles[DECK_MAX_PROFILES];
} deck_store_t;

/* Initialise store with sane defaults and built-in offline fallback profile. */
void deck_store_init(deck_store_t *store);

/* Parse settings JSON buffer into settings (leaves existing fields on missing keys). */
bool deck_settings_parse_json(const char *json, deck_settings_t *settings);

/* Parse profile JSON buffer into out. Enforces safe grid bounds (cols 1..4, rows 1..2). */
bool deck_profile_parse_json(const char *json, deck_profile_t *out);

/* Load /deck/settings.json and /deck/profiles/<id>.json from base_dir (e.g. "/sdcard/deck").
 * Always keeps at least the built-in fallback profile if SD files are absent or invalid. */
bool deck_store_load_dir(deck_store_t *store, const char *base_dir);

/* Load a single profile by host/profile ID from <base_dir>/profiles/<id>.json.
 * Rejects path traversal and unsafe IDs. Returns profile index or -1. */
int deck_store_load_profile(deck_store_t *store, const char *base_dir, const char *id);

/* Find profile index by profile_id, or -1 if absent. */
int deck_store_find(const deck_store_t *store, const char *profile_id);

/* Apply incoming host state tile updates to the matching loaded profile.
 * Returns bitmask of modified tile slots on active_page (0 if none changed). */
uint32_t deck_store_apply_state(deck_store_t *store, const deck_state_t *state,
                                int active_profile_idx, int active_page);

#ifdef __cplusplus
}
#endif

#endif /* DECK_PROFILES_H */
