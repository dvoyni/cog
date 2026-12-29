// The entity rows of the mirror (api.md, scene; architecture.md, Scene, Clips and Instancing): an entity's layers,
// what it plays, its clip and its tint, merged into one row, cog_scene_entity, which each scene update derives
// and the mirror copies straight, as it copies every column.
//
// Each entity carrying cog_transform and cog_mesh, or cog_local_bounds in its place, so cog_world_transform once the
// update derives it, has cog_scene_entity. An update first takes it from those that no longer qualify, through scene's
// buffer, applied at once, and gives it to those that lack it with all else scene adds to them (scene_derived_give),
// before the tree is settled and world transforms are derived, so the rows those move are stamped before their queries
// look and no later update sees them as changed. After the animations are packed it walks every chunk carrying it, and
// derives the rows of those whose cog_scene_entity, cog_visibility, cog_clip or cog_tint were stamped since its last
// walk, and of those playing animations, whose offsets in the update's animation data move as what plays changes. It
// writes a chunk's rows and stamps them only where they differ from what the chunk holds, so a still entity's row is
// stamped once and uploaded once.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

static const char call[] = "scene_api->update";

// The queries a scene keeps: what keeps its row wrongly, and every row.
typedef enum query_kind {
    UNMESHED, // cog_scene_entity without cog_mesh or cog_local_bounds
    UNPLACED, // cog_scene_entity without cog_transform
    ROWS,     // cog_scene_entity, with cog_visibility, cog_clip, cog_animation_state and cog_tint where there are
    QUERY_COUNT,
} query_kind;

// The terms of ROWS, which its chunks give columns in.
enum { ROW, VISIBILITY, CLIP, ANIMATION, TINT, ROWS_TERM_COUNT };

typedef struct entities {
    cog_entity *items;
    uint32_t count, capacity;
} entities;

struct scene_entities {
    cog_world world;
    cog_query queries[QUERY_COUNT];
    uint64_t walked; // the world's version after the last walk
    entities stripped;
};

