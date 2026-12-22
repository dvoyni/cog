// Storefront on no store: standalone's register function and the api it registers, which accepts every unlock and stat,
// sends them nowhere, and has no player's name and no store page (architecture.md, Standalone).

#include "core/api.h"

// Fails call where its name is NULL or empty.
static void check_name(const char *call, const char *name) {
    if (!name || !*name) core_api->fail_at_call(call, "name is %s", name ? "empty" : "NULL");
}

static void unlock_achievement(const char *name) {
    check_name("storefront_api->unlock_achievement", name);
}

static void set_stat(const char *name, int32_t) {
    check_name("storefront_api->set_stat", name);
}

static const char *get_player_name(void) {
    return "";
}

static bool has_store_page(void) {
    return false;
}

static void open_store_page(const char *) {}

static const cog_storefront_api api = {
    .unlock_achievement = unlock_achievement,
    .set_stat = set_stat,
    .get_player_name = get_player_name,
    .has_store_page = has_store_page,
    .open_store_page = open_store_page,
};

// Standalone, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_STOREFRONT_API_VERSION;
    return (void *)&api;
}

void cog_storefront_standalone_register(void) {
    cog_api_register(COG_STOREFRONT_API, construct_api, nullptr);
}
