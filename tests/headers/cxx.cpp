// cog_test.h, and with it cog.h and cog_math.h, as a C++ game sees them, using COG_BYTES, COG_GFX_SET_GROUP and the
// arena macros: built with zig c++ -std=c++11 -Wall -Wextra -Wpedantic -Werror, and linked against libcog.a.

#include "cog_test.h"

// Binding calls are valid only in the render callback, which the body steps none of.
static void render(void *payload, cog_gfx_texture) {
    cog_gfx_bind bind = {};
    bind.data = COG_BYTES(*static_cast<int *>(payload));
    COG_ASSERT(bind.data.size == sizeof(int));
    COG_GFX_SET_GROUP(1, bind, bind);
}

static int body(void *payload) {
    cog_on_render(render, payload);

    int *one = COG_ARENA_ALLOC(cog_get_thread_arena(), int);
    double *many = COG_ARENA_ALLOC_ARRAY(cog_get_thread_arena(), double, 4);
    static_cast<void>(one), static_cast<void>(many);
    return 0;
}

int main() {
    int value = 1;
    // Offscreen and quiet, so the check prints nothing and opens no window.
    cog_test_desc desc = {};
    desc.offscreen = true;
    cog_set_log_level(COG_LOG_WARN);
    return cog_test_run(&desc, body, &value);
}
