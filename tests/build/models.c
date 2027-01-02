// zig build check-plugins: a game that registers the loader of models and not that of prefabs' files, over headless
// platform and gfx. It is linked, never run, and nm reads it for that loader's symbols and those of what writes such a
// file, though a model's custom properties are read by the same code, and for skeletal animation's, shadows', terrain's
// and the loader's of materials' files, which it does not register (tests/build/plugins.c).

#include <cog.h>

int main(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_gltf_loader_register();
    cog_run();
    return 0;
}
