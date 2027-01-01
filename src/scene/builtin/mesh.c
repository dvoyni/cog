// Meshes (api.md, scene; architecture.md, Scene, Meshes and Resources): a resource whose layout and data are checked
// at its create and at each update, from any thread. Each makes a version of it: a vertex buffer and, when indexed, an
// index buffer, 16-bit where every index fits and 32-bit otherwise, gfx buffers made as the mesh's parts and uploaded
// on the main thread, with the bounds of its positions. Versions are drawn in the order they were made, each once its
// parts are uploaded, at step 2 of a frame or at once inside the render callback: the create's turns the mesh READY,
// or FAILED with a part that failed; an update's replaces what was drawn, whose parts go once the frame ends, or is
// dropped and logged where a part failed.
//
// An update into a handle holding no mesh while its id loads, or holding one whose id reloads and has not created into
// it yet, is held, its data copied, until a create puts into that handle. Creates, updates and the settling take one
// lock, so a held update is made after the create's version, and an update made at once after the one before it.
//
// A mesh is listed for a device loss from its create, on the main thread ahead of its parts' building, so a loss that
// takes the parts of its create's version, not drawn yet, finds it too, and that version is not left to wait for them
// for good. A loss takes its parts: it is lost, its versions not drawn yet dropped, so its id's reload, or a create
// into its handle, puts a new mesh in its place. An update to a lost mesh is held, as for any mesh, while its id
// reloads, and otherwise does nothing: changes made before the loss go with it.
//
// A mesh has holds, each let go on the main thread under the lock: its resource's, which its type's destroy lets go
// by queueing the release, and its settling's while one is queued. So the settling never runs on a freed mesh, a mesh
// drawn stays until the frame ends, and its parts go with it once both have let go. An update finds the mesh under the
// lock, so it never finds one freed.
//
// A placed mesh, a text's glyph mesh, is another kind: READY from its create, it draws a part of buffers its owner
// keeps, where the owner last placed it, and has no parts, versions or updates of its own. A device loss takes nothing
// of it: its owner places it again.
//
// Meshes made together over one pair of buffers, for src/gltf/ (scene/shared_mesh.h), are ordinary but for that: each
// has one version, its own part of the pair, and takes no update. The pair counts the meshes that still use it and goes
// with the last. They are listed for a loss by one task and put under the lock, so that a loss takes all of them or
// none.
//
// What another module put on a mesh, its extra, is kept apart from the mesh, since who asked for it reads it until the
// frame ends. The mesh lets go of it as it is destroyed or lost, on any thread, and it is released between a frame's
// updates and the next's, or at the shutdown, which releases those of the meshes still there too.

#include "gfx/api.h"
#include "platform/api.h"
#include "scene/builtin/scene.h"
#include "scene/shared_mesh.h"
#include "scene/vertex_format.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// A version of a mesh: its parts as drawing reads them, and the bounds of its positions.
typedef struct version {
    scene_mesh drawn;
    cog_box bounds;
} version;

// What a module put on a mesh, from the call that makes the mesh until it is released.
typedef struct kept_extra {
    cog_mesh_extra extra;
    struct kept_extra *next;
    bool is_let_go; // no mesh has it any more
} kept_extra;

struct mesh;

// The buffers that meshes made together share, until the last of them lets go of them.
typedef struct shared_buffers {
    uint32_t user_count; // the main thread's, once the first mesh is put
    uint32_t mesh_count;
    struct mesh *meshes[]; // for their listing, before which none is freed
} shared_buffers;

typedef struct mesh {
    uint64_t handle;
    scene_mesh shape; // its layout, offsets and stride, as its create laid them out
    // Under the lock.
    version *versions; // made and not drawn yet, in the order they were made
    uint32_t count, capacity;
    cog_box bounds; // what is drawn's
    bool settling;  // a settling is queued, holding the mesh
    uint32_t holds;
    bool destroyed; // set by its type's destroy, from any thread
    bool lost;      // its parts went with the device
    bool placed;    // it draws a part of buffers its owner keeps, and has no versions
    shared_buffers *shared; // what its one version's parts are of, NULL for its own: freed once it lets go of them
    kept_extra *extra; // atomic; NULL for none, and once the mesh is destroyed or lost
    // Written under the lock on the main thread, and read there.
    scene_mesh drawn;     // what is drawn: no vertices until the create's version is
    cog_gfx_made made;    // listed from its create, on the main thread, until it is lost or freed
} mesh;

static cog_mutex lock;

// ---- extras

// Every extra not released yet, under the lock, and whether any of them has been let go of.
static kept_extra *extras;
static bool has_let_go;

// The flags given so far, each once and never freed, as modules give a few, so that equal ones are one pointer. Under
// the lock.
typedef struct flag_name {
    struct flag_name *next;
    char text[];
} flag_name;

