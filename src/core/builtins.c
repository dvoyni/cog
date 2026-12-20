// cog_plugin_register_builtins, in an object file of its own: nothing else of cog's names the builtins' plugin
// constructors, so a static or web game composing without one of them never links that module (architecture.md,
// Plugins).

#include "cog.h"

void cog_plugin_register_builtins(void) {
    // Each module registers its plugin constructor here as it becomes an api, in dependency order.
    cog_plugin_register(COG_CORE_API, cog_core_plugin);
    cog_plugin_register(COG_PLATFORM_API, cog_platform_plugin);
    cog_plugin_register(COG_GFX_API, cog_gfx_plugin);
    cog_plugin_register(COG_AUDIO_API, cog_audio_plugin);
    cog_plugin_register(COG_ECS_API, cog_ecs_plugin);
    cog_plugin_register(COG_SCENE_API, cog_scene_plugin);
    cog_plugin_register(COG_UI_API, cog_ui_plugin);
    cog_plugin_register(COG_TWEEN_API, cog_tween_plugin);
}
