// The web's smoke run: a game that logs each update and logs at COG_LOG_FATAL in its third.

#include <cog.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition

static int updates;

static void update(void *) {
    core_api->log(COG_LOG_INFO, "update %d", ++updates);
    if (updates == 3) core_api->log(COG_LOG_FATAL, "fatal in update 3");
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