static const char *keep_flag(const char *flag) {
    static flag_name *first;
    for (const flag_name *name = first; name; name = name->next)
        if (strcmp(name->text, flag) == 0) return name->text;
    const size_t size = strlen(flag) + 1;
    flag_name *name = core_api->alloc(sizeof *name + size);
    name->next = first;
    first = name;
    return memcpy(name->text, flag, size);
}

static kept_extra *keep_extra(const cog_mesh_extra *extra) {
    const cog_core_api *core = core_api;
    kept_extra *kept = core->alloc(sizeof *kept);
    core->mutex_lock(&lock);
    *kept = (kept_extra){.extra = *extra, .next = extras};
    if (extra->flag) kept->extra.flag = keep_flag(extra->flag);
    extras = kept;
    core->mutex_unlock(&lock);
    return kept;
}

// Has *extra, NULL for none, released on the main thread once the frame ends, leaving none there.
static void let_go_of_extra(kept_extra **extra) {
    kept_extra *kept = __atomic_exchange_n(extra, nullptr, __ATOMIC_ACQ_REL);
    if (!kept) return;
    __atomic_store_n(&kept->is_let_go, true, __ATOMIC_RELEASE);
    __atomic_store_n(&has_let_go, true, __ATOMIC_RELEASE);
}

// Releases the extras let go of, or every one, each off the list first and outside the lock, so that a release may
// make meshes and destroy them. Of every one, the memory stays, since meshes still name it. The main thread's.
static void release_extras(bool every) {
    const cog_core_api *core = core_api;
    for (;;) {
        core->mutex_lock(&lock);
        kept_extra **at = &extras;
        while (*at && !every && !__atomic_load_n(&(*at)->is_let_go, __ATOMIC_ACQUIRE)) at = &(*at)->next;
        kept_extra *kept = *at;
        if (kept) *at = kept->next;
        core->mutex_unlock(&lock);
        if (!kept) return;
        if (kept->extra.release) kept->extra.release(kept->extra.data);
        if (!every) core->free(kept);
    }
}

void scene_mesh_extras_release_let_go(void *, uint64_t) {
    if (__atomic_exchange_n(&has_let_go, false, __ATOMIC_ACQ_REL)) release_extras(false);
}

void scene_mesh_extras_release_every(void *) {
    release_extras(true);
}

static void destroy_parts(const scene_mesh *drawn) {
    core_api->resource_destroy(drawn->vertices.id, gfx_resource_type_get(COG_GFX_RESOURCE_BUFFER),
                               "scene_api->mesh_destroy");
    core_api->resource_destroy(drawn->indices.id, gfx_resource_type_get(COG_GFX_RESOURCE_BUFFER),
                               "scene_api->mesh_destroy");
}

// Lets go of m's parts in drawn, a version of its or what is drawn: destroys them, or, where others share them, once
// the last has let go. The main thread's.
static void let_go_of_parts(const mesh *m, const scene_mesh *drawn) {
    if (m->shared && drawn->vertices.id) {
        if (--m->shared->user_count) return;
        core_api->free(m->shared);
    }
    destroy_parts(drawn);
}

// Lets go of m's versions not drawn yet.
static void let_go_of_versions(mesh *m) {
    for (uint32_t i = 0; i < m->count; i++) let_go_of_parts(m, &m->versions[i].drawn);
    m->count = 0;
}

static void destroy_parts_queued(void *data) {
    destroy_parts(data);
}

// Lets go of one of m's holds, freeing it with its parts after the last. The main thread's.
static void let_go(mesh *m) {
    core_api->mutex_lock(&lock);
    bool last = !--m->holds;
    core_api->mutex_unlock(&lock);
    if (!last) return;
    gfx_api->made_remove(&m->made);
    if (!m->placed) let_go_of_parts(m, &m->drawn);
    let_go_of_versions(m);
    core_api->free(m->versions);
    core_api->free(m);
}

static void let_go_queued(void *data) {
    let_go(*(mesh **)data);
}

static void destroy(void *object) {
    mesh *m = object;
    __atomic_store_n(&m->destroyed, true, __ATOMIC_RELEASE);
    let_go_of_extra(&m->extra);
    scene_bounds_changed();
    platform_api->loop_queue(let_go_queued, &m, sizeof m);
}

const cog_resource_type scene_mesh_resource = {.name = "mesh", .destroy = destroy};

// A device loss's release: m's parts went with the device, so m is lost, and the versions not drawn yet go, with its
// extra.
static bool lose(void *object) {
    const cog_core_api *core = core_api;
    mesh *m = object;
    let_go_of_extra(&m->extra);
    core->mutex_lock(&lock);
    m->lost = true;
    let_go_of_versions(m);
    core->mutex_unlock(&lock);
    return true;
}

// ---- settling

