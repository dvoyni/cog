// What mesh_anim puts on a mesh with morph targets, and on its levels of detail (morph_extras.h; architecture.md, Morph
// targets, The form of a target): for each target only the vertices it moves, a bit for each and a record of 12 bytes,
// and the vertices themselves in one format, all in the one buffer that mesh_anim_packed_targets describes, which goes
// with the last of the meshes.
//
// The levels share one copy of the vertices they use, the simplest's first, so they share its blocks and its records
// too: each reads the first of them, as many as it has vertices.
//
// The buffer is made before the meshes are, so it is uploaded before them too, and a mesh that is READY has it there.
//
// What is given is read where it is and never copied: once for the largest change of each target, by the call, which
// tells the mesh's range and which targets move any vertex, once for which vertices they move, by which the buffer's
// size is known, and then only there, for the records.

#include "mesh_anim/morph_extras.h"
#include "gfx/api.h"
#include "scene/api.h"
#include "scene/vertex_format.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr uint64_t most_bytes = 128u << 20; // WebGPU's promise for one storage binding
constexpr float most_normal = 2;            // the farthest a normal's change goes along an axis

// ---- normals

// value, from -1 to 1, in bits as WGSL's pack2x16snorm has it.
static uint32_t pack_snorm16(float value) {
    return (uint32_t)(int32_t)floorf(0.5f + 32767 * value) & 0xffff;
}

uint32_t mesh_anim_pack_normal(cog_vec3 normal) {
    constexpr uint32_t no_normal = 0x80008000;
    const float length = fabsf(normal.x) + fabsf(normal.y) + fabsf(normal.z);
    if (!(length > 0 && length < INFINITY)) return no_normal;
    float x = normal.x / length, y = normal.y / length;
    if (normal.z < 0) {
        const float folded_x = (1 - fabsf(y)) * (x >= 0 ? 1.0f : -1.0f);
        y = (1 - fabsf(x)) * (y >= 0 ? 1.0f : -1.0f);
        x = folded_x;
    }
    return pack_snorm16(x) | pack_snorm16(y) << 16;
}

// ---- changes

float mesh_anim_find_largest(cog_bytes changes) {
    // Without its sign a float is ordered as its bits are, one that is not finite above every other.
    int32_t largest = 0;
    for (size_t i = 0; i < changes.size / 4; i++) {
        int32_t bits;
        memcpy(&bits, (const char *)changes.ptr + i * 4, 4);
        bits &= INT32_MAX;
        largest = bits > largest ? bits : largest;
    }
    float value;
    memcpy(&value, &largest, 4);
    return value;
}

// value, a change that scale makes a whole number of steps of, in those steps, the nearest.
static inline int32_t round_to_steps(float value, float scale) {
    const float steps = value * scale;
    return (int32_t)(steps + copysignf(0.5f, steps));
}

static inline float hold_normal(float value) {
    return value < -most_normal ? -most_normal : value > most_normal ? most_normal : value;
}

// How many steps of a record a change of 1 is.
typedef struct record_scale {
    float position, normal;
} record_scale;

// What a target does to a vertex, in the steps of a record.
typedef struct vertex_change {
    int32_t position[3], normal[3];
} vertex_change;

static inline vertex_change read_change(const cog_morph_target *target, uint32_t vertex, record_scale scale) {
    vertex_change read = {};
    float values[3];
    if (target->positions.size) {
        memcpy(values, (const char *)target->positions.ptr + (size_t)vertex * sizeof values, sizeof values);
        for (int i = 0; i < 3; i++) read.position[i] = round_to_steps(values[i], scale.position);
    }
    if (target->normals.size) {
        memcpy(values, (const char *)target->normals.ptr + (size_t)vertex * sizeof values, sizeof values);
        for (int i = 0; i < 3; i++) read.normal[i] = round_to_steps(hold_normal(values[i]), scale.normal);
    }
    return read;
}

static inline bool is_any(const vertex_change *of) {
    return of->position[0] | of->position[1] | of->position[2] | of->normal[0] | of->normal[1] | of->normal[2];
}

