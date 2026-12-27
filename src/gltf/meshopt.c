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

bool gltf_unpack_view(const gltf_file *file, uint32_t index, uint8_t *unpacked) {
    const gltf_view *view = &file->views[index];
    const uint8_t *packed = file->buffers[view->buffer].bytes + (size_t)view->offset;
    const size_t packed_size = (size_t)view->packed_size, size = (size_t)view->element_size;
    const uint32_t count = view->element_count;
    int problem = 0;
    switch (view->packing) {
    case GLTF_NOT_PACKED: return false;
    case GLTF_PACKED_ATTRIBUTES:
        problem = meshopt_decodeVertexBuffer(unpacked, count, size, packed, packed_size);
        break;
    case GLTF_PACKED_TRIANGLES: problem = meshopt_decodeIndexBuffer(unpacked, count, size, packed, packed_size); break;
    case GLTF_PACKED_INDICES: problem = meshopt_decodeIndexSequence(unpacked, count, size, packed, packed_size); break;
    }
    if (problem) return false;
    switch (view->filter) {
    case GLTF_NO_FILTER: break;
    case GLTF_OCTAHEDRAL: meshopt_decodeFilterOct(unpacked, count, size); break;
    case GLTF_QUATERNION: meshopt_decodeFilterQuat(unpacked, count, size); break;
    case GLTF_EXPONENTIAL: meshopt_decodeFilterExp(unpacked, count, size); break;
    case GLTF_COLOR: meshopt_decodeFilterColor(unpacked, count, size); break;
    }
    return true;
}

void gltf_make_tangents(cog_vec4 *tangents, const uint32_t *indices, size_t corner_count,
                        const gltf_surface_point *points, size_t point_count) {
    constexpr size_t stride = sizeof *points;
    meshopt_generateTangents(&tangents->x, indices, corner_count, points->position, point_count, stride, points->normal,
                             stride, points->uv, stride, meshopt_TangentCompatible);
    // The bitangent points up the image, and MikkTSpace takes V to, while glTF's points down it.
    for (size_t i = 0; i < corner_count; i++) tangents[i].w = -tangents[i].w;
}