// The state of a part, 0 for none, READY.
static cog_resource_state part_state(cog_gfx_buffer part) {
    if (!part.id) return COG_RESOURCE_READY;
    cog_resource_state state;
    core_api->resource_object(part.id, gfx_resource_type_get(COG_GFX_RESOURCE_BUFFER), "scene_api->mesh_create", &state,
                              nullptr);
    return state;
}

// Draws m's versions whose parts have settled, in order, the first turning m READY, or FAILED with a part that
// failed: true once none is left, false while the next one's parts are pending. Under the lock, on the main thread.
static bool settle(mesh *m) {
    while (m->count) {
        version v = m->versions[0];
        cog_resource_state vertices = part_state(v.drawn.vertices), indices = part_state(v.drawn.indices);
        if (vertices == COG_RESOURCE_PENDING || indices == COG_RESOURCE_PENDING) return false;
        memmove(m->versions, m->versions + 1, --m->count * sizeof *m->versions);
        const char *failed = vertices == COG_RESOURCE_FAILED ? "vertex"
                             : indices == COG_RESOURCE_FAILED ? "index"
                                                              : nullptr;
        if (failed) {
            let_go_of_parts(m, &v.drawn);
            if (m->drawn.vertices.id) {
                const char *id = core_api->resource_id_of(m->handle);
                if (id)
                    core_api->fail_later("\"%s\": mesh: an update's %s buffer failed", id, failed);
                else
                    core_api->fail_later("mesh 0x%016" PRIx64 ": an update's %s buffer failed", m->handle, failed);
                continue;
            }
            let_go_of_versions(m);
            core_api->resource_failed(m->handle, m, "its %s buffer failed", failed);
            return true;
        }
        // What was drawn may be in a pass encoded this frame. An update takes its place, so it is shared with none.
        bool first = !m->drawn.vertices.id;
        if (!first) platform_api->loop_queue(destroy_parts_queued, &m->drawn, sizeof m->drawn);
        m->drawn = v.drawn;
        m->bounds = v.bounds;
        scene_bounds_changed();
        if (first) core_api->resource_ready(m->handle, m);
    }
    return true;
}

// The queued settling: tries again at the next frame while a version's parts are pending, then lets go of its hold.
static void settle_queued(void *data) {
    mesh *m = *(mesh **)data;
    core_api->mutex_lock(&lock);
    bool done = __atomic_load_n(&m->destroyed, __ATOMIC_ACQUIRE) || settle(m);
    if (done) m->settling = false;
    core_api->mutex_unlock(&lock);
    if (!done) {
        platform_api->loop_queue(settle_queued, &m, sizeof m);
        return;
    }
    let_go(m);
}

// Lists m for a device loss, unless it went first. The main thread's.
static void list_for_loss(mesh *m) {
    if (!__atomic_load_n(&m->destroyed, __ATOMIC_ACQUIRE)) gfx_api->made_add(&m->made, m->handle, m, lose);
}

// The queued listing, which the settling queued after it holds m for.
static void list_queued(void *data) {
    list_for_loss(*(mesh **)data);
}

// The queued listing of meshes that share buffers.
static void list_shared_queued(void *data) {
    const shared_buffers *shared = *(shared_buffers **)data;
    for (uint32_t i = 0; i < shared->mesh_count; i++) list_for_loss(shared->meshes[i]);
}

// Whether m needs a settling queued for a version added: true, holding it, unless one is queued already. Under the
// lock.
static bool start_settling(mesh *m) {
    if (m->settling) return false;
    m->settling = true;
    m->holds++;
    return true;
}

// ---- layouts and data

bool scene_layout_has_attribute(const cog_mesh_layout *layout, uint32_t location) {
    const scene_vertex_format *format = scene_get_vertex_format(layout->formats[location]);
    if (!format) return false;
    // Joints and weights of fewer components would have a shader read 1 for the last weight.
    if ((location == 5 || location == 6) && format->count != 4) return false;
    return location == 5 ? format->kind == SCENE_COMPONENT_UINT : scene_is_read_as_floats(format);
}

constexpr size_t wrong_size = 160;

// Fills shape's offsets and stride from its layout. False, with why in wrong, for no position or a format no
// cog_gfx_vertex_format names.
static bool lay_out(scene_mesh *shape, char wrong[wrong_size]) {
    if (shape->layout.formats[0] == COG_GFX_VERTEX_NONE) {
        snprintf(wrong, wrong_size, "layout has no position at location 0");
        return false;
    }
    const scene_vertex_layout laid = scene_lay_out_vertex(&shape->layout);
    if (laid.wrong_location < 16) {
        snprintf(wrong, wrong_size, "layout.formats[%u] is %u, no cog_gfx_vertex_format", laid.wrong_location,
                 shape->layout.formats[laid.wrong_location]);
        return false;
    }
    memcpy(shape->offsets, laid.offsets, sizeof laid.offsets);
    shape->stride = laid.stride;
    shape->slots = laid.attribute_count > 8 ? 2 : 1;
    return true;
}

