// The entity rows of the mirror (api.md, scene; architecture.md, Scene, Clips and Instancing): an entity's layers,
// what it plays and its clip, merged into one row, cog_scene_entity, which each scene update derives and the mirror
// copies straight, as it copies every column.
//
// Each entity carrying cog_transform and cog_mesh, so cog_world_transform once the update derives it, has
// cog_scene_entity. An update first gives it to the entities that lack it and takes it from those that no longer
// qualify, through scene's buffer, applied at once, before world transforms are derived, so the rows those move are
// stamped before the derivation's queries look and no later update sees them as changed. After the animations are
// packed it walks every chunk carrying it, and derives the rows of those whose cog_scene_entity, cog_visibility or
// cog_clip were stamped since its last walk, and of those playing animations, whose offsets in the update's animation
// data move as what plays changes. It writes a chunk's rows and stamps them only where they differ from what the chunk
// holds, so a still entity's row is stamped once and uploaded once.

#include "ecs/ecs.h"
#include "scene/scene.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

static const char call[] = "cog_scene_update";

// The queries a scene keeps: what lacks or keeps its row wrongly, and every row.
typedef enum query_kind {
    UNDERIVED, // cog_transform and cog_mesh without cog_scene_entity
    UNMESHED,  // cog_scene_entity without cog_mesh
    UNPLACED,  // cog_scene_entity without cog_transform
    ROWS,      // cog_scene_entity, with cog_visibility, cog_clip and cog_animation_state where there are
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

scene_entities *scene_entities_make(cog_world world) {
    const cog_term terms[QUERY_COUNT][4] = {
        [UNDERIVED] = {{scene_components.transform, COG_TERM_READONLY},
                       {scene_components.mesh, COG_TERM_READONLY},
                       {scene_components.entity, COG_TERM_WITHOUT}},
        [UNMESHED] = {{scene_components.entity, COG_TERM_READONLY}, {scene_components.mesh, COG_TERM_WITHOUT}},
        [UNPLACED] = {{scene_components.entity, COG_TERM_READONLY}, {scene_components.transform, COG_TERM_WITHOUT}},
        [ROWS] = {[ROW] = {scene_components.entity, COG_TERM_READONLY},
                  [VISIBILITY] = {scene_components.visibility, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                  [CLIP] = {scene_components.clip, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                  [ANIMATION] = {scene_components.animation_state, COG_TERM_READONLY | COG_TERM_OPTIONAL}},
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
    core_api->free(e->add.items);
    core_api->free(e->drop.items);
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
        memcpy(list->items + list->count, ecs_chunk_ids(chunks[i].base), chunks[i].count * sizeof *list->items);
        list->count += chunks[i].count;
    }
}

// Stamps cog_scene_entity's column of chunk, of table, with version.
static void stamp(const ecs_table *table, ecs_chunk *chunk, uint64_t version) {
    uint32_t column = 0;
    while (table->components[column] != scene_components.entity) column++;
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
    if (!playing && scene_stamped(table, block, scene_components.entity) <= e->walked &&
        scene_stamped(table, block, scene_components.visibility) <= e->walked &&
        scene_stamped(table, block, scene_components.clip) <= e->walked)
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
    if (e->add.count) ecs_api->command_buffer_add(buffer, e->add.items, e->add.count, scene_components.entity, nullptr);
    if (e->drop.count) ecs_api->command_buffer_remove(buffer, e->drop.items, e->drop.count, scene_components.entity);
    if (e->add.count || e->drop.count) ecs_command_buffer_apply(buffer, call);
}

void scene_entities_update(scene_entities *e, const scene_animation_data *data) {
    ecs_world *world = ecs_world_use(e->world, call);
    if (!world) return;
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(e->queries[ROWS], &count);
    uint64_t version = ++world->version;
    cog_arena *arena = core_api->get_thread_arena();
    for (uint32_t i = 0; i < count; i++) {
        size_t mark = core_api->arena_mark(arena);
        derive_chunk(e, world, &chunks[i], data, version, arena);
        core_api->arena_reset_to(arena, mark);
    }
    e->walked = world->version;
}

bool scene_clipped_away(const scene_gpu_entity *row, cog_box box) {
    const float *clip = row->clip;
    return clip[2] <= clip[0] || clip[3] <= clip[1] || box.max.x < clip[0] || box.min.x > clip[2] ||
           box.max.y < clip[1] || box.min.y > clip[3];
}
