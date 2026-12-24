// The web's smoke run: a windowless game at the default rate, which logs main, then each update with core_api->get_time,
// logging an error should the time ever decrease.

#include <cog.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition

static int updates;
static double last_time;

static void update(void *) {
    double time = core_api->get_time();
    if (time < last_time) core_api->log(COG_LOG_ERROR, "core_api->get_time decreased from %f to %f", last_time, time);
    last_time = time;
    core_api->log(COG_LOG_INFO, "update %d %f", ++updates, time);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    core_api->log(COG_LOG_INFO, "main");
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
