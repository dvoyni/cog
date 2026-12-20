// The web's smoke run: a game that saves in its first update and quits, so its frames end with the save's write in
// the browser's hands, which finishes it on its own.

#include <cog.h>

static const cog_core_api *core_api; // got right after the composition

static void update(void *) {
    static const char progress[] = "level 3";
    cog_file_close(cog_file_write("saves/progress.txt", (cog_bytes){progress, sizeof progress - 1}));
    cog_quit();
    core_api->log(COG_LOG_INFO, "saved and quit");
}

int main(void) {
    cog_plugin_register_builtins();
    core_api = cog_core_api_get();
    cog_fs_mount_read_write(cog_fs_rw_create_disk("cog-smoke-saves", ""), "saves", 0);
    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
