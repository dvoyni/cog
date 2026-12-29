// zig build check-plugins: a game composed of headless platform, gfx, network and audio with the other builtins, one
// by one, which quits on its first update. nm reads it for the symbols of the four builtins' files outside base/, of
// MCP, of the modules' tools for an agent, of gfx's default font, the loader of models, skeletal animation and terrain,
// which it does not register, and of wgpu-native (tests/build/plugins.c), and where the target is the host it runs too,
// with no display, and must print nothing.

#include <cog.h>

static const cog_platform_api *platform_api; // got right after the composition

static void update(void *payload) {
    (void)payload;
    platform_api->quit();
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_network_headless_register();
    cog_audio_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_ui_builtin_register();
    cog_tween_builtin_register();
    cog_storefront_standalone_register();
    cog_localization_builtin_register();
    cog_core_api_get()->set_log_level(COG_LOG_WARN); // the run prints nothing unless something is wrong
    platform_api = cog_platform_api_get();
    platform_api->set_window_title("headless"); // makes the window, which on headless platform is a virtual one
    platform_api->on_update(update, NULL);
    cog_run();
    return 0;
}
