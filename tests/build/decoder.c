// zig build check-plugins: a game that registers one decoder alone, DECODER, its register call, and reads a file through
// it, over headless platform, with ecs beside it. It is linked, never run, and nm reads it for the other decoders'
// symbols, the loader of prefabs' files', the JSON reader's and the loader of models', none of which ecs alone brings
// (tests/build/plugins.c).

#include <cog.h>

static const cog_platform_api *platform_api; // got right after the composition

static void update(void *payload) {
    (void)payload;
    cog_decoded_image image = {0};
    cog_decoder_read_image((cog_bytes){"", 1}, &image);
    cog_decoder_release_image(&image);
    platform_api->quit();
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_ecs_builtin_register();
    DECODER();
    platform_api = cog_platform_api_get();
    platform_api->on_update(update, NULL);
    cog_run();
    return 0;
}
