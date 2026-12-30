// The form of morph targets (architecture.md, Morph targets, The form of a target): for each target only the vertices
// it moves, a bit for each and a record of 12 bytes, and the mesh's own vertices in one format, all in the one buffer
// that mesh_anim_morph_mesh describes.
//
// What is given is read where it is and never copied: once for the largest change of each target, by the call, which
// tells the mesh's range and which targets move any vertex, once for which vertices they move, by which the buffer's
// size is known, and then only there, for the records.

#include "mesh_anim/builtin/mesh_anim.h"
#include "scene/vertex_format.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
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

// The mesh's own vertices, 4 numbers each.
static void write_vertices(const cog_mesh_layout *layout, cog_bytes vertices, uint32_t vertex_count,
                           uint32_t *numbers) {
    const scene_vertex_layout laid = scene_lay_out_vertex(layout);
    const scene_vertex_format *position = scene_get_vertex_format(layout->formats[0]);
    const scene_vertex_format *normal = scene_get_vertex_format(layout->formats[1]);
    if (normal && !scene_is_read_as_floats(normal)) normal = nullptr;
    for (uint32_t i = 0; i < vertex_count; i++) {
        const unsigned char *vertex = (const unsigned char *)vertices.ptr + (size_t)i * laid.stride;
        const cog_vec3 own = scene_read_vec3(position, vertex);
        memcpy(&numbers[i * 4], &own, sizeof own);
        numbers[i * 4 + 3] =
            mesh_anim_pack_normal(normal ? scene_read_vec3(normal, vertex + laid.offsets[1]) : (cog_vec3){});
    }
}

// Fills target's blocks for vertex_count vertices, its first record being the record_count'th, and gives how many there
// are after its own.
static uint32_t write_blocks(const cog_morph_target *target, uint32_t vertex_count, record_scale scale,
                             uint32_t record_count, uint32_t (*blocks)[2]) {
    for (uint32_t first = 0; first < vertex_count; first += 32) {
        const uint32_t count = vertex_count - first < 32 ? vertex_count - first : 32;
        uint32_t moved = 0;
        for (uint32_t i = 0; i < count; i++) {
            const vertex_change read = read_change(target, first + i, scale);
            moved |= (uint32_t)is_any(&read) << i;
        }
        blocks[first / 32][0] = moved;
        blocks[first / 32][1] = record_count;
        record_count += (uint32_t)__builtin_popcount(moved);
    }
    return record_count;
}

// Fills the records that target's blocks tell of, and how far they take a vertex, a position's step being step long.
static void write_records(const cog_morph_target *target, record_scale scale, float step, uint32_t block_count,
                          const uint32_t (*blocks)[2], uint32_t (*records)[3], mesh_anim_morph_target *kept) {
    int32_t least[3] = {}, most[3] = {};
    uint32_t farthest = 0; // squared
    for (uint32_t block = 0; block < block_count; block++) {
        uint32_t record = blocks[block][1];
        for (uint32_t moved = blocks[block][0]; moved; moved &= moved - 1) {
            const vertex_change read = read_change(target, block * 32 + (uint32_t)__builtin_ctz(moved), scale);
            write_record(&read, records[record++]);
            uint32_t distance = 0;
            for (int i = 0; i < 3; i++) {
                const int32_t along = read.position[i];
                least[i] = along < least[i] ? along : least[i];
                most[i] = along > most[i] ? along : most[i];
                distance += (uint32_t)(along * along);
            }
            farthest = distance > farthest ? distance : farthest;
        }
    }
    kept->reach = (cog_box){{(float)least[0] * step, (float)least[1] * step, (float)least[2] * step},
                            {(float)most[0] * step, (float)most[1] * step, (float)most[2] * step}};
    kept->distance = sqrtf((float)farthest) * step;
}

cog_bytes mesh_anim_pack_targets(const cog_mesh_layout *layout, cog_bytes vertices, const cog_morph_target *targets,
                                 const mesh_anim_largest_change *largest, mesh_anim_morph_mesh *morphs) {
    const uint32_t vertex_count = morphs->vertex_count, target_count = morphs->target_count;
    const uint32_t target_blocks = (vertex_count + 31) / 32; // of one target
    float range = 0;
    for (uint32_t i = 0; i < target_count; i++) range = fmaxf(range, largest[i].position);
    // Below that a step would be too small a number, and nobody sees it.
    const record_scale scale = {range > 1e-30f ? 32767 / range : 0, 127 / most_normal};
    uint32_t block_count = 0;
    for (uint32_t i = 0; i < target_count; i++) {
        // Its largest change, rounded as every other is, tells whether it moves any vertex.
        const bool is_moving = round_to_steps(largest[i].position, scale.position) ||
                               round_to_steps(hold_normal(largest[i].normal), scale.normal);
        morphs->targets[i].first_block = is_moving ? block_count : mesh_anim_no_block;
        morphs->targets[i].reach = (cog_box){};
        morphs->targets[i].distance = 0;
        if (is_moving) block_count += target_blocks;
    }
    uint64_t size = (uint64_t)vertex_count * 16 + (uint64_t)block_count * 8;
    if (size > most_bytes) return (cog_bytes){};

    uint32_t *numbers = core_api->alloc((size_t)size);
    uint32_t(*blocks)[2] = (uint32_t(*)[2])(numbers + (size_t)vertex_count * 4);
    uint32_t record_count = 0;
    for (uint32_t i = 0; i < target_count; i++)
        if (morphs->targets[i].first_block != mesh_anim_no_block)
            record_count = write_blocks(&targets[i], vertex_count, scale, record_count,
                                        blocks + morphs->targets[i].first_block);
    const uint32_t first_record = (uint32_t)(size / 4);
    size += (uint64_t)record_count * 12;
    if (size > most_bytes) {
        core_api->free(numbers);
        return (cog_bytes){};
    }
    numbers = core_api->realloc(numbers, (size_t)size);
    blocks = (uint32_t(*)[2])(numbers + (size_t)vertex_count * 4);
    write_vertices(layout, vertices, vertex_count, numbers);
    for (uint32_t i = 0; i < target_count; i++)
        if (morphs->targets[i].first_block != mesh_anim_no_block)
            write_records(&targets[i], scale, range / 32767, target_blocks, blocks + morphs->targets[i].first_block,
                          (uint32_t(*)[3])(numbers + first_record), &morphs->targets[i]);
    morphs->range = range;
    morphs->first_record = first_record;
    return (cog_bytes){numbers, (size_t)size};
}