static void write_record(const vertex_change *of, uint32_t record[3]) {
    record[0] = ((uint32_t)of->position[0] & 0xffff) | (uint32_t)of->position[1] << 16;
    record[1] = ((uint32_t)of->position[2] & 0xffff) | ((uint32_t)of->normal[0] & 0xff) << 16 |
                (uint32_t)of->normal[1] << 24;
    record[2] = (uint32_t)of->normal[2] & 0xff;
}

// ---- the buffer

// The numbers of every vertex, 4 each.
static void write_vertices(const mesh_anim_morph_vertices *vertices, uint32_t *numbers) {
    const cog_mesh_layout *layout = vertices->layout;
    const scene_vertex_layout laid = scene_lay_out_vertex(layout);
    const scene_vertex_format *position = scene_get_vertex_format(layout->formats[0]);
    const scene_vertex_format *normal = scene_get_vertex_format(layout->formats[1]);
    if (normal && !scene_is_read_as_floats(normal)) normal = nullptr;
    for (uint32_t i = 0; i < vertices->own_count + vertices->copied_count; i++) {
        const unsigned char *vertex = (const unsigned char *)vertices->bytes.ptr + (size_t)i * laid.stride;
        const cog_vec3 own = scene_read_vec3(position, vertex);
        memcpy(&numbers[i * 4], &own, sizeof own);
        numbers[i * 4 + 3] =
            mesh_anim_pack_normal(normal ? scene_read_vec3(normal, vertex + laid.offsets[1]) : (cog_vec3){});
    }
}

// Vertices that have blocks of their own: a mesh's own, or the copies its levels share.
typedef struct vertex_run {
    uint32_t count;
    const uint32_t *sources; // which of the mesh's own each is, NULL for those themselves
} vertex_run;

static inline uint32_t get_source(const vertex_run *run, uint32_t vertex) {
    return run->sources ? run->sources[vertex] : vertex;
}

static uint32_t count_blocks(uint32_t vertex_count) {
    return (vertex_count + 31) / 32;
}

// Fills target's blocks for run, its first record being the record_count'th, and gives how many there are after its
// own.
static uint32_t write_blocks(const cog_morph_target *target, const vertex_run *run, record_scale scale,
                             uint32_t record_count, uint32_t (*blocks)[2]) {
    for (uint32_t first = 0; first < run->count; first += 32) {
        const uint32_t count = run->count - first < 32 ? run->count - first : 32;
        uint32_t moved = 0;
        for (uint32_t i = 0; i < count; i++) {
            const vertex_change read = read_change(target, get_source(run, first + i), scale);
            moved |= (uint32_t)is_any(&read) << i;
        }
        blocks[first / 32][0] = moved;
        blocks[first / 32][1] = record_count;
        record_count += (uint32_t)__builtin_popcount(moved);
    }
    return record_count;
}

// Fills the records that target's blocks for run tell of.
static void write_records(const cog_morph_target *target, const vertex_run *run, record_scale scale,
                          const uint32_t (*blocks)[2], uint32_t (*records)[3]) {
    for (uint32_t block = 0; block < count_blocks(run->count); block++) {
        uint32_t record = blocks[block][1];
        for (uint32_t moved = blocks[block][0]; moved; moved &= moved - 1) {
            const uint32_t vertex = block * 32 + (uint32_t)__builtin_ctz(moved);
            const vertex_change read = read_change(target, get_source(run, vertex), scale);
            write_record(&read, records[record++]);
        }
    }
}

