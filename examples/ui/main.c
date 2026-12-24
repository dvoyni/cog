// The ui example: a game's interface written with ui through cog.h alone, every feature on one screen, with the
// helpers a game copies (helpers.h). What it shows is example.c's.

#include "example.h"

const cog_core_api *core_api;
const cog_platform_api *platform_api;
const cog_gfx_api *gfx_api;
const cog_ecs_api *ecs_api;
const cog_scene_api *scene_api;
const cog_ui_api *ui_api;

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    ui_api = cog_ui_api_get();
    example_start();
    cog_run();
    return 0;
}
