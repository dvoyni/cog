// cog.h, and with it every header under include/cog/, as a C++ game sees them, using COG_BYTES, COG_GFX_SET_GROUP and
// the arena macros: built with zig c++ -std=c++11 -Wall -Wextra -Wpedantic -Werror, and linked against libcog.a. Built
// with COG_ALONE naming one of those headers, it includes that one first, so that it compiles with nothing before it.

#ifdef COG_ALONE
#include COG_ALONE
#endif
#include "cog.h"
#include "fields.h"

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition

// Binding calls are valid only in the render callback, which the body steps none of.
static void render(void *payload, cog_gfx_texture) {
    cog_gfx_bind bind = {};
    bind.data = COG_BYTES(*static_cast<int *>(payload));
    COG_ASSERT(bind.data.size == sizeof(int));
    COG_GFX_SET_GROUP(1, bind, bind);
}

static int body(void *payload) {
    platform_api->on_render(render, payload);

    int *one = COG_ARENA_ALLOC(core_api->get_thread_arena(), int);
    double *many = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), double, 4);
    static_cast<void>(one), static_cast<void>(many);
    return 0;
}

int main() {
    if (!has_right_rows()) return 1;
    cog_plugin_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    int value = 1;
    // Offscreen and quiet, so the check prints nothing and opens no window.
    cog_test_desc desc = {};
    desc.offscreen = true;
    core_api->set_log_level(COG_LOG_WARN);
    return cog_test_run(&desc, body, &value);
}
