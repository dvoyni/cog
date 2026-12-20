// The web's smoke run: a game that asks for a window, which needs WebGPU, and logs each update.

#include <cog.h>

static const cog_core_api *core_api; // got right after the composition

static int updates;

static void update(void *) {
    core_api->log(COG_LOG_INFO, "update %d", ++updates);
}

int main(void) {
    cog_plugin_register_builtins();
    core_api = cog_core_api_get();
    cog_set_window_title("window");
    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