// Whether vertices and indices are data of any mesh: false, with why in wrong, if not.
static bool data_valid(cog_bytes vertices, cog_bytes indices, char wrong[wrong_size]) {
    const char *why = !vertices.size                 ? "vertices is empty"
                      : !vertices.ptr                ? "vertices.ptr is NULL"
                      : indices.size && !indices.ptr ? "indices.ptr is NULL"
                      : indices.size % 4             ? "indices.size is no whole number of 32-bit indices"
                      : indices.size / 4 % 3         ? "indices are no whole number of triangles"
                                                     : nullptr;
    if (why) snprintf(wrong, wrong_size, "%s", why);
    return !why;
}

// Index i of indices.
static uint32_t index_at(cog_bytes indices, uint32_t i) {
    uint32_t index;
    memcpy(&index, (const char *)indices.ptr + (size_t)i * 4, 4);
    return index;
}

// Whether vertices and indices, data_valid, make a mesh of drawn's layout: its counts and index format set, U16 where
// every index fits, or false, with why in wrong, if not.
static bool fits(scene_mesh *drawn, cog_bytes vertices, cog_bytes indices, char wrong[wrong_size]) {
    if (vertices.size % drawn->stride) {
        snprintf(wrong, wrong_size, "vertices.size is no whole number of vertices");
        return false;
    }
    drawn->vertex_count = (uint32_t)(vertices.size / drawn->stride);
    drawn->index_count = (uint32_t)(indices.size / 4);
    uint32_t largest = 0;
    for (uint32_t i = 0; i < drawn->index_count; i++) {
        uint32_t index = index_at(indices, i);
        if (index > largest) largest = index;
        if (index < drawn->vertex_count) continue;
        snprintf(wrong, wrong_size, "indices[%u] is %" PRIu32 ", past the %u vertices", i, index, drawn->vertex_count);
        return false;
    }
    drawn->index_format = largest <= UINT16_MAX ? COG_GFX_INDEX_U16 : COG_GFX_INDEX_U32;
    return true;
}

// ---- bounds

// Grows box around count positions of component_count floats, up to 3, the first at p and the others stride apart, a NaN
// left out.
static inline cog_box grow_around_floats(cog_box box, const unsigned char *p, uint32_t count, size_t stride,
                                         uint32_t component_count) {
    for (uint32_t i = 0; i < count; i++) {
        cog_vec3 v = {};
        memcpy(&v, p + i * stride, component_count * sizeof(float));
        box.min.x = v.x < box.min.x ? v.x : box.min.x;
        box.min.y = v.y < box.min.y ? v.y : box.min.y;
        box.min.z = v.z < box.min.z ? v.z : box.min.z;
        box.max.x = v.x > box.max.x ? v.x : box.max.x;
        box.max.y = v.y > box.max.y ? v.y : box.max.y;
        box.max.z = v.z > box.max.z ? v.z : box.max.z;
    }
    return box;
}

