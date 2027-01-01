// Scene's side of shadows, which every game with scene has (architecture.md, Scene, Shadows): the hooks by which it
// reaches their code, empty until cog_shadows_register fills them, the calls through them, and the line for a light that
// asks for shadows where none are registered. Nothing here names a file of theirs, so a static or web game that does not
// call cog_shadows_register links none of them.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

static const char no_shadows_wgsl[] = {
#embed <scene/builtin/wgsl/no_shadows.wgsl>
    , 0};

static scene_shadow_hooks hooks;  // all NULL where no shadows are registered
static uint32_t is_wgsl_embedded; // atomically

void scene_fill_shadow_hooks(const scene_shadow_hooks *filled) {
    if (__atomic_load_n(&is_wgsl_embedded, __ATOMIC_ACQUIRE))
        core_api->log(COG_LOG_FATAL, "cog_shadows_register: scene's shaders are embedded already, without shadows: "
                                     "call it before scene makes or gets a scene, a mesh or a material");
    hooks = *filled;
}

const char *scene_get_shadows_wgsl(void) {
    __atomic_store_n(&is_wgsl_embedded, 1, __ATOMIC_RELEASE);
    return hooks.wgsl ? hooks.wgsl : no_shadows_wgsl;
}

void scene_check_shadows_registered(void) {
    static bool is_warned;
    if (hooks.draw || is_warned) return;
    is_warned = true;
    core_api->log(COG_LOG_WARN, "a light asks for shadows, and none are registered, so it casts none: call "
                                "cog_plugin_register_builtins_3d or cog_shadows_register in main()");
}

void scene_set_shadow_settings(const cog_shadow_settings *settings) {
    if (hooks.set_settings)
        hooks.set_settings(settings);
    else
        core_api->fail_at_call("scene_api->set_shadow_settings",
                               "no shadows are registered: call cog_shadows_register in main()");
}

cog_shadow_settings scene_get_shadow_settings(void) {
    return hooks.get_settings ? hooks.get_settings() : (cog_shadow_settings){};
}

void scene_draw_shadows(cog_scene scene, cog_entity camera, cog_size size, cog_scene_pass *pass) {
    const scene_lights *lights = scene_get_lights(scene, "scene_draw_shadows");
    if (lights && lights->has_asked_for_shadows && hooks.draw) hooks.draw(scene, camera, size, pass);
}

void scene_forget_shadows(cog_scene scene) {
    if (hooks.forget_scene) hooks.forget_scene(scene);
}

void scene_release_shadows(void) {
    if (hooks.release) hooks.release();
}
