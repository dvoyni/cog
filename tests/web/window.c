// The web's smoke run: a game that asks for a window, which needs WebGPU, and logs each update.

#include <cog.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition

static int updates;

static void update(void *) {
    core_api->log(COG_LOG_INFO, "update %d", ++updates);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    platform_api->set_window_title("window");
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