// The box around the positions of vertices, laid out as drawn's, its components past the format's 0; empty for none
// but NaNs.
static cog_box bounds_of(const scene_mesh *drawn, cog_bytes vertices) {
    const scene_vertex_format *f = scene_get_vertex_format(drawn->layout.formats[0]);
    cog_box box = {{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};
    const unsigned char *first = (const unsigned char *)vertices.ptr + drawn->offsets[0];
    const uint32_t count = drawn->vertex_count, stride = drawn->stride;
    // Floats, which most meshes have, by a loop of their own, many times faster than each component by its kind, and 3
    // of them by one made for 3.
    if (f->kind == SCENE_COMPONENT_FLOAT) {
        box = f->count < 3 ? grow_around_floats(box, first, count, stride, f->count)
                           : grow_around_floats(box, first, count, stride, 3);
    } else {
        for (uint32_t i = 0; i < count; i++) {
            const cog_vec3 v = scene_read_vec3(f, first + (size_t)i * stride);
            box.min = (cog_vec3){fminf(box.min.x, v.x), fminf(box.min.y, v.y), fminf(box.min.z, v.z)};
            box.max = (cog_vec3){fmaxf(box.max.x, v.x), fmaxf(box.max.y, v.y), fmaxf(box.max.z, v.z)};
        }
    }
    if (!(box.min.x <= box.max.x && box.min.y <= box.max.y && box.min.z <= box.max.z)) return (cog_box){};
    return box;
}

// ---- versions

// A new buffer of usage holding data, part of a mesh.
static cog_gfx_buffer make_part(uint32_t usage, cog_bytes data) {
    return gfx_api->buffer_create_part(core_api->new_resource_id(), usage, data);
}

// Makes drawn's parts of vertices and indices, which fit it: the indices in its format.
static void make_parts(scene_mesh *drawn, cog_bytes vertices, cog_bytes indices) {
    drawn->vertices = make_part(COG_GFX_BUFFER_VERTEX, vertices);
    if (drawn->index_count && drawn->index_format == COG_GFX_INDEX_U16) {
        cog_arena *arena = core_api->get_thread_arena();
        size_t start = core_api->arena_mark(arena);
        uint16_t *narrow = COG_ARENA_ALLOC_ARRAY(arena, uint16_t, drawn->index_count);
        for (uint32_t i = 0; i < drawn->index_count; i++) narrow[i] = (uint16_t)index_at(indices, i);
        drawn->indices =
            make_part(COG_GFX_BUFFER_INDEX, (cog_bytes){narrow, (size_t)drawn->index_count * sizeof *narrow});
        core_api->arena_reset_to(arena, start);
    } else if (drawn->index_count) {
        drawn->indices = make_part(COG_GFX_BUFFER_INDEX, indices);
    }
}

// Adds to m the version drawn, its parts made, whose positions are those of vertices.
static void add_version(mesh *m, const scene_mesh *drawn, cog_bytes vertices) {
    if (m->count == m->capacity) {
        m->capacity = m->capacity ? m->capacity * 2 : 1;
        m->versions = core_api->realloc(m->versions, m->capacity * sizeof *m->versions);
    }
    m->versions[m->count++] = (version){.drawn = *drawn, .bounds = bounds_of(drawn, vertices)};
}

// Adds to m the version of vertices and indices, which fit drawn, its parts made.
static void make_version(mesh *m, scene_mesh *drawn, cog_bytes vertices, cog_bytes indices) {
    make_parts(drawn, vertices, indices);
    add_version(m, drawn, vertices);
}

// Whether m takes an update of vertices and indices, data_valid: false, with why in wrong, if not, and *drawn as fits
// sets it if so.
static bool takes_update(const mesh *m, scene_mesh *drawn, cog_bytes vertices, cog_bytes indices,
                         char wrong[wrong_size]) {
    const char *why = m->placed ? "a text's mesh is scene's to lay out"
                      : m->shared ? "its buffers are shared: make a new one"
                      : __atomic_load_n(&m->extra, __ATOMIC_ACQUIRE)
                          ? "made with an extra, it takes no update: make a new one"
                          : nullptr;
    if (why) snprintf(wrong, wrong_size, "%s", why);
    *drawn = m->shape;
    return !why && fits(drawn, vertices, indices, wrong);
}

// ---- updates held for a create

// An update held: the handle it was given and its data, copied.
typedef struct held {
    uint64_t handle;
    void *vertices, *indices;
    size_t vertices_size, indices_size;
} held;

// The updates held, in the order they were given. Under the lock.
static struct {
    held *items;
    uint32_t count, capacity;
} holding;

static void free_held(held *h) {
    core_api->free(h->vertices);
    core_api->free(h->indices);
}

// Whether the update of a handle in state, holding m, reloading or not, waits for a create.
static bool waits(const mesh *m, cog_resource_state state, bool reloading) {
    return m ? reloading : state == COG_RESOURCE_PENDING;
}

// Drops the updates held for handles that will take none: no longer loading nor reloading, their ids unloaded or
// failed. Under the lock.
static void drop_abandoned(void) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < holding.count; i++) {
        held *h = &holding.items[i];
        cog_resource_state state;
        bool reloading;
        mesh *m = core_api->resource_object(h->handle, &scene_mesh_resource, nullptr, &state, &reloading);
        if (waits(m, state, reloading))
            holding.items[kept++] = *h;
        else
            free_held(h);
    }
    holding.count = kept;
}

// Holds an update of vertices and indices, copied, for handle; the abandoned ones are dropped only when the list is
// full. Under the lock.
static void hold(uint64_t handle, cog_bytes vertices, cog_bytes indices) {
    if (holding.count == holding.capacity) drop_abandoned();
    if (holding.count == holding.capacity) {
        holding.capacity = holding.capacity ? holding.capacity * 2 : 16;
        holding.items = core_api->realloc(holding.items, holding.capacity * sizeof *holding.items);
    }
    holding.items[holding.count++] = (held){
        .handle = handle,
        .vertices = memcpy(core_api->alloc(vertices.size), vertices.ptr, vertices.size),
        .indices = indices.size ? memcpy(core_api->alloc(indices.size), indices.ptr, indices.size) : nullptr,
        .vertices_size = vertices.size,
        .indices_size = indices.size,
    };
}