// Measures how far the records of blocks take the first vertex_count vertices, a position's step being step long, into
// target. False where they move none of them.
static bool measure_target(mesh_anim_morph_target *target, uint32_t vertex_count, float step,
                           const uint32_t (*blocks)[2], const uint32_t (*records)[3]) {
    int32_t least[3] = {}, most[3] = {};
    uint32_t farthest = 0; // squared
    bool is_any_moved = false;
    for (uint32_t first = 0; first < vertex_count; first += 32) {
        uint32_t moved = blocks[first / 32][0];
        if (vertex_count - first < 32) moved &= (1u << (vertex_count - first)) - 1;
        const uint32_t(*record)[3] = &records[blocks[first / 32][1]];
        for (const uint32_t(*end)[3] = record + __builtin_popcount(moved); record < end; record++) {
            const int16_t position[3] = {(int16_t)(*record)[0], (int16_t)((*record)[0] >> 16), (int16_t)(*record)[1]};
            uint32_t distance = 0;
            for (int i = 0; i < 3; i++) {
                const int32_t along = position[i];
                least[i] = along < least[i] ? along : least[i];
                most[i] = along > most[i] ? along : most[i];
                distance += (uint32_t)(along * along);
            }
            farthest = distance > farthest ? distance : farthest;
        }
        is_any_moved |= moved != 0;
    }
    target->reach = (cog_box){{(float)least[0] * step, (float)least[1] * step, (float)least[2] * step},
                              {(float)most[0] * step, (float)most[1] * step, (float)most[2] * step}};
    target->distance = sqrtf((float)farthest) * step;
    return is_any_moved;
}

enum { OWN_RUN, COPIED_RUN, RUN_COUNT };

cog_bytes mesh_anim_pack_targets(const mesh_anim_morph_vertices *vertices, const cog_morph_target *targets,
                                 const mesh_anim_largest_change *largest, mesh_anim_packed_targets *packed,
                                 mesh_anim_morph_mesh *const *meshes, uint32_t count) {
    const vertex_run runs[RUN_COUNT] = {{vertices->own_count, nullptr}, {vertices->copied_count, vertices->sources}};
    const uint32_t target_count = meshes[0]->target_count, vertex_count = vertices->own_count + vertices->copied_count;
    float range = 0;
    for (uint32_t i = 0; i < target_count; i++) range = fmaxf(range, largest[i].position);
    // Below that a step would be too small a number, and nobody sees it.
    const record_scale scale = {range > 1e-30f ? 32767 / range : 0, 127 / most_normal};
    uint64_t block_count = 0;
    bool is_moving[COG_MORPH_MAX_TARGETS];
    for (uint32_t i = 0; i < target_count; i++) {
        // Its largest change, rounded as every other is, tells whether it moves any vertex.
        is_moving[i] = round_to_steps(largest[i].position, scale.position) ||
                       round_to_steps(hold_normal(largest[i].normal), scale.normal);
        if (is_moving[i]) block_count += count_blocks(runs[OWN_RUN].count) + count_blocks(runs[COPIED_RUN].count);
    }
    uint64_t size = (uint64_t)vertex_count * 16 + block_count * 8;
    if (size > most_bytes) return (cog_bytes){};

    uint32_t *numbers = core_api->alloc((size_t)size);
    uint32_t(*blocks)[2] = (uint32_t(*)[2])(numbers + (size_t)vertex_count * 4);
    uint32_t first_blocks[RUN_COUNT][COG_MORPH_MAX_TARGETS];
    uint32_t record_count = 0, next_block = 0;
    for (int run = 0; run < RUN_COUNT; run++)
        for (uint32_t i = 0; i < target_count; i++) {
            first_blocks[run][i] = mesh_anim_no_block;
            if (!is_moving[i]) continue;
            const uint32_t before = record_count;
            record_count = write_blocks(&targets[i], &runs[run], scale, record_count, blocks + next_block);
            if (record_count == before) continue; // it moves none of the copies
            first_blocks[run][i] = next_block;
            next_block += count_blocks(runs[run].count);
        }
    const uint32_t first_record = vertex_count * 4 + next_block * 2;
    size = (uint64_t)first_record * 4 + (uint64_t)record_count * 12;
    if (size > most_bytes) {
        core_api->free(numbers);
        return (cog_bytes){};
    }
    numbers = core_api->realloc(numbers, (size_t)size);
    blocks = (uint32_t(*)[2])(numbers + (size_t)vertex_count * 4);
    uint32_t(*records)[3] = (uint32_t(*)[3])(numbers + first_record);
    write_vertices(vertices, numbers);
    for (int run = 0; run < RUN_COUNT; run++)
        for (uint32_t i = 0; i < target_count; i++)
            if (first_blocks[run][i] != mesh_anim_no_block)
                write_records(&targets[i], &runs[run], scale, blocks + first_blocks[run][i], records);

    for (uint32_t m = 0; m < count; m++)
        for (uint32_t i = 0; i < target_count; i++) {
            mesh_anim_morph_target *target = &meshes[m]->targets[i];
            const uint32_t first_block = first_blocks[m ? COPIED_RUN : OWN_RUN][i];
            target->first_block = first_block != mesh_anim_no_block &&
                                          measure_target(target, meshes[m]->vertex_count, range / 32767,
                                                         blocks + first_block, records)
                                      ? first_block
                                      : mesh_anim_no_block;
        }
    packed->vertex_count = vertex_count;
    packed->first_record = first_record;
    packed->range = range;
    return (cog_bytes){numbers, (size_t)size};
}

