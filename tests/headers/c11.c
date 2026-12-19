// cog.h, and with it every header under include/cog/, as a C11 game sees them: built with -std=c11 -Wall -Wextra
// -Wpedantic -Werror, using every macro. Built with COG_ALONE naming one of those headers, it includes that one first,
// so that it compiles with nothing before it.

#ifdef COG_ALONE
#include COG_ALONE
#endif
#include "cog.h"

#if COG_VERSION != COG_VERSION_NUM(0, 1, 0)
#error "COG_VERSION is not 0.1.0"
#endif

static int body(void *payload) {
    (void)payload;
    return 0;
}

// Binding calls are valid only in the render callback, which the body steps none of.
static void render(void *payload, cog_gfx_texture target) {
    (void)target;
    cog_gfx_bind bind = {0};
    bind.data = *(const cog_bytes *)payload;
    COG_GFX_SET_GROUP(1, bind, bind);
}

int main(void) {
    int value = 1;
    cog_bytes bytes = COG_BYTES(value);
    COG_ASSERT(bytes.size == sizeof value);

    cog_on_render(render, &bytes);

    int *one = COG_ARENA_ALLOC(cog_get_thread_arena(), int);
    int *many = COG_ARENA_ALLOC_ARRAY(cog_get_thread_arena(), int, 4);
    (void)one, (void)many;

    // Offscreen and quiet, so the check prints nothing and opens no window.
    cog_test_desc desc = {0};
    desc.offscreen = true;
    cog_set_log_level(COG_LOG_WARN);
    return cog_test_run(&desc, body, NULL);
}