// Makes the updates held for handle, which a create has just put into, after its version: into the mesh it holds now,
// logging those that do not fit it; the rest wait on, or are dropped where it will take none. The mesh to queue a
// settling for, held, or NULL for none. Under the lock.
static mesh *take_held(uint64_t handle) {
    if (!holding.count) return nullptr;
    cog_resource_state state;
    bool reloading;
    mesh *m = core_api->resource_object(handle, &scene_mesh_resource, nullptr, &state, &reloading);
    if (waits(m, state, reloading)) return nullptr;
    bool settling = false;
    uint32_t kept = 0;
    for (uint32_t i = 0; i < holding.count; i++) {
        held *h = &holding.items[i];
        if (h->handle != handle) {
            holding.items[kept++] = *h;
            continue;
        }
        cog_bytes vertices = {h->vertices, h->vertices_size}, indices = {h->indices, h->indices_size};
        if (m && state != COG_RESOURCE_FAILED) {
            scene_mesh drawn;
            char wrong[wrong_size];
            if (takes_update(m, &drawn, vertices, indices, wrong)) {
                make_version(m, &drawn, vertices, indices);
                settling = start_settling(m) || settling;
            } else {
                core_api->fail_later("scene_api->mesh_update: mesh 0x%016" PRIx64 ": %s", handle, wrong);
            }
        }
        free_held(h);
    }
    holding.count = kept;
    return settling ? m : nullptr;
}

// ---- the calls

// Whether flag, NULL for none, is one that a mesh's extra may have: false, with why in wrong, if not.
static bool check_flag(const char *flag, char wrong[wrong_size]) {
    if (!flag || strncmp(flag, "HAS_", 4) == 0) return true;
    static const char not_a_flag[] = "extra->flag begins with no HAS_";
    memcpy(wrong, not_a_flag, sizeof not_a_flag);
    return false;
}

// A new mesh of shape for handle, with extra, NULL for none: held by its resource and by its settling.
static mesh *make_mesh(uint64_t handle, const scene_mesh *shape, kept_extra *extra) {
    mesh *m = core_api->alloc_zero(sizeof *m);
    m->handle = handle;
    m->shape = *shape;
    m->extra = extra;
    m->holds = 2;
    m->settling = true;
    return m;
}

// What a put leaves to settle once the lock is let go of: the mesh put, and the one that its handle kept, NULL for
// none.
typedef struct put_meshes {
    mesh *made, *kept;
} put_meshes;

// Puts m, its version added, into its handle, with the updates held for that, and gives what to settle in put: 0 where
// refused. Under the lock.
static cog_mesh put_mesh(mesh *m, put_meshes *put, const char *call) {
    const cog_resource res = {m->handle};
    const cog_mesh made = {core_api->resource_put(res, &scene_mesh_resource, m, COG_RESOURCE_PENDING, call)};
    *put = (put_meshes){m, take_held(res.id)};
    return made;
}

// Has what was put settled. Refused or dropped, the mesh made was destroyed, and its settling only lets go of it. Once
// queued, it may be gone.
static void settle_put(const put_meshes *put) {
    scene_run_on_main(settle_queued, put->made);
    // A reload's create into a live mesh keeps it, and the updates held for it go to it.
    if (put->kept) scene_run_on_main(settle_queued, put->kept);
}

cog_mesh scene_mesh_create_with_extra(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                                      const cog_mesh_extra *extra) {
    const cog_core_api *core = core_api;
    const char *call = extra ? "scene_api->mesh_create_with_extra" : "scene_api->mesh_create";
    kept_extra *own_extra = extra ? keep_extra(extra) : nullptr;
    scene_mesh shape = {.layout = layout, .flag = extra ? own_extra->extra.flag : nullptr};
    char wrong[wrong_size];
    bool valid = lay_out(&shape, wrong) && data_valid(vertices, indices, wrong) && check_flag(shape.flag, wrong);
    scene_mesh drawn = shape;
    valid = valid && fits(&drawn, vertices, indices, wrong);
    if (!res.id || !valid) {
        if (res.id) core->fail_at_call(call, "%s", wrong);
        let_go_of_extra(&own_extra);
        return (cog_mesh){};
    }
    mesh *m = make_mesh(res.id, &shape, own_extra);
    // Listed before its parts are made, at once inside the render callback, else queued ahead of their building.
    scene_run_on_main(list_queued, m);
    make_version(m, &drawn, vertices, indices);
    put_meshes put;
    core->mutex_lock(&lock);
    const cog_mesh made = put_mesh(m, &put, call);
    core->mutex_unlock(&lock);
    settle_put(&put);
    return made;
}

cog_mesh scene_mesh_create(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices) {
    return scene_mesh_create_with_extra(res, layout, vertices, indices, nullptr);
}

