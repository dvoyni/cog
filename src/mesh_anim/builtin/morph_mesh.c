// Meshes with morph targets (architecture.md, Morph targets, A mesh with targets made in code): scene's own, with a
// flag for their shader and mesh_anim's data on them, which morph_extras.c makes, as it does for the levels of detail
// that src/gltf/ makes of such meshes.

#include "mesh_anim/builtin/mesh_anim.h"
#include "scene/api.h"
#include "scene/vertex_format.h"
#include "cog.h"

#include <string.h>

uint32_t mesh_anim_find_morph_target(const mesh_anim_morph_mesh *morphs, const char *name) {
    uint32_t first = 0, end = morphs->target_count;
    while (first < end) {
        const uint32_t middle = (first + end) / 2;
        const int order = strcmp(name, morphs->names[middle].name);
        if (!order) return morphs->names[middle].target;
        if (order < 0) end = middle;
        else first = middle + 1;
    }
    return mesh_anim_no_target;
}

cog_mesh mesh_anim_morph_mesh_create(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                                     const cog_morph_target *targets, uint32_t target_count) {
    if (!res.id) return (cog_mesh){};
    // With no target it is a plain mesh, and what makes no mesh is scene's to refuse.
    const scene_vertex_layout laid = scene_lay_out_vertex(&layout);
    const bool is_mesh = layout.formats[0] != COG_GFX_VERTEX_NONE && laid.wrong_location == 16 && vertices.ptr &&
                         vertices.size && vertices.size % laid.stride == 0;
    if (!target_count || !is_mesh) return scene_api->mesh_create(res, layout, vertices, indices);
    const mesh_anim_morph_vertices own = {.layout = &layout, .bytes = vertices,
                                          .own_count = (uint32_t)(vertices.size / laid.stride)};
    cog_mesh_extra extra;
    if (!mesh_anim_make_morph_extras("mesh_anim_api->morph_mesh_create", &own, targets, target_count,
                                     &own.own_count, 1, &extra))
        return (cog_mesh){};
    const cog_mesh mesh = scene_api->mesh_create_with_extra(res, layout, vertices, indices, &extra);
    mesh_anim_tell_morph_mesh_changed();
    return mesh;
}
