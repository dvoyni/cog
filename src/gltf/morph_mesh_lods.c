// cog_morph_mesh_lods_make (architecture.md, Scene, Levels of detail), and what of it the loader of models shares, in an
// object file of its own, so that a game which makes no levels of meshes with morph targets links none of it.

#include "core/api.h"
#include "gltf/mesh_levels.h"
#include "mesh_anim/api.h"
#include "mesh_anim/morph_extras.h"
#include "scene/shared_mesh.h"

bool gltf_mesh_levels_add_targets(gltf_mesh_levels *levels, const cog_mesh_layout *layout,
                                  const cog_morph_target *targets, uint32_t target_count,
                                  cog_mesh_extra extras[GLTF_MESH_MAX_LEVELS]) {
    const mesh_anim_morph_vertices vertices = {.layout = layout,
                                               .bytes = levels->vertices,
                                               .own_count = levels->parts[0].vertex_count,
                                               .copied_count = levels->parts[1].vertex_count,
                                               .sources = levels->sources};
    uint32_t vertex_counts[GLTF_MESH_MAX_LEVELS];
    for (uint32_t i = 0; i < levels->count; i++) vertex_counts[i] = levels->parts[i].vertex_count;
    if (!mesh_anim_make_morph_extras(nullptr, &vertices, targets, target_count, vertex_counts, levels->count, extras))
        return false;
    for (uint32_t i = 0; i < levels->count; i++) levels->parts[i].extra = &extras[i];
    return true;
}

cog_mesh_lods cog_morph_mesh_lods_make(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                                       const cog_morph_target *targets, uint32_t target_count,
                                       const cog_mesh_lods_settings *settings) {
    cog_mesh_lods_settings checked;
    if (!res.id || !gltf_read_mesh_lods_settings("cog_morph_mesh_lods_make", settings, &checked))
        return (cog_mesh_lods){};
    if (!target_count) return cog_mesh_lods_make(res, layout, vertices, indices, &checked);
    gltf_mesh_levels levels = {};
    cog_mesh_extra extras[GLTF_MESH_MAX_LEVELS];
    if (!mesh_anim_is_moving_vertices() ||
        !gltf_mesh_levels_make(layout, vertices, indices, targets, target_count, false, &checked, &levels) ||
        !gltf_mesh_levels_add_targets(&levels, &layout, targets, target_count, extras)) {
        gltf_mesh_levels_free(&levels);
        // It says what is wrong with what it refuses.
        const cog_mesh full = mesh_anim_api->morph_mesh_create(core_api->new_resource_id(), layout, vertices, indices,
                                                               targets, target_count);
        return full.id ? scene_mesh_lods_create_owning(res, &(cog_mesh_lod){full}, 1) : (cog_mesh_lods){};
    }
    const cog_mesh_lods lods = gltf_mesh_levels_create_list(res, layout, &levels);
    mesh_anim_tell_morph_mesh_changed();
    return lods;
}
