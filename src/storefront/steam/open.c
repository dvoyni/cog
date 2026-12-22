// Opening Steam (architecture.md, Steam): its library loaded, the game started again through Steam where Steam asks for
// it, and the reason where Steam is missing.

#include "storefront/steam/steam.h"
#include "cog.h"
#include "core/api.h"
#include "platform/api.h"

#include <stdio.h>
#include <stdlib.h>

#if defined(_WIN32)
static const char *const library_name = "steam_api64.dll";
#elif defined(__APPLE__)
static const char *const library_name = "libsteam_api.dylib";
#else
static const char *const library_name = "libsteam_api.so";
#endif

static constexpr size_t reason_size = cog_steam_message_size + 64;

cog_steam_client cog_steam;

static cog_mutex mutex;

void cog_steam_lock(void) {
    core_api->mutex_lock(&mutex);
}

void cog_steam_unlock(void) {
    core_api->mutex_unlock(&mutex);
}

// Loads the library and gets every function the plugin calls; if it cannot, why in reason.
static bool load_library(char reason[reason_size]) {
    void *library = platform_api->library_load(library_name);
    if (!library) {
        snprintf(reason, reason_size, "\"%s\" could not be loaded", library_name);
        return false;
    }
    const char *missing = nullptr;
#define LOAD_FUNCTION(result, name, parameters)                                                                        \
    cog_steam.name = (typeof(cog_steam.name))platform_api->library_get_symbol(library, #name);                         \
    if (!cog_steam.name) missing = #name;
#define LOAD_ACCESSOR(field, accessor) LOAD_FUNCTION(void *, accessor, (void))
    COG_STEAM_FUNCTIONS(LOAD_FUNCTION)
    COG_STEAM_INTERFACES(LOAD_ACCESSOR)
#undef LOAD_FUNCTION
#undef LOAD_ACCESSOR
    if (missing) snprintf(reason, reason_size, "\"%s\" has no %s: it is not SDK 1.65's", library_name, missing);
    return !missing;
}

// Opens the running Steam, the library loaded and the mutex held; if it cannot, why in reason. Sets *restarts, opening
// nothing, where Steam starts the game again.
static bool open_client(uint32_t app_id, bool *restarts, char reason[reason_size]) {
    // Asked first, since with no Steam at all the restart is said to be under way too, and never comes.
    if (!cog_steam.SteamAPI_IsSteamRunning()) {
        snprintf(reason, reason_size, "Steam is not running");
        return false;
    }
    *restarts = cog_steam.SteamAPI_RestartAppIfNecessary(app_id);
    if (*restarts) return false;
    char message[cog_steam_message_size] = "";
    int refusal = cog_steam.SteamAPI_InitFlat(message);
    if (refusal != 0) {
        snprintf(reason, reason_size, "Steam refused, with %d: %s", refusal, message);
        return false;
    }
    // A client older than the SDK may lack an interface's version, which opening does not check.
    const char *missing = nullptr;
#define GET_INTERFACE(field, accessor)                                                                                 \
    cog_steam.field = cog_steam.accessor();                                                                            \
    if (!cog_steam.field) missing = #accessor;
    COG_STEAM_INTERFACES(GET_INTERFACE)
#undef GET_INTERFACE
    if (missing) snprintf(reason, reason_size, "%s gives nothing: the Steam client is older than SDK 1.65", missing);
    return !missing;
}

void cog_steam_open(uint32_t app_id) {
    cog_steam.app_id = app_id;
    char reason[reason_size];
    bool restarts = false;
    if (load_library(reason)) {
        cog_steam_lock();
        cog_steam.is_open = open_client(app_id, &restarts, reason);
        cog_steam_unlock();
    }
    if (restarts) {
        core_api->log(COG_LOG_INFO,
                      "cog_storefront_steam_register: Steam starts the game again, as app %u: this process ends",
                      (unsigned)app_id);
        exit(0);
    }
    if (!cog_steam.is_open)
        core_api->log(COG_LOG_WARN, "cog_storefront_steam_register: the game runs without Steam: %s", reason);
}