// ---- what is refused

// Fails the call that the function around it is given by name, silently for NULL.
#define FAIL(...) (call ? core_api->fail_at_call(call, __VA_ARGS__) : (void)0)

// Gives named targets' names, or their numbers, and weights, failing call for a weight that is not finite and for two
// targets of one name.
static bool name_targets(const char *call, const cog_morph_target *targets, uint32_t count,
                         mesh_anim_morph_target *named) {
    for (uint32_t i = 0; i < count; i++) {
        char number[32];
        snprintf(number, sizeof number, "target/%" PRIu32, i);
        // Kept strings are one pointer where they are equal.
        named[i] = (mesh_anim_morph_target){.name = core_api->string_keep(targets[i].name ? targets[i].name : number),
                                            .default_weight = targets[i].weight};
        if (!isfinite(named[i].default_weight)) {
            FAIL("target \"%s\": its weight is not a finite number", named[i].name);
            return false;
        }
        for (uint32_t before = 0; before < i; before++) {
            if (named[before].name != named[i].name) continue;
            FAIL("two targets are named \"%s\", targets[%" PRIu32 "] and [%" PRIu32 "]", named[i].name, before, i);
            return false;
        }
    }
    return true;
}

// Whether changes, the target's what, are none or a cog_vec3 of finite numbers for each of vertex_count vertices, with
// their largest in *largest, failing call if not.
static bool check_changes(const char *call, cog_bytes changes, const char *target, const char *what,
                          uint32_t vertex_count, float *largest) {
    if (changes.size && !changes.ptr) {
        FAIL("target \"%s\": %s.ptr is NULL", target, what);
        return false;
    }
    if (changes.size && changes.size != (uint64_t)vertex_count * sizeof(cog_vec3)) {
        FAIL("target \"%s\": %s.size is %zu, not a cog_vec3 for each of the mesh's %" PRIu32 " vertices", target, what,
             changes.size, vertex_count);
        return false;
    }
    *largest = mesh_anim_find_largest(changes);
    if (isfinite(*largest)) return true;
    FAIL("target \"%s\": %s has a number that is not finite", target, what);
    return false;
}

// Names targets of vertices' into named and finds the largest change of each, failing call for any that is refused.
static bool check_targets(const char *call, const mesh_anim_morph_vertices *vertices, const cog_morph_target *targets,
                          uint32_t count, mesh_anim_morph_target *named, mesh_anim_largest_change *largest) {
    if (!targets) {
        FAIL("targets is NULL");
        return false;
    }
    if (count > COG_MORPH_MAX_TARGETS) {
        FAIL("%" PRIu32 " targets, more than the %d a mesh may have", count, COG_MORPH_MAX_TARGETS);
        return false;
    }
    if (vertices->own_count > mesh_anim_most_morph_vertices) {
        FAIL("%" PRIu32 " vertices, more than the %" PRIu32 " a mesh with targets may have", vertices->own_count,
             mesh_anim_most_morph_vertices);
        return false;
    }
    if (!name_targets(call, targets, count, named)) return false;
    const scene_vertex_format *normal = scene_get_vertex_format(vertices->layout->formats[1]);
    const bool has_normals = normal && scene_is_read_as_floats(normal);
    for (uint32_t i = 0; i < count; i++) {
        if (targets[i].normals.size && !has_normals) {
            FAIL("target \"%s\" has normals, and the mesh has none", named[i].name);
            return false;
        }
        if (!check_changes(call, targets[i].positions, named[i].name, "positions", vertices->own_count,
                           &largest[i].position) ||
            !check_changes(call, targets[i].normals, named[i].name, "normals", vertices->own_count,
                           &largest[i].normal))
            return false;
    }
    return true;
}

