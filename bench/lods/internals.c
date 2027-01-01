// What only cog's private headers tell (bench.h): which entities a view drew twice, by scene's inspection;
// lit's own source, to add a pass of depth to; and the levels that cog makes of a mesh, before they come to share
// a pair of buffers.

#include "bench.h"

#include "gltf/mesh_levels.h"
#include "scene/builtin/scene.h"

#include <stdlib.h>
#include <string.h>

// A shadow's pass for what lit draws, which places a vertex as lit does, and has a fragment stage only where it fades.
static const char shader_text[] = {
#embed "scene/builtin/wgsl/lit.wgsl"
    ,
    '\n',
#embed "depth.wgsl"
    , 0};

cog_gfx_shader create_shader(void) {
    return gfx_api->shader_create(core_api->new_resource_id(), shader_text, NULL, 0);
}

drawn_counts count_drawn(void) {
    scene_inspect(true);
    run_frame();
    uint32_t pass_count;
    const scene_inspected_pass *passes = scene_inspection(&pass_count);
    drawn_counts counted = {0};
    for (uint32_t i = 0; i < pass_count; i++) {
        uint32_t row_count = 0, most = 0;
        for (uint32_t d = 0; d < passes[i].draw_count; d++) {
            const scene_inspected_draw *draw = &passes[i].draws[d];
            row_count += draw->instance_count;
            for (uint32_t k = 0; k < draw->instance_count; k++)
                if (draw->entities[k].index > most) most = draw->entities[k].index;
        }
        bool *is_seen = calloc(most + 1, sizeof *is_seen);
        uint32_t things = 0;
        for (uint32_t d = 0; d < passes[i].draw_count; d++)
            for (uint32_t k = 0; k < passes[i].draws[d].instance_count; k++) {
                bool *is_entity_seen = &is_seen[passes[i].draws[d].entities[k].index];
                things += !*is_entity_seen;
                *is_entity_seen = true;
            }
        free(is_seen);
        counted.all_things += things;
        counted.all_fading += row_count - things;
        if (passes[i].camera.index) counted.things = things, counted.fading = row_count - things;
    }
    scene_inspect(false);
    return counted;
}

// The mesh of one of levels' parts, with the vertices it uses alone, in their order.
static cog_mesh create_part(cog_mesh_layout layout, const gltf_mesh_levels *levels, const scene_shared_mesh *part,
                            size_t vertex_size) {
    const uint32_t *shared = (const uint32_t *)levels->indices.ptr + part->first_index;
    const unsigned char *vertices = levels->vertices.ptr;
    uint32_t *indices = malloc(part->index_count * sizeof *indices);
    for (uint32_t i = 0; i < part->index_count; i++) indices[i] = shared[i] - part->first_vertex;
    const cog_mesh made = scene_api->mesh_create(
        core_api->new_resource_id(), layout,
        (cog_bytes){vertices + part->first_vertex * vertex_size, part->vertex_count * vertex_size},
        (cog_bytes){indices, part->index_count * sizeof *indices});
    free(indices);
    return made;
}

cog_mesh_lods create_separate_lods(cog_mesh_layout layout, size_t vertex_size, cog_bytes vertices, cog_bytes indices) {
    gltf_mesh_levels levels;
    cog_mesh_lod lods[COG_MESH_MAX_LODS];
    uint32_t count = 1;
    if (gltf_mesh_levels_make(layout, vertices, indices, NULL, 0, false, &levels)) {
        count = levels.count;
        for (uint32_t i = 0; i < count; i++)
            lods[i] = (cog_mesh_lod){create_part(layout, &levels, &levels.parts[i], vertex_size), levels.pixels[i]};
        gltf_mesh_levels_free(&levels);
    } else {
        lods[0] = (cog_mesh_lod){scene_api->mesh_create(core_api->new_resource_id(), layout, vertices, indices), 0};
    }
    return scene_mesh_lods_create_owning(core_api->new_resource_id(), lods, count);
}
