// The minimal example: a game that quits on its first update, so it ends at once.

#include <cog.h>

static const cog_platform_api *platform_api; // got right after the composition

static void update(void *payload) {
    (void)payload;
    platform_api->quit();
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    platform_api = cog_platform_api_get();
    platform_api->on_update(update, NULL);
    cog_run();
    return 0;
}
