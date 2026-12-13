// Meshes (api.md, scene; architecture.md, Scene, Meshes and Resources): a resource whose layout and data are checked
// at its create, from any thread, and whose vertex buffer and index buffer are gfx buffers made as its parts, uploaded
// on the main thread. It turns READY once they are, at step 2 of a frame, or at once inside the render callback, and
// FAILED if one fails.
//
// A mesh has two holds, each let go on the main thread, as a gfx pipeline's: its settling's, and its resource's, which
// its type's destroy lets go by queueing the release. So the settling never runs on a freed mesh, a mesh drawn stays
// until the frame ends, and its parts go with it once both have let go.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "scene/scene.h"
#include "cog.h"

#include <inttypes.h>
#include <string.h>

typedef struct mesh {
    cog_scene_mesh drawn;
    uint64_t handle;
    uint32_t holds; // the main thread's
    bool destroyed; // set by its type's destroy, from any thread
} mesh;

static void let_go(mesh *m) {
    if (--m->holds) return;
    cog_resource_destroy(m->drawn.vertices.id, &cog_gfx_buffer_resource, "cog_mesh_destroy");
    cog_resource_destroy(m->drawn.indices.id, &cog_gfx_buffer_resource, "cog_mesh_destroy");
    cog_free(m);
}

static void let_go_queued(void *data) {
    let_go(*(mesh **)data);
}

static void destroy(void *object) {
    mesh *m = object;
    __atomic_store_n(&m->destroyed, true, __ATOMIC_RELEASE);
    cog_loop_queue(let_go_queued, &m, sizeof m);
}

static const cog_resource_type mesh_type = {.name = "mesh", .destroy = destroy};

// The state of a part, 0 for none, READY.
static cog_resource_state part_state(cog_gfx_buffer part) {
    if (!part.id) return COG_RESOURCE_READY;
    cog_resource_state state;
    cog_resource_object(part.id, &cog_gfx_buffer_resource, "cog_mesh_create", &state, nullptr);
    return state;
}

// Turns m READY once its parts are, or FAILED with one: true once it has, false while they are pending.
static bool settle(mesh *m) {
    cog_resource_state vertices = part_state(m->drawn.vertices), indices = part_state(m->drawn.indices);
    if (vertices == COG_RESOURCE_FAILED || indices == COG_RESOURCE_FAILED) {
        cog_resource_failed(m->handle, m, "its %s buffer failed", vertices == COG_RESOURCE_FAILED ? "vertex" : "index");
        return true;
    }
    if (vertices == COG_RESOURCE_PENDING || indices == COG_RESOURCE_PENDING) return false;
    cog_resource_ready(m->handle, m);
    return true;
}

// The queued settling: tries again at the next frame while the parts are pending, then lets go of its hold.
static void settle_queued(void *data) {
    mesh *m = *(mesh **)data;
    if (!__atomic_load_n(&m->destroyed, __ATOMIC_ACQUIRE) && !settle(m)) {
        cog_loop_queue(settle_queued, &m, sizeof m);
        return;
    }
    let_go(m);
}

// A vertex format's bytes, 0 for NONE and for a value no cog_gfx_vertex_format names.
static uint32_t format_size(uint8_t format) {
    static const uint8_t sizes[] = {
        [COG_GFX_VERTEX_FLOAT32] = 4,   [COG_GFX_VERTEX_FLOAT32X2] = 8,  [COG_GFX_VERTEX_FLOAT32X3] = 12,
        [COG_GFX_VERTEX_FLOAT32X4] = 16, [COG_GFX_VERTEX_FLOAT16X2] = 4,  [COG_GFX_VERTEX_FLOAT16X4] = 8,
        [COG_GFX_VERTEX_UNORM8X2] = 2,  [COG_GFX_VERTEX_UNORM8X4] = 4,   [COG_GFX_VERTEX_SNORM8X2] = 2,
        [COG_GFX_VERTEX_SNORM8X4] = 4,  [COG_GFX_VERTEX_UNORM16X2] = 4,  [COG_GFX_VERTEX_UNORM16X4] = 8,
        [COG_GFX_VERTEX_SNORM16X2] = 4, [COG_GFX_VERTEX_SNORM16X4] = 8,  [COG_GFX_VERTEX_UINT8X2] = 2,
        [COG_GFX_VERTEX_UINT8X4] = 4,   [COG_GFX_VERTEX_SINT8X2] = 2,    [COG_GFX_VERTEX_SINT8X4] = 4,
        [COG_GFX_VERTEX_UINT16X2] = 4,  [COG_GFX_VERTEX_UINT16X4] = 8,   [COG_GFX_VERTEX_SINT16X2] = 4,
        [COG_GFX_VERTEX_SINT16X4] = 8,  [COG_GFX_VERTEX_UINT32] = 4,     [COG_GFX_VERTEX_UINT32X2] = 8,
        [COG_GFX_VERTEX_UINT32X3] = 12, [COG_GFX_VERTEX_UINT32X4] = 16,  [COG_GFX_VERTEX_SINT32] = 4,
        [COG_GFX_VERTEX_SINT32X2] = 8,  [COG_GFX_VERTEX_SINT32X3] = 12,  [COG_GFX_VERTEX_SINT32X4] = 16,
        [COG_GFX_VERTEX_UNORM10_10_10_2] = 4,
    };
    return format < sizeof sizes ? sizes[format] : 0;
}

