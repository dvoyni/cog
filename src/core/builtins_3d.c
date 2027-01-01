// cog_plugin_register_builtins_3d, in an object file of its own, as cog_plugin_register_builtins is: a static or web
// game that does not call it links none of what 3D games alone need (architecture.md, Plugins, The 3D call).

#include "cog.h"

void cog_plugin_register_builtins_3d(void) {
    cog_mesh_anim_builtin_register();
    cog_material_loader_register();
    cog_gltf_loader_register();
    cog_shadows_register();
}
