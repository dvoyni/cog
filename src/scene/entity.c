// The entity rows of the mirror (api.md, scene; architecture.md, Scene, Clips and Instancing): an entity's layers,
// what it plays and its clip, merged into one row, SCENE_ENTITY, which each scene update derives and the mirror copies
// straight, as it copies every column.
//
// Each entity carrying cog_transform and COG_MESH, so cog_world_transform once the update derives it, has SCENE_ENTITY.
// An update first gives it to the entities that lack it and takes it from those that no longer qualify, through scene's
// buffer, applied at once, before world transforms are derived, so the rows those move are stamped before the
// derivation's queries look and no later update sees them as changed. After the animations are packed it walks every
// chunk carrying it, and derives the rows of those
// whose SCENE_ENTITY, cog_visibility or cog_clip were stamped since its last walk, and of those playing animations,
// whose offsets in the update's animation data move as what plays changes. It writes a chunk's rows and stamps them
// only where they differ from what the chunk holds, so a still entity's row is stamped once and uploaded once.

#include "core/core.h"
#include "ecs/ecs.h"
#include "scene/scene.h"
#include "cog.h"

#include <string.h>

static const char call[] = "cog_scene_update";

// The queries a scene keeps: what lacks or keeps its row wrongly, and every row.
typedef enum query_kind {
    UNDERIVED, // cog_transform and COG_MESH without SCENE_ENTITY
    UNMESHED,  // SCENE_ENTITY without COG_MESH
    UNPLACED,  // SCENE_ENTITY without cog_transform
    ROWS,      // SCENE_ENTITY, with cog_visibility, cog_clip and cog_animation_state where there are
    QUERY_COUNT,
} query_kind;

// The terms of ROWS, which its chunks give columns in.
enum { ROW, VISIBILITY, CLIP, ANIMATION };

typedef struct entities {
    cog_entity *items;
    uint32_t count, capacity;
} entities;

struct scene_entities {
    cog_world world;
    cog_query queries[QUERY_COUNT];
    uint64_t walked; // the world's version after the last walk
    entities add, drop;
};

static const cog_term terms[QUERY_COUNT][4] = {
    [UNDERIVED] = {{COG_TRANSFORM, COG_TERM_READONLY},
                   {COG_MESH, COG_TERM_READONLY},
                   {SCENE_ENTITY, COG_TERM_WITHOUT}},
    [UNMESHED] = {{SCENE_ENTITY, COG_TERM_READONLY}, {COG_MESH, COG_TERM_WITHOUT}},
    [UNPLACED] = {{SCENE_ENTITY, COG_TERM_READONLY}, {COG_TRANSFORM, COG_TERM_WITHOUT}},
    [ROWS] = {[ROW] = {SCENE_ENTITY, COG_TERM_READONLY},
              [VISIBILITY] = {COG_VISIBILITY, COG_TERM_READONLY | COG_TERM_OPTIONAL},
              [CLIP] = {COG_CLIP, COG_TERM_READONLY | COG_TERM_OPTIONAL},
              [ANIMATION] = {COG_ANIMATION_STATE, COG_TERM_READONLY | COG_TERM_OPTIONAL}},
};

scene_entities *scene_entities_make(cog_world world) {
    scene_entities *e = cog_alloc_zero(sizeof *e);
    e->world = world;
    for (query_kind kind = 0; kind < QUERY_COUNT; kind++) {
        uint32_t count = 0;
        while (count < sizeof terms[kind] / sizeof *terms[kind] && terms[kind][count].component) count++;
        e->queries[kind] = cog_query_create(world, terms[kind], count);
    }
    return e;
}

void scene_entities_free(scene_entities *e) {
    for (query_kind kind = 0; kind < QUERY_COUNT; kind++) scene_query_destroy(e->world, e->queries[kind]);
    cog_free(e->add.items);
    cog_free(e->drop.items);
    cog_free(e);
}

// Every entity query hands out, into list.
static void collect(cog_query query, entities *list) {
    uint32_t count;
    const cog_chunk *chunks = cog_query_chunks(query, &count);
    for (uint32_t i = 0; i < count; i++) {
        if (list->count + chunks[i].count > list->capacity) {
            while (list->count + chunks[i].count > list->capacity)
                list->capacity = list->capacity ? list->capacity * 2 : 64;
            list->items = cog_realloc(list->items, list->capacity * sizeof *list->items);
        }
        memcpy(list->items + list->count, ecs_chunk_ids(chunks[i].base), chunks[i].count * sizeof *list->items);
        list->count += chunks[i].count;
    }
}

