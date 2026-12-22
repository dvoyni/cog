// Links in Steam's overlay, over the game, in the place of the system's browser (architecture.md, Steam).

#include "storefront/steam/steam.h"
#include "cog.h"

#include <strings.h>

// The browser Steam's wraps, platform's.
static const cog_browser_api *wrapped_browser;

// Whether url is a web page's, all the overlay's browser takes.
static bool is_web_page(const char *url) {
    return strncasecmp(url, "http:", 5) == 0 || strncasecmp(url, "https:", 6) == 0;
}

// Whether the overlay is on, and so shows the page.
static bool open_in_overlay(const char *url) {
    cog_steam_lock();
    bool is_enabled = cog_steam.SteamAPI_ISteamUtils_IsOverlayEnabled(cog_steam.utils);
    if (is_enabled) cog_steam.SteamAPI_ISteamFriends_ActivateGameOverlayToWebPage(cog_steam.friends, url, 0);
    cog_steam_unlock();
    return is_enabled;
}

// A mistaken url or flag goes on to the wrapped browser too, which fails the call.
static void open_url(const char *url, uint32_t flags) {
    if (url && flags == 0 && is_web_page(url) && open_in_overlay(url)) return;
    wrapped_browser->open_url(url, flags);
}

static const cog_browser_api api = {
    .open_url = open_url,
};

static void *construct_api(void *, const void *current, uint32_t *out_version) {
    wrapped_browser = current;
    *out_version = COG_BROWSER_API_VERSION;
    return (void *)&api;
}

void cog_steam_register_browser(void) {
    cog_api_register(COG_BROWSER_API, construct_api, nullptr);
}
