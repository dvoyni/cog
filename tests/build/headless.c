// zig build check-plugins: a game composed of headless platform, gfx and audio with the other builtins, one by one,
// which quits on its first update. nm reads it for the symbols of the three builtins' files outside base/ and of
// wgpu-native (tests/build/plugins.c), and where the target is the host it runs too, with no display, and must print
// nothing.

#include <cog.h>

static const cog_platform_api *platform_api; // got right after the composition

static void update(void *payload) {
    (void)payload;
    platform_api->quit();
}

int main(void) {
    cog_plugin_register(COG_CORE_API, cog_core_builtin_plugin);
    cog_plugin_register(COG_PLATFORM_API, cog_platform_headless_plugin);
    cog_plugin_register(COG_GFX_API, cog_gfx_headless_plugin);
    cog_plugin_register(COG_AUDIO_API, cog_audio_headless_plugin);
    cog_plugin_register(COG_ECS_API, cog_ecs_builtin_plugin);
    cog_plugin_register(COG_SCENE_API, cog_scene_builtin_plugin);
    cog_plugin_register(COG_UI_API, cog_ui_builtin_plugin);
    cog_plugin_register(COG_TWEEN_API, cog_tween_builtin_plugin);
    cog_core_api_get()->set_log_level(COG_LOG_WARN); // the run prints nothing unless something is wrong
    platform_api = cog_platform_api_get();
    platform_api->set_window_title("headless"); // makes the window, which on headless platform is a virtual one
    platform_api->on_update(update, NULL);
    cog_run();
    return 0;
}
