// The store page on Steam (architecture.md, Steam): over the game in Steam's overlay while it is on, else in the Steam
// client, or with Steam missing on the store's site.

#include "storefront/steam/steam.h"
#include "cog.h"
#include "core/api.h"
#include "platform/api.h"

#include <inttypes.h>
#include <stdio.h>

bool cog_steam_has_store_page(void) {
    return true;
}

// Reads the app id text holds into *app_id: digits alone, within its range, and not 0, which is no app's.
static bool parse_app_id(const char *text, uint32_t *app_id) {
    uint64_t number = 0;
    for (; *text; text++) {
        if (*text < '0' || *text > '9') return false;
        number = number * 10 + (uint64_t)(*text - '0');
        if (number > UINT32_MAX) return false;
    }
    *app_id = (uint32_t)number;
    return number != 0;
}

// Whether the overlay is on, and so shows the page.
static bool open_in_overlay(uint32_t app_id) {
    cog_steam_lock();
    bool is_enabled = cog_steam.SteamAPI_ISteamUtils_IsOverlayEnabled(cog_steam.utils);
    if (is_enabled) cog_steam.SteamAPI_ISteamFriends_ActivateGameOverlayToStore(cog_steam.friends, app_id, 0);
    cog_steam_unlock();
    return is_enabled;
}

void cog_steam_open_store_page(const char *id) {
    uint32_t app_id = cog_steam.app_id;
    if (id && !parse_app_id(id, &app_id)) {
        core_api->fail_at_call("storefront_api->open_store_page",
                               "id \"%s\" is no app id of Steam's, a number from 1 to %" PRIu32, id, UINT32_MAX);
        return;
    }
    if (cog_steam.is_open && open_in_overlay(app_id)) return;
    char url[64];
    snprintf(url, sizeof url,
             cog_steam.is_open ? "steam://store/%" PRIu32 : "https://store.steampowered.com/app/%" PRIu32 "/", app_id);
    browser_api->open_url(url, 0);
}