// Fills drawn's offsets and stride from its layout: attributes in location order, each aligned to its size up to 4
// bytes, the stride rounded up to 4. False, failing call, for a format no cog_gfx_vertex_format names.
static bool lay_out(cog_scene_mesh *drawn, const char *call) {
    uint32_t offset = 0;
    for (uint32_t location = 0; location < 16; location++) {
        uint8_t format = drawn->layout.formats[location];
        if (format == COG_GFX_VERTEX_NONE) continue;
        uint32_t size = format_size(format);
        if (!size) {
            cog_fail_at_call(call, "layout.formats[%u] is %u, no cog_gfx_vertex_format", location, format);
            return false;
        }
        uint32_t align = size < 4 ? size : 4;
        offset = (offset + align - 1) / align * align;
        drawn->offsets[location] = offset;
        offset += size;
    }
    drawn->stride = (offset + 3) / 4 * 4;
    return true;
}

// Whether vertices and indices make a mesh of drawn's layout, failing call if not.
static bool valid(const char *call, cog_scene_mesh *drawn, cog_bytes vertices, cog_bytes indices) {
    if (drawn->layout.formats[0] == COG_GFX_VERTEX_NONE) {
        cog_fail_at_call(call, "layout has no position at location 0");
        return false;
    }
    if (!lay_out(drawn, call)) return false;
    const char *wrong = !vertices.size                    ? "vertices is empty"
                        : !vertices.ptr                   ? "vertices.ptr is NULL"
                        : indices.size && !indices.ptr    ? "indices.ptr is NULL"
                        : indices.size % 4                ? "indices.size is no whole number of 32-bit indices"
                        : indices.size / 4 % 3            ? "indices are no whole number of triangles"
                        : vertices.size % drawn->stride   ? "vertices.size is no whole number of vertices"
                                                          : nullptr;
    if (wrong) {
        cog_fail_at_call(call, "%s", wrong);
        return false;
    }
    drawn->vertex_count = (uint32_t)(vertices.size / drawn->stride);
    drawn->index_count = (uint32_t)(indices.size / 4);
    for (uint32_t i = 0; i < drawn->index_count; i++) {
        uint32_t index;
        memcpy(&index, (const char *)indices.ptr + i * 4, 4);
        if (index < drawn->vertex_count) continue;
        cog_fail_at_call(call, "indices[%u] is %" PRIu32 ", past the %u vertices", i, index, drawn->vertex_count);
        return false;
    }
    return true;
}

// A new buffer of usage holding data, part of a mesh.
static cog_gfx_buffer make_part(uint32_t usage, cog_bytes data, const char *call) {
    cog_gfx_object *buffer = cog_gfx_object_new(COG_GFX_KIND_BUFFER, data.ptr, data.size);
    buffer->usage = usage;
    return (cog_gfx_buffer){cog_gfx_put_part(cog_new_resource_id(), &cog_gfx_buffer_resource, buffer, call)};
}

cog_mesh cog_mesh_create(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices) {
    static const char call[] = "cog_mesh_create";
    if (!res.id) return (cog_mesh){};
    cog_scene_mesh drawn = {.layout = layout};
    if (!valid(call, &drawn, vertices, indices)) return (cog_mesh){};
    mesh *m = cog_alloc_zero(sizeof *m);
    m->drawn = drawn;
    m->holds = 2;
    m->handle = res.id;
    m->drawn.vertices = make_part(COG_GFX_BUFFER_VERTEX, vertices, call);
    if (indices.size) m->drawn.indices = make_part(COG_GFX_BUFFER_INDEX, indices, call);
    // Refused or dropped, m was destroyed, and the settling only lets go of it. Once queued, m may be gone.
    uint64_t handle = cog_resource_put(res, &mesh_type, m, COG_RESOURCE_PENDING, call);
    if (cog_gfx_rendering())
        settle_queued(&m);
    else
        cog_loop_queue(settle_queued, &m, sizeof m);
    return (cog_mesh){handle};
}

cog_mesh cog_mesh_get(const char *id) {
    cog_scene_embed();
    return (cog_mesh){cog_resource_get(id, &mesh_type, __func__, nullptr).id};
}

void cog_mesh_destroy(cog_mesh mesh) {
    cog_resource_destroy(mesh.id, &mesh_type, __func__);
}

const cog_scene_mesh *cog_scene_mesh_ready(cog_mesh mesh, const char *call) {
    cog_resource_state state;
    struct mesh *m = cog_resource_object(mesh.id, &mesh_type, call, &state, nullptr);
    return m && state == COG_RESOURCE_READY ? &m->drawn : nullptr;
}

// The attachment.

void cog_node_set_mesh(cog_node node, cog_mesh mesh) {
    if (!mesh.id) {
        cog_scene_detach(node, COG_SCENE_MESH, __func__);
        return;
    }
    cog_mesh *record = cog_scene_attach(node, COG_SCENE_MESH, __func__);
    if (record) *record = mesh;
}

cog_mesh cog_node_get_mesh(cog_node node) {
    const cog_mesh *record = cog_scene_get_record(node, COG_SCENE_MESH, __func__);
    return record ? *record : (cog_mesh){};
}
