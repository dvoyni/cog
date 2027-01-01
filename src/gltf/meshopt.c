// What the loader of glTF models, and what makes simpler levels of a mesh, do with meshoptimizer, which build.zig
// compiles under names of cog's own (meshopt_config.h; architecture.md, Models): the one file that calls it.

#include "gltf/meshopt_config.h"
#include "src/meshoptimizer.h"

#include "core/api.h"
#include "gltf/gltf.h"

#include <string.h>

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

// The place where meshoptimizer's table of points begins to look for one, as its VertexHasherF has it: its number is
// written again here, since equal points meet there, and different ones that a crafted file has all in one place.
static uint32_t hash_point(const gltf_surface_point *point) {
    uint32_t p[3], n[3], t[2];
    memcpy(p, point->position, sizeof p);
    memcpy(n, point->normal, sizeof n);
    memcpy(t, point->uv, sizeof t);
    for (int i = 0; i < 3; i++) {
        p[i] = p[i] == 0x80000000 ? 0 : p[i];
        p[i] ^= p[i] >> 17;
        p[i] ^= n[i] == 0x80000000 ? 0 : n[i] >> 15;
    }
    uint32_t w = (t[0] ^ t[1]) & 0x7fffffff;
    w ^= w >> 13;
    return (p[0] * 73856093) ^ (p[1] * 19349663) ^ (p[2] * 83492791) ^ (w * 50331653);
}

uint64_t gltf_count_tangent_pairs(const uint32_t *indices, size_t corner_count, const gltf_surface_point *points,
                                  size_t point_count) {
    size_t place_count = 1;
    while (place_count < point_count + point_count / 4) place_count *= 2; // as its table is made
    uint32_t *counts = core_api->alloc_zero(place_count * sizeof *counts);
    uint32_t *places = core_api->alloc(point_count * sizeof *places);
    for (size_t i = 0; i < point_count; i++) counts[places[i] = hash_point(&points[i]) & (place_count - 1)]++;
    for (size_t i = 0; indices && i < corner_count; i++) counts[places[indices[i]]]++;
    uint64_t pair_count = 0;
    for (size_t i = 0; i < place_count; i++) pair_count += (uint64_t)counts[i] * counts[i];
    core_api->free(places);
    core_api->free(counts);
    return pair_count;
}

void gltf_make_tangents(cog_vec4 *tangents, const uint32_t *indices, size_t corner_count,
                        const gltf_surface_point *points, size_t point_count) {
    constexpr size_t stride = sizeof *points;
    meshopt_generateTangents(&tangents->x, indices, corner_count, points->position, point_count, stride, points->normal,
                             stride, points->uv, stride, meshopt_TangentCompatible);
    // The bitangent points up the image, and MikkTSpace takes V to, while glTF's points down it.
    for (size_t i = 0; i < corner_count; i++) tangents[i].w = -tangents[i].w;
}

void gltf_join_equal_vertices(uint32_t *indices, size_t index_count, const void *vertices, size_t vertex_count,
                              size_t stride) {
    meshopt_generateShadowIndexBuffer(indices, indices, index_count, vertices, vertex_count, stride, stride);
}

void gltf_find_first_at_place(uint32_t *firsts, const cog_vec3 *positions, size_t vertex_count) {
    meshopt_generatePositionRemap(firsts, &positions->x, vertex_count, sizeof *positions);
}

static_assert(GLTF_KEEPS_SEAM == meshopt_SimplifyVertex_Protect);

size_t gltf_simplify(uint32_t *indices, size_t index_count, const gltf_simplified *mesh, float error) {
    // Hard edges may move and no fold is merged: without the first a flat-shaded mesh keeps all its triangles, and
    // without the second the first loses whole walls.
    constexpr unsigned int options = meshopt_SimplifyPermissive | meshopt_SimplifyPreserveFolds |
                                     meshopt_SimplifyErrorClamped | meshopt_SimplifyErrorAbsolute;
    return meshopt_simplifyWithAttributes(indices, indices, index_count, &mesh->positions->x, mesh->vertex_count,
                                          sizeof *mesh->positions, mesh->attributes,
                                          mesh->attribute_count * sizeof *mesh->attributes, mesh->weights,
                                          mesh->attribute_count, mesh->locks, 0, error, options, nullptr);
}

void gltf_order_triangles(uint32_t *indices, size_t index_count, size_t vertex_count) {
    meshopt_optimizeVertexCache(indices, indices, index_count, vertex_count);
}

size_t gltf_order_vertices(uint32_t *places, const uint32_t *indices, size_t index_count, size_t vertex_count) {
    return meshopt_optimizeVertexFetchRemap(places, indices, index_count, vertex_count);
}
