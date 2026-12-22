// Achievements and stats on Steam. They are accepted and go nowhere.

#include "storefront/steam/steam.h"
#include "cog.h"
#include "core/api.h"

// Fails call unless name is one.
static void check_name(const char *call, const char *name) {
    if (!name || !*name) core_api->fail_at_call(call, "name is %s", name ? "empty" : "NULL");
}

void cog_steam_unlock_achievement(const char *name) {
    check_name("storefront_api->unlock_achievement", name);
}

void cog_steam_set_stat(const char *name, int32_t) {
    check_name("storefront_api->set_stat", name);
}
