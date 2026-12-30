// What the tests that draw meshes moved by their morph targets share: the child's engine they compose, an entity
// drawing a mesh, and stepping until the dispatch is ready.

#pragma once

#include "mesh_anim/builtin/mesh_anim.h"
#include "scene/builtin/scene_run.h"

#include "cog.h"

// The builtins and mesh_anim's, with nothing drawn yet.
static inline void compose_moving(void) {
    test_register_builtins();
    cog_plugin_register_builtins_3d();
    test_get_apis();
}

// An entity that draws mesh, with the default material for {0}.
static inline cog_entity put_shape(cog_transform place, cog_mesh mesh, cog_material material) {
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                               scene_api->material_component()},
                       (const void *const[]){&place, &mesh, &material}, material.id ? 3 : 2);
}

static inline bool step_until_dispatch_ready(void) {
    while (!mesh_anim_get_morph_pipeline().id)
        if (!platform_api->test_step()) return false;
    return true;
}