scene_entities *scene_entities_make(cog_world world) {
    const cog_term terms[QUERY_COUNT][ROWS_TERM_COUNT] = {
        [UNMESHED] = {{scene_components.entity, COG_TERM_READONLY},
                      {scene_components.mesh, COG_TERM_WITHOUT},
                      {scene_components.local_bounds, COG_TERM_WITHOUT}},
        [UNPLACED] = {{scene_components.entity, COG_TERM_READONLY}, {scene_components.transform, COG_TERM_WITHOUT}},
        [ROWS] = {[ROW] = {scene_components.entity, COG_TERM_READONLY},
                  [VISIBILITY] = {scene_components.visibility, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                  [CLIP] = {scene_components.clip, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                  [ANIMATION] = {scene_components.animation_state, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                  [TINT] = {scene_components.tint, COG_TERM_READONLY | COG_TERM_OPTIONAL}},
    };

    scene_entities *e = core_api->alloc_zero(sizeof *e);
    e->world = world;
    for (query_kind kind = 0; kind < QUERY_COUNT; kind++) {
        uint32_t count = 0;
        while (count < sizeof terms[kind] / sizeof *terms[kind] && terms[kind][count].component) count++;
        e->queries[kind] = ecs_api->query_create(world, terms[kind], count);
    }
    return e;
}

void scene_entities_free(scene_entities *e) {
    for (query_kind kind = 0; kind < QUERY_COUNT; kind++) scene_query_destroy(e->world, e->queries[kind]);
    core_api->free(e->stripped.items);
    core_api->free(e);
}

// Every entity query hands out, into list.
static void collect(cog_query query, entities *list) {
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    for (uint32_t i = 0; i < count; i++) {
        if (list->count + chunks[i].count > list->capacity) {
            while (list->count + chunks[i].count > list->capacity)
                list->capacity = list->capacity ? list->capacity * 2 : 64;
            list->items = core_api->realloc(list->items, list->capacity * sizeof *list->items);
        }
        memcpy(list->items + list->count, cog_chunk_ids(&chunks[i]), chunks[i].count * sizeof *list->items);
        list->count += chunks[i].count;
    }
}

// The half float nearest value, from 0 to 1: value moved to a half's exponents, then its bits rounded to a half's.
static uint16_t make_half(float value) {
    float moved = value * 0x1p-112f;
    uint32_t bits;
    memcpy(&bits, &moved, sizeof bits);
    return (uint16_t)((bits + 0x1000) >> 13);
}

// The row of an entity of visibility, clip, playing and tint, each NULL for none.
static scene_gpu_entity row_of(const cog_visibility *visibility, const cog_clip *clip,
                               const cog_animation_state *playing, const cog_tint *tint,
                               const scene_animation_data *data) {
    constexpr uint16_t one = 0x3c00; // 1, as a half float
    scene_gpu_entity row = {.clip = scene_unclipped, .layers = visibility ? visibility->layers : 1,
                            .tint = {one, one, one, one}};
    if (clip) {
        cog_rect r = clip->rect;
        memcpy(row.clip, (float[]){r.x, r.y, r.x + r.w, r.y + r.h}, sizeof row.clip);
    }
    if (playing) row.animations = scene_animations_of(playing, data, call);
    if (tint) {
        cog_color c = tint->color;
        memcpy(row.tint, (uint16_t[]){make_half(scene_linear(c.r)), make_half(scene_linear(c.g)),
                                      make_half(scene_linear(c.b)), make_half(c.a / 255.0f)}, sizeof row.tint);
    }
    return row;
}

// Derives chunk's rows, where a column they come from was stamped since the last walk or they play animations,
// writing and stamping them where they differ.
static void derive_chunk(scene_entities *e, const cog_world_head *world, const cog_chunk *chunk,
                         const scene_animation_data *data, uint64_t version, cog_arena *arena) {
    cog_chunk_head *block = chunk->base;
    const cog_table *table = cog_world_record(world, cog_chunk_ids(chunk)[0])->table;
    const cog_visibility *visibilities = cog_chunk_column(chunk, VISIBILITY);
    const cog_clip *clips = cog_chunk_column(chunk, CLIP);
    const cog_animation_state *playing = cog_chunk_column(chunk, ANIMATION);
    const cog_tint *tints = cog_chunk_column(chunk, TINT);
    if (!playing && cog_chunk_version(table, block, scene_components.entity) <= e->walked &&
        cog_chunk_version(table, block, scene_components.visibility) <= e->walked &&
        cog_chunk_version(table, block, scene_components.clip) <= e->walked &&
        cog_chunk_version(table, block, scene_components.tint) <= e->walked)
        return;
    scene_gpu_entity *rows = COG_ARENA_ALLOC_ARRAY(arena, scene_gpu_entity, chunk->count);
    for (uint32_t i = 0; i < chunk->count; i++)
        rows[i] = row_of(visibilities ? &visibilities[i] : nullptr, clips ? &clips[i] : nullptr,
                         playing ? &playing[i] : nullptr, tints ? &tints[i] : nullptr, data);
    // Read-only to the query, so its own write stamps nothing but the stamp below.
    scene_gpu_entity *held = (scene_gpu_entity *)cog_chunk_column(chunk, ROW);
    if (!memcmp(held, rows, chunk->count * sizeof *rows)) return;
    memcpy(held, rows, chunk->count * sizeof *rows);
    cog_chunk_stamp(table, block, scene_components.entity, version);
}

void scene_entities_strip(scene_entities *e, cog_command_buffer buffer) {
    if (!ecs_api->world_head(e->world, call)) return;
    e->stripped.count = 0;
    collect(e->queries[UNMESHED], &e->stripped);
    collect(e->queries[UNPLACED], &e->stripped);
    if (!e->stripped.count) return;
    ecs_api->command_buffer_remove(buffer, e->stripped.items, e->stripped.count, scene_components.entity);
    ecs_api->command_buffer_apply(buffer, call);
}

void scene_entities_update(scene_entities *e, const scene_animation_data *data) {
    const cog_world_head *world = ecs_api->world_head(e->world, call);
    if (!world) return;
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(e->queries[ROWS], &count);
    uint64_t version = ecs_api->world_take_version(e->world);
    cog_arena *arena = core_api->get_thread_arena();
    for (uint32_t i = 0; i < count; i++) {
        size_t mark = core_api->arena_mark(arena);
        derive_chunk(e, world, &chunks[i], data, version, arena);
        core_api->arena_reset_to(arena, mark);
    }
    e->walked = cog_world_version(world);
}

bool scene_clipped_away(const scene_gpu_entity *row, cog_box box) {
    const float *clip = row->clip;
    return clip[2] <= clip[0] || clip[3] <= clip[1] || box.max.x < clip[0] || box.min.x > clip[2] ||
           box.max.y < clip[1] || box.min.y > clip[3];
}
