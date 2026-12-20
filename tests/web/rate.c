// The web's smoke run: a windowless game at 30 updates a second, which logs each update. Its main takes arguments,
// which the web passes none of.

#include <cog.h>

static const cog_core_api *core_api; // got right after the composition

static int updates;

static void update(void *) {
    core_api->log(COG_LOG_INFO, "update %d", ++updates);
}

int main(int argc, char **argv) {
    cog_plugin_register_builtins();
    core_api = cog_core_api_get();
    core_api->log(COG_LOG_INFO, "main %d %s", argc, argv[argc] ? "argv not ended" : "argv ended");
    cog_set_update_rate(30, 0.25f);
    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
