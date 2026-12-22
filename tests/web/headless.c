// The web's smoke run: a game on headless platform at 30 updates a second, which logs each update with the loop's time
// and core_api->get_time, and quits in its 70th.

#include <cog.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition

static int updates;

static void update(void *) {
    core_api->log(COG_LOG_INFO, "update %d %f %f", ++updates, platform_api->loop_time(), core_api->get_time());
    if (updates == 70) platform_api->quit();
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    platform_api->set_update_rate(30, 0.25f);
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
