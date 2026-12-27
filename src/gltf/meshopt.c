// What the loader of glTF models does with meshoptimizer, which build.zig compiles under names of cog's own
// (meshopt_config.h; architecture.md, Models): the one file that calls it.

#include "gltf/meshopt_config.h"
#include "src/meshoptimizer.h"

#include "core/api.h"
#include "gltf/gltf.h"

void *cog_meshopt_allocate(size_t size) {
    return core_api->alloc(size);
}

void cog_meshopt_free(void *ptr) {
    core_api->free(ptr);
}

void gltf_make_tangents(cog_vec4 *tangents, const uint32_t *indices, size_t corner_count,
                        const gltf_surface_point *points, size_t point_count) {
    constexpr size_t stride = sizeof *points;
    meshopt_generateTangents(&tangents->x, indices, corner_count, points->position, point_count, stride, points->normal,
                             stride, points->uv, stride, meshopt_TangentCompatible);
    // The bitangent points up the image, and MikkTSpace takes V to, while glTF's points down it.
    for (size_t i = 0; i < corner_count; i++) tangents[i].w = -tangents[i].w;
}