// Whether part, parts[number], is a part of vertices and indices that fit whole: false, with why in wrong, if not.
static bool is_part_valid(const scene_shared_mesh *part, uint32_t number, const scene_mesh *whole, cog_bytes indices,
                          char wrong[wrong_size]) {
    if (!part->vertex_count || part->first_vertex > whole->vertex_count ||
        part->vertex_count > whole->vertex_count - part->first_vertex) {
        snprintf(wrong, wrong_size, "parts[%u] has %u vertices from %u, of %u", number, part->vertex_count,
                 part->first_vertex, whole->vertex_count);
        return false;
    }
    if (!part->index_count || part->index_count % 3 || part->first_index > whole->index_count ||
        part->index_count > whole->index_count - part->first_index) {
        snprintf(wrong, wrong_size, "parts[%u] has %u indices from %u, no whole number of triangles of the %u", number,
                 part->index_count, part->first_index, whole->index_count);
        return false;
    }
    for (uint32_t i = 0; i < part->index_count; i++) {
        const uint32_t index = index_at(indices, part->first_index + i);
        if (index >= part->first_vertex && index - part->first_vertex < part->vertex_count) continue;
        snprintf(wrong, wrong_size, "parts[%u]'s index %u is %u, none of its own vertices", number, i, index);
        return false;
    }
    return true;
}

bool scene_mesh_create_shared(cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                              const scene_shared_mesh *parts, uint32_t count, cog_mesh *meshes) {
    const cog_core_api *core = core_api;
    static const char call[] = "scene_mesh_create_shared";
    if (!count) {
        core->fail_at_call(call, "count is 0");
        return false;
    }
    scene_mesh whole = {.layout = layout};
    char wrong[wrong_size];
    bool valid =
        lay_out(&whole, wrong) && data_valid(vertices, indices, wrong) && fits(&whole, vertices, indices, wrong);
    for (uint32_t i = 0; valid && i < count; i++)
        valid = is_part_valid(&parts[i], i, &whole, indices, wrong) &&
                (!parts[i].extra || check_flag(parts[i].extra->flag, wrong));
    if (!valid) {
        core->fail_at_call(call, "%s", wrong);
        for (uint32_t i = 0; i < count; i++) {
            kept_extra *kept = parts[i].extra ? keep_extra(parts[i].extra) : nullptr;
            let_go_of_extra(&kept);
        }
        return false;
    }

    shared_buffers *shared = core->alloc(sizeof *shared + count * sizeof *shared->meshes);
    *shared = (shared_buffers){.user_count = count, .mesh_count = count};
    for (uint32_t i = 0; i < count; i++) {
        kept_extra *extra = parts[i].extra ? keep_extra(parts[i].extra) : nullptr;
        scene_mesh shape = whole;
        shape.flag = extra ? extra->extra.flag : nullptr;
        shape.vertex_count = parts[i].vertex_count;
        shape.first_vertex = parts[i].first_vertex;
        shape.first_index = parts[i].first_index;
        shape.index_count = parts[i].index_count;
        shared->meshes[i] = make_mesh(parts[i].res.id, &shape, extra);
        shared->meshes[i]->shared = shared;
    }
    cog_arena *arena = core->get_thread_arena();
    const size_t start = core->arena_mark(arena);
    put_meshes *puts = COG_ARENA_ALLOC_ARRAY(arena, put_meshes, count);
    // A loss that finds them listed waits for the lock, and so until all are put. It may free shared once it has that.
    core->mutex_lock(&lock);
    // Listed ahead of the parts' building, as one mesh is.
    scene_run_on_main(list_shared_queued, shared);
    make_parts(&whole, vertices, indices);
    for (uint32_t i = 0; i < count; i++) {
        scene_mesh drawn = shared->meshes[i]->shape;
        drawn.vertices = whole.vertices;
        drawn.indices = whole.indices;
        const size_t skipped = (size_t)parts[i].first_vertex * whole.stride;
        add_version(shared->meshes[i], &drawn,
                    (cog_bytes){(const char *)vertices.ptr + skipped, vertices.size - skipped});
    }

    bool made = true;
    for (uint32_t i = 0; i < count; i++) {
        meshes[i] = put_mesh(shared->meshes[i], &puts[i], call);
        made = made && meshes[i].id;
    }
    core->mutex_unlock(&lock);
    for (uint32_t i = 0; i < count; i++) settle_put(&puts[i]);
    core->arena_reset_to(arena, start);
    // One was refused, its handle taken: the others go, but for those of an id, which go with it.
    for (uint32_t i = 0; !made && i < count; i++) {
        if (!core->resource_managed(meshes[i].id)) scene_mesh_destroy(meshes[i]);
        meshes[i] = (cog_mesh){};
    }
    return made;
}

const cog_mesh_extra *scene_mesh_get_extra(cog_mesh mesh) {
    cog_resource_state state;
    // Without the lock, as whoever asks knows that the mesh lives.
    struct mesh *m =
        core_api->resource_object(mesh.id, &scene_mesh_resource, "scene_api->mesh_get_extra", &state, nullptr);
    const kept_extra *kept =
        m && state == COG_RESOURCE_READY ? __atomic_load_n(&m->extra, __ATOMIC_ACQUIRE) : nullptr;
    return kept ? &kept->extra : nullptr;
}

