// zig build check-plugins: a game that registers skeletal animation and no loader of models, over headless platform and
// gfx. It is linked, never run, and nm reads it for that loader's symbols, those of what makes simpler levels of a mesh
// and shadows', none of which it calls (tests/build/plugins.c).

#include <cog.h>

int main(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_mesh_anim_builtin_register();
    cog_run();
    return 0;
}
