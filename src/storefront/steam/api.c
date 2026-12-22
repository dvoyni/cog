// Steam's register function, the plugin's lifetime, and storefront's api for a game on Steam (architecture.md, Steam).

#include "storefront/steam/mark.h"
#include "storefront/steam/steam.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

static const char *player_name = "";

static const char *get_player_name(void) {
    return player_name;
}

static const cog_storefront_api api = {
    .unlock_achievement = cog_steam_unlock_achievement,
    .set_stat = cog_steam_set_stat,
    .get_player_name = get_player_name,
    .has_store_page = cog_steam_has_store_page,
    .open_store_page = cog_steam_open_store_page,
};

// Steam's storefront, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_STOREFRONT_API_VERSION;
    return (void *)&api;
}

// Keeps the player's name, which Steam's own memory holds only until it changes.
static void read_player_name(void) {
    cog_steam_lock();
    const char *name = cog_steam.SteamAPI_ISteamFriends_GetPersonaName(cog_steam.friends);
    size_t size = strlen(name) + 1;
    player_name = memcpy(core_api->alloc(size), name, size);
    cog_steam_unlock();
}

static void run_frame(void *) {
    cog_steam_lock();
    cog_steam.SteamAPI_RunCallbacks();
    cog_steam_unlock();
    cog_steam_update_keyboard();
    cog_steam_upload_changes(false);
}

static void shut_down(void *) {
    cog_steam_upload_changes(true);
}

void cog_storefront_steam_register(uint32_t app_id) {
    // Used here, so the compiler and the linker keep the mark in just the programs that keep this function.
    static const char mark[] = COG_STEAM_MARK;
    __asm__ volatile("" : : "r"(mark));
    if (app_id == 0) {
        core_api->fail_at_call("cog_storefront_steam_register", "app_id is 0: the game runs without Steam");
        return;
    }
    cog_steam_open(app_id);
    cog_api_register(COG_STOREFRONT_API, construct_api, nullptr);
    if (!cog_steam.is_open) return;
    read_player_name();
    cog_steam_register_locale();
    cog_steam_register_text_input();
    cog_steam_register_browser();
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.frame = run_frame, .shutdown = shut_down}, nullptr);
}
