// The web's smoke run: a game that saves in its first update and quits, so its frames end with the save's write in
// the browser's hands, which finishes it on its own.

#include <cog.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_fs_api *fs_api;             // got right after the composition

static void update(void *) {
    static const char progress[] = "level 3";
    fs_api->close(fs_api->write("saves/progress.txt", (cog_bytes){progress, sizeof progress - 1}));
    platform_api->quit();
    core_api->log(COG_LOG_INFO, "saved and quit");
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    fs_api->mount_read_write(fs_api->rw_create_disk("cog-smoke-saves", ""), "saves", 0);
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