void scene_mesh_update(cog_mesh mesh, cog_bytes vertices, cog_bytes indices) {
    const cog_core_api *core = core_api;
    static const char call[] = "scene_api->mesh_update";
    char wrong[wrong_size];
    if (!mesh.id) return;
    if (!data_valid(vertices, indices, wrong)) {
        core->fail_at_call(call, "%s", wrong);
        return;
    }
    bool settling = false;
    core->mutex_lock(&lock);
    cog_resource_state state;
    bool reloading;
    struct mesh *m = core->resource_object(mesh.id, &scene_mesh_resource, call, &state, &reloading);
    scene_mesh drawn;
    // A failed mesh takes no update. One reloading is checked against what it was: its reload is expected to make it
    // again alike.
    bool failed = m && state == COG_RESOURCE_FAILED;
    bool misfit = m && !failed && !takes_update(m, &drawn, vertices, indices, wrong);
    if (!failed && !misfit && waits(m, state, reloading)) {
        hold(mesh.id, vertices, indices);
    } else if (!failed && !misfit && m && !m->lost) {
        make_version(m, &drawn, vertices, indices);
        settling = start_settling(m);
    }
    core->mutex_unlock(&lock);
    if (misfit) core->fail_at_call(call, "%s", wrong);
    if (settling) scene_run_on_main(settle_queued, m);
}

cog_box scene_mesh_get_bounds(cog_mesh mesh) {
    cog_box bounds = {};
    core_api->mutex_lock(&lock);
    struct mesh *m = core_api->resource_object(mesh.id, &scene_mesh_resource, "scene_api->mesh_get_bounds", nullptr, nullptr);
    if (m && (m->placed || m->drawn.vertices.id)) bounds = m->bounds;
    core_api->mutex_unlock(&lock);
    return bounds;
}

cog_mesh scene_mesh_get(const char *id) {
    scene_embed();
    return (cog_mesh){core_api->resource_get(id, &scene_mesh_resource, "scene_api->mesh_get", nullptr).id};
}

void scene_mesh_destroy(cog_mesh mesh) {
    core_api->resource_destroy(mesh.id, &scene_mesh_resource, "scene_api->mesh_destroy");
}

cog_mesh scene_mesh_create_placed(cog_mesh_layout layout, const char *call) {
    scene_mesh shape = {.layout = layout, .index_format = COG_GFX_INDEX_U32};
    char wrong[wrong_size];
    if (!lay_out(&shape, wrong)) {
        core_api->fail_at_call(call, "%s", wrong);
        return (cog_mesh){};
    }
    cog_resource res = core_api->new_resource_id();
    mesh *m = core_api->alloc_zero(sizeof *m);
    *m = (mesh){.handle = res.id, .shape = shape, .drawn = shape, .placed = true, .holds = 1};
    return (cog_mesh){core_api->resource_put(res, &scene_mesh_resource, m, COG_RESOURCE_READY, call)};
}

void scene_mesh_place(cog_mesh mesh, scene_mesh_part part, cog_box bounds) {
    core_api->mutex_lock(&lock);
    struct mesh *m = core_api->resource_object(mesh.id, &scene_mesh_resource, nullptr, nullptr, nullptr);
    bool moved = false;
    if (m) {
        m->drawn.vertices = part.vertices;
        m->drawn.indices = part.indices;
        m->drawn.first_index = part.first_index;
        m->drawn.index_count = part.index_count;
        moved = memcmp(&m->bounds, &bounds, sizeof bounds) != 0;
        m->bounds = bounds;
    }
    core_api->mutex_unlock(&lock);
    if (moved) scene_bounds_changed();
}

bool scene_mesh_bounds(cog_mesh mesh, cog_box *bounds) {
    cog_resource_state state;
    core_api->mutex_lock(&lock);
    struct mesh *m = core_api->resource_object(mesh.id, &scene_mesh_resource, nullptr, &state, nullptr);
    bool ready = m && state == COG_RESOURCE_READY;
    if (ready) *bounds = m->bounds;
    core_api->mutex_unlock(&lock);
    return ready;
}

bool scene_mesh_is_lost(cog_mesh mesh) {
    const struct mesh *m = core_api->resource_object(mesh.id, &scene_mesh_resource, nullptr, nullptr, nullptr);
    return m && m->lost;
}

const scene_mesh *scene_mesh_ready(cog_mesh mesh, const char *call) {
    cog_resource_state state;
    struct mesh *m = core_api->resource_object(mesh.id, &scene_mesh_resource, call, &state, nullptr);
    return m && state == COG_RESOURCE_READY && m->drawn.vertices.id ? &m->drawn : nullptr;
}

// ---- the attachment