// Stamps SCENE_ENTITY's column of chunk, of table, with version.
static void stamp(const ecs_table *table, ecs_chunk *chunk, uint64_t version) {
    uint32_t column = 0;
    while (table->components[column] != SCENE_ENTITY) column++;
    if (chunk->versions[column] < version) chunk->versions[column] = version;
}

// The row of an entity of visibility, clip and playing, each NULL for none.
static scene_gpu_entity row_of(const cog_visibility *visibility, const cog_clip *clip,
                               const cog_animation_state *playing, const scene_animation_data *data) {
    scene_gpu_entity row = {.clip = scene_unclipped, .layers = visibility ? visibility->layers : 1};
    if (clip) {
        cog_rect r = clip->rect;
        memcpy(row.clip, (float[]){r.x, r.y, r.x + r.w, r.y + r.h}, sizeof row.clip);
    }
    if (playing) row.animations = scene_animations_of(playing, data, call);
    return row;
}

// Derives chunk's rows, where a column they come from was stamped since the last walk or they play animations,
// writing and stamping them where they differ.
static void derive_chunk(scene_entities *e, ecs_world *world, const cog_chunk *chunk,
                         const scene_animation_data *data, uint64_t version, cog_arena *arena) {
    ecs_chunk *block = chunk->base;
    const ecs_table *table = ecs_entity_record(world, ecs_chunk_ids(block)[0])->table;
    const cog_visibility *visibilities = cog_chunk_column(chunk, VISIBILITY);
    const cog_clip *clips = cog_chunk_column(chunk, CLIP);
    const cog_animation_state *playing = cog_chunk_column(chunk, ANIMATION);
    if (!playing && scene_stamped(table, block, SCENE_ENTITY) <= e->walked &&
        scene_stamped(table, block, COG_VISIBILITY) <= e->walked && scene_stamped(table, block, COG_CLIP) <= e->walked)
        return;
    scene_gpu_entity *rows = COG_ARENA_ALLOC_ARRAY(arena, scene_gpu_entity, chunk->count);
    for (uint32_t i = 0; i < chunk->count; i++)
        rows[i] = row_of(visibilities ? &visibilities[i] : nullptr, clips ? &clips[i] : nullptr,
                         playing ? &playing[i] : nullptr, data);
    // Read-only to the query, so its own write stamps nothing but the stamp below.
    scene_gpu_entity *held = (scene_gpu_entity *)cog_chunk_column(chunk, ROW);
    if (!memcmp(held, rows, chunk->count * sizeof *rows)) return;
    memcpy(held, rows, chunk->count * sizeof *rows);
    stamp(table, block, version);
}

void scene_entities_place(scene_entities *e, cog_command_buffer buffer) {
    if (!ecs_world_use(e->world, call)) return;
    e->add.count = e->drop.count = 0;
    collect(e->queries[UNDERIVED], &e->add);
    collect(e->queries[UNMESHED], &e->drop);
    collect(e->queries[UNPLACED], &e->drop);
    if (e->add.count) cog_command_buffer_add(buffer, e->add.items, e->add.count, SCENE_ENTITY, nullptr);
    if (e->drop.count) cog_command_buffer_remove(buffer, e->drop.items, e->drop.count, SCENE_ENTITY);
    if (e->add.count || e->drop.count) ecs_command_buffer_apply(buffer, call);
}

void scene_entities_update(scene_entities *e, const scene_animation_data *data) {
    ecs_world *world = ecs_world_use(e->world, call);
    if (!world) return;
    uint32_t count;
    const cog_chunk *chunks = cog_query_chunks(e->queries[ROWS], &count);
    uint64_t version = ++world->version;
    cog_arena *arena = cog_get_thread_arena();
    for (uint32_t i = 0; i < count; i++) {
        size_t mark = cog_arena_mark(arena);
        derive_chunk(e, world, &chunks[i], data, version, arena);
        cog_arena_reset_to(arena, mark);
    }
    e->walked = world->version;
}

bool scene_clipped_away(const scene_gpu_entity *row, cog_box box) {
    const float *clip = row->clip;
    return clip[2] <= clip[0] || clip[3] <= clip[1] || box.max.x < clip[0] || box.min.x > clip[2] ||
           box.max.y < clip[1] || box.min.y > clip[3];
}
