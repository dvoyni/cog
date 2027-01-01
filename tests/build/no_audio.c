// zig build check-plugins: a game composed of every builtin but audio's, storefront's, network's and localization's,
// one by one, with no MCP and without gfx's default font, which quits on its first update. It is linked, never run, and
// nm reads it for audio's, miniaudio's, storefront's, network's, localization's, MCP's, the modules' tools', the
// font's, the loader of models', skeletal animation's, shadows' and terrain's symbols (tests/build/plugins.c).

#include <cog.h>

static const cog_platform_api *platform_api; // got right after the composition

static void update(void *payload) {
    (void)payload;
    platform_api->quit();
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_ui_builtin_register();
    cog_tween_builtin_register();
    platform_api = cog_platform_api_get();
    platform_api->on_update(update, NULL);
    cog_run();
    return 0;
}
