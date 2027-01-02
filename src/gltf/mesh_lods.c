// cog_mesh_lods_make (architecture.md, Scene, Levels of detail), in an object file of its own, so that a game which
// does not call it links none of what makes levels.

#include "core/api.h"
#include "gltf/mesh_levels.h"
#include "scene/api.h"
#include "scene/shared_mesh.h"

cog_mesh_lods gltf_mesh_levels_create_list(cog_resource res, cog_mesh_layout layout, gltf_mesh_levels *levels) {
    for (uint32_t i = 0; i < levels->count; i++) levels->parts[i].res = core_api->new_resource_id();
    cog_mesh meshes[GLTF_MESH_MAX_LEVELS];
    const bool is_made =
        scene_mesh_create_shared(layout, levels->vertices, levels->indices, levels->parts, levels->count, meshes);
    gltf_mesh_levels_free(levels);
    if (!is_made) return (cog_mesh_lods){};
    cog_mesh_lod lods[GLTF_MESH_MAX_LEVELS];
    for (uint32_t i = 0; i < levels->count; i++) lods[i] = (cog_mesh_lod){meshes[i], levels->pixels[i]};
    return scene_mesh_lods_create_owning(res, lods, levels->count);
}

cog_mesh_lods cog_mesh_lods_make(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                                 const cog_mesh_lods_settings *settings) {
    cog_mesh_lods_settings checked;
    if (!res.id || !gltf_read_mesh_lods_settings("cog_mesh_lods_make", settings, &checked)) return (cog_mesh_lods){};
    gltf_mesh_levels levels;
    if (!gltf_mesh_levels_make(layout, vertices, indices, nullptr, 0, false, &checked, &levels)) {
        // It says what is wrong with a mesh that is none.
        const cog_mesh full = scene_api->mesh_create(core_api->new_resource_id(), layout, vertices, indices);
        return full.id ? scene_mesh_lods_create_owning(res, &(cog_mesh_lod){full}, 1) : (cog_mesh_lods){};
    }
    return gltf_mesh_levels_create_list(res, layout, &levels);
}
