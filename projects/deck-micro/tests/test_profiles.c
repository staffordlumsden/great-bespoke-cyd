#include "deck_profiles.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    deck_store_t store;
    deck_store_init(&store);
    assert(store.profile_count == 1);
    assert(strcmp(store.profiles[0].profile_id, "default") == 0);
    assert(store.profiles[0].cols == 3 && store.profiles[0].rows == 2);
    assert(store.profiles[0].pages[0].tiles[0].present);

    /* Settings parsing */
    assert(deck_settings_parse_json("{\"baud\":460800,\"fallback_profile\":\"mac_home\",\"backlight\":80,\"idle_dim_s\":120}", &store.settings));
    assert(store.settings.baud == 460800);
    assert(strcmp(store.settings.fallback_profile, "mac_home") == 0);
    assert(store.settings.backlight == 80);
    assert(store.settings.idle_dim_ms == 120000);

    /* Reject bad baud/traversal fallback */
    assert(deck_settings_parse_json("{\"baud\":999,\"fallback_profile\":\"../bad\"}", &store.settings));
    assert(store.settings.baud == 460800);
    assert(strcmp(store.settings.fallback_profile, "mac_home") == 0);

    /* Valid profile parsing */
    const char *sample =
        "{"
        "\"profile_id\":\"mac_home\","
        "\"title\":\"Mac Desktop\","
        "\"grid\":{\"cols\":3,\"rows\":2},"
        "\"pages\":["
        "  {\"name\":\"Core\",\"tiles\":["
        "    {\"slot\":0,\"label\":\"Mute\",\"action_id\":\"audio.mic_toggle\",\"stateful\":true},"
        "    {\"slot\":1,\"label\":\"Term\",\"action_id\":\"app.open_terminal\"},"
        "    {\"slot\":99,\"label\":\"OOB\",\"action_id\":\"bad.slot\"}"
        "  ]},"
        "  {\"name\":\"Dev\",\"tiles\":["
        "    {\"slot\":0,\"label\":\"Build\",\"action_id\":\"dev.run_build\"}"
        "  ]}"
        "]"
        "}";
    deck_profile_t prof;
    assert(deck_profile_parse_json(sample, &prof));
    assert(strcmp(prof.profile_id, "mac_home") == 0);
    assert(prof.page_count == 2);
    assert(prof.pages[0].tiles[0].present && prof.pages[0].tiles[0].stateful);
    assert(prof.pages[0].tiles[1].present && !prof.pages[0].tiles[1].stateful);
    assert(!prof.pages[0].tiles[2].present);

    /* Corrupt/missing profile rejected cleanly */
    assert(!deck_profile_parse_json("{broken", &prof));
    assert(!deck_profile_parse_json("{\"profile_id\":\"../evil\",\"pages\":[]}", &prof));

    /* State application updates only matching tiles and returns dirty bitmask */
    store.profiles[1] = prof;
    store.profile_count = 2;
    deck_state_t st;
    memset(&st, 0, sizeof(st));
    strcpy(st.profile, "mac_home");
    st.tile_count = 1;
    strcpy(st.tiles[0].id, "audio.mic_toggle");
    strcpy(st.tiles[0].label, "Muted");
    st.tiles[0].active = true;
    strcpy(st.tiles[0].color, "red");

    uint32_t mask = deck_store_apply_state(&store, &st, 1, 0);
    assert(mask == (1U << 0));
    assert(store.profiles[1].pages[0].tiles[0].active == true);
    assert(strcmp(store.profiles[1].pages[0].tiles[0].label, "Muted") == 0);

    /* Applying identical state yields 0 dirty mask */
    assert(deck_store_apply_state(&store, &st, 1, 0) == 0);

    /* Path traversal rejected on load */
    assert(deck_store_load_profile(&store, "/nonexistent", "../evil") == -1);

    puts("PASS: deck_profiles static parsing, bounds, traversal guard & state mask");
    return 0;
}
