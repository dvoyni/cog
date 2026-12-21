// zig build check-plugins: a game composed of every builtin but audio, one by one, which quits on its first update.
// It is linked, never run, and nm reads it for audio's and miniaudio's symbols (tests/build/plugins.c).

#include <cog.h>

static const cog_platform_api *platform_api; // got right after the composition

static void update(void *payload) {
    (void)payload;
    platform_api->quit();
}

int main(void) {
    cog_plugin_register(COG_CORE_API, cog_core_builtin_plugin);
    cog_plugin_register(COG_PLATFORM_API, cog_platform_builtin_plugin);
    cog_plugin_register(COG_GFX_API, cog_gfx_builtin_plugin);
    cog_plugin_register(COG_ECS_API, cog_ecs_builtin_plugin);
    cog_plugin_register(COG_SCENE_API, cog_scene_builtin_plugin);
    cog_plugin_register(COG_UI_API, cog_ui_builtin_plugin);
    cog_plugin_register(COG_TWEEN_API, cog_tween_builtin_plugin);
    platform_api = cog_platform_api_get();
    platform_api->on_update(update, NULL);
    cog_run();
    return 0;
}
