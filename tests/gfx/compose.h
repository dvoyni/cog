// The composition gfx's tests run each of its implementations in.

#pragma once

#include "cog.h"

// Every module's builtin, one by one, but for gfx's plugin, which register_gfx registers, builtin's or headless's, gfx's
// default font and cog's decoders. The caller adds any fake of its own, then gets the apis.
static inline void compose_with_gfx(void (*register_gfx)(void)) {
    cog_core_builtin_register();
    cog_platform_builtin_register();
    register_gfx();
    cog_gfx_default_font_register();
    cog_network_builtin_register();
    cog_audio_builtin_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_ui_builtin_register();
    cog_tween_builtin_register();
    cog_storefront_standalone_register();
    cog_decoder_register_builtins();
}
