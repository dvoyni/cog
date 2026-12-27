// cog_plugin_register_builtins, in an object file of its own: nothing else of cog's names the builtins' register
// functions, so a static or web game composing without one of them never links that module (architecture.md,
// Plugins).

#include "cog.h"

void cog_plugin_register_builtins(void) {
    // Each module's plugin is registered here as the module becomes an api, in dependency order.
    cog_core_builtin_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_gfx_default_font_register();
    cog_network_builtin_register();
    cog_audio_builtin_register();
    cog_ecs_builtin_register();
    cog_prefab_loader_register();
    cog_scene_builtin_register();
    cog_ui_builtin_register();
    cog_tween_builtin_register();
    cog_storefront_standalone_register();
    cog_localization_builtin_register();
}