// ---- what a mesh has

static mesh_anim_morph_hooks hooks; // all NULL without the builtin

void mesh_anim_fill_morph_hooks(mesh_anim_morph_hooks filled) {
    hooks = filled;
}

bool mesh_anim_is_moving_vertices(void) {
    return hooks.embed_dispatch;
}

static uint32_t change_count; // atomic

void mesh_anim_tell_morph_mesh_changed(void) {
    __atomic_add_fetch(&change_count, 1, __ATOMIC_RELEASE);
}

uint32_t mesh_anim_count_morph_mesh_changes(void) {
    return __atomic_load_n(&change_count, __ATOMIC_ACQUIRE);
}

// cog_mesh_extra's release.
static void release_morphs(void *data) {
    mesh_anim_morph_mesh *morphs = data;
    hooks.drop_boxes(morphs);
    mesh_anim_tell_morph_mesh_changed();
    if (!--morphs->packed->user_count) {
        gfx_api->buffer_destroy(morphs->packed->buffer);
        core_api->free(morphs->packed);
    }
    core_api->free(morphs);
}

const mesh_anim_morph_mesh *mesh_anim_read_morph_mesh(cog_mesh mesh) {
    const cog_mesh_extra *extra = scene_api->mesh_get_extra(mesh);
    return extra && extra->release == release_morphs ? extra->data : nullptr;
}

static int compare_names(const void *a, const void *b) {
    return strcmp(((const mesh_anim_named_target *)a)->name, ((const mesh_anim_named_target *)b)->name);
}

bool mesh_anim_make_morph_extras(const char *call, const mesh_anim_morph_vertices *vertices,
                                 const cog_morph_target *targets, uint32_t target_count,
                                 const uint32_t *vertex_counts, uint32_t count, cog_mesh_extra *extras) {
    mesh_anim_morph_target named[COG_MORPH_MAX_TARGETS];
    mesh_anim_largest_change largest[COG_MORPH_MAX_TARGETS];
    if (!check_targets(call, vertices, targets, target_count, named, largest)) return false;
    mesh_anim_packed_targets *packed = core_api->alloc(sizeof *packed + target_count * sizeof *packed->names);
    packed->user_count = count;
    for (uint32_t i = 0; i < target_count; i++) packed->names[i] = (mesh_anim_named_target){named[i].name, i};
    qsort(packed->names, target_count, sizeof *packed->names, compare_names);

    cog_arena *arena = core_api->get_thread_arena();
    const size_t start = core_api->arena_mark(arena);
    mesh_anim_morph_mesh **meshes = COG_ARENA_ALLOC_ARRAY(arena, mesh_anim_morph_mesh *, count);
    for (uint32_t i = 0; i < count; i++) {
        mesh_anim_morph_mesh *morphs = core_api->alloc(sizeof *morphs + target_count * sizeof *named);
        *morphs = (mesh_anim_morph_mesh){packed, i ? vertices->own_count : 0, vertex_counts[i], target_count,
                                         packed->names};
        memcpy(morphs->targets, named, target_count * sizeof *named);
        meshes[i] = morphs;
        extras[i] = (cog_mesh_extra){.flag = "HAS_MORPH_TARGETS", .data = morphs, .release = release_morphs};
    }
    const cog_bytes bytes = mesh_anim_pack_targets(vertices, targets, largest, packed, meshes, count);
    if (bytes.size) {
        hooks.embed_dispatch();
        packed->buffer = gfx_api->buffer_create_part(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, bytes);
        core_api->free((void *)bytes.ptr);
    } else {
        FAIL("the targets take over 128 MiB together");
        for (uint32_t i = 0; i < count; i++) core_api->free(meshes[i]);
        core_api->free(packed);
    }
    core_api->arena_reset_to(arena, start);
    return bytes.size;
}
