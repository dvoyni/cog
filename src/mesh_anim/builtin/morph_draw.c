// Meshes drawn in the shape their morph targets give them (architecture.md, Morph targets, How the vertices are moved).
// At each COG_SCENE_DRAW_HOOK, so for each view once it has chosen what it shows, every mesh with a weight that is not
// 0 and no moved vertices yet is given room for them in scene's buffer; and at COG_SCENE_MOVE_VERTICES_HOOK, once all
// have asked, a dispatch for each different mesh writes them there.
//
// What a frame moves of a scene's is kept until its next frame, in the numbers the dispatches read, its jobs, since a
// view whose buffer is a new one has all of it dispatched again. The jobs of the views are one after another in one
// buffer, so what a view adds goes up beside what the dispatches before it read.

#include "ecs/api.h"
#include "gfx/api.h"
#include "mesh_anim/builtin/mesh_anim.h"
#include "platform/api.h"
#include "scene/api.h"
#include "cog.h"
#include "core/api.h"

#include <stdlib.h>
#include <string.h>

constexpr uint32_t vertices_a_group = 64, most_groups = 65535, numbers_an_entity = 4;
static_assert(mesh_anim_most_morph_vertices == vertices_a_group * most_groups);

// ---- what a frame moves of a scene's

typedef struct morph_dispatch {
    const mesh_anim_morph_mesh *morphs;
    uint32_t first_entity, entity_count; // the first's place among the jobs
} morph_dispatch;

typedef struct moved_scene {
    cog_scene scene;
    uint64_t frame; // the one all of this is of; another scene takes its place in a later one
    morph_dispatch *dispatches;
    uint32_t dispatch_count, dispatch_capacity, done_count;
    uint32_t *jobs; // as the shader has them
    uint32_t job_count, job_capacity;
    cog_gfx_buffer buffer; // with the first uploaded_count of them
    uint32_t buffer_capacity, uploaded_count;
    uint64_t losses;
    bool *is_worked_out; // by an entity's index, whether a view has had its weights worked out, whatever they came to
    uint32_t index_count, index_capacity;
} moved_scene;

static struct {
    moved_scene *items;
    uint32_t count, capacity;
} moved_scenes;

// items, of size bytes each, with room for count of them.
static void *make_room(void *items, uint32_t *capacity, uint32_t count, size_t size) {
    if (count <= *capacity) return items;
    *capacity = count > *capacity * 2 ? count : *capacity * 2;
    return core_api->realloc(items, *capacity * size);
}

// scene's in this frame, or NULL while nothing of it was moved.
static moved_scene *find_moved_scene(cog_scene scene) {
    const uint64_t frame = platform_api->loop_frames();
    for (uint32_t i = 0; i < moved_scenes.count; i++)
        if (moved_scenes.items[i].scene.id == scene.id && moved_scenes.items[i].frame == frame)
            return &moved_scenes.items[i];
    return nullptr;
}

// The same, begun where there is none, in the place of one of an earlier frame.
static moved_scene *begin_moved_scene(cog_scene scene) {
    moved_scene *moved = find_moved_scene(scene);
    if (moved) return moved;
    const uint64_t frame = platform_api->loop_frames();
    uint32_t place = 0;
    while (place < moved_scenes.count && moved_scenes.items[place].frame == frame) place++;
    if (place == moved_scenes.count) {
        moved_scenes.items =
            make_room(moved_scenes.items, &moved_scenes.capacity, place + 1, sizeof *moved_scenes.items);
        moved_scenes.items[moved_scenes.count++] = (moved_scene){};
    }
    moved = &moved_scenes.items[place];
    moved->scene = scene;
    moved->frame = frame;
    moved->dispatch_count = moved->done_count = moved->job_count = moved->uploaded_count = 0;
    moved->index_count = 0;
    if (gfx_api->lost_since(&moved->losses)) moved->buffer_capacity = 0;
    return moved;
}

// ---- what a view adds

// A weight that is on, as the jobs have it.
typedef struct shown_weight {
    uint32_t first_block; // its target's
    float weight;
} shown_weight;

// An entity whose mesh has targets and whose weights no view before had worked out.
typedef struct morphed_entity {
    uint32_t index; // among the view's
    const mesh_anim_morph_mesh *morphs;
    shown_weight *weights; // with room for each target's
    uint32_t weight_count, first_vertex;
    const mesh_anim_showing *showing; // what its character shows
    uint32_t showing_count;
} morphed_entity;

typedef struct morphed_view {
    const cog_scene_draw_data *draw;
    const cog_world_head *world;
    morphed_entity *entities;
    uint32_t count;
} morphed_view;

// Lists view's, with what they hold in arena.
static void list_morphed(morphed_view *view, cog_arena *arena) {
    const moved_scene *moved = find_moved_scene(view->draw->scene);
    const cog_component component = scene_api->mesh_component();
    // Many entities one after another have one mesh.
    cog_mesh last = {};
    const mesh_anim_morph_mesh *morphs = nullptr;
    for (uint32_t i = 0; i < view->draw->entity_count; i++) {
        const cog_entity entity = view->draw->entities[i];
        if (moved && entity.index < moved->index_count && moved->is_worked_out[entity.index]) continue;
        const cog_mesh *mesh = cog_record_value(cog_world_record(view->world, entity), component);
        if (!mesh) continue;
        if (mesh->id != last.id) morphs = mesh_anim_read_morph_mesh(last = *mesh);
        if (!morphs) continue;
        view->entities[view->count++] =
            (morphed_entity){i, morphs, COG_ARENA_ALLOC_ARRAY(arena, shown_weight, morphs->target_count)};
    }
}

// Lists what the characters of the view's entities show, once for each: here, on one thread, since it takes the
// resources' lock for every motion, for which the workers would wait on one another.
static void list_showing(morphed_view *view, cog_arena *arena) {
    // By a character's index, the first of the entities below it, counted from 1, or 0.
    uint32_t *firsts = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, view->world->next_index);
    memset(firsts, 0, view->world->next_index * sizeof *firsts);
    for (uint32_t i = 0; i < view->count; i++) {
        morphed_entity *entity = &view->entities[i];
        const cog_entity shown = view->draw->entities[entity->index];
        cog_skeleton skeleton;
        const cog_entity character = mesh_anim_find_character_above(view->world, shown, &skeleton);
        if (!character.index) continue;
        uint32_t *first = &firsts[character.index];
        if (*first) {
            entity->showing = view->entities[*first - 1].showing;
            entity->showing_count = view->entities[*first - 1].showing_count;
            continue;
        }
        *first = i + 1;
        mesh_anim_showing showing[COG_MOTION_MAX_PLAYING];
        entity->showing_count =
            mesh_anim_list_showing_on(view->draw->scene, view->world, character, skeleton, showing);
        mesh_anim_showing *kept = COG_ARENA_ALLOC_ARRAY(arena, mesh_anim_showing, entity->showing_count);
        memcpy(kept, showing, entity->showing_count * sizeof *showing);
        entity->showing = kept;
    }
}

// Has no later view of the frame list view's again.
static void mark_worked_out(moved_scene *moved, const morphed_view *view) {
    const uint32_t index_count = view->world->next_index;
    if (index_count > moved->index_count) {
        moved->is_worked_out =
            make_room(moved->is_worked_out, &moved->index_capacity, index_count, sizeof *moved->is_worked_out);
        memset(&moved->is_worked_out[moved->index_count], 0,
               (index_count - moved->index_count) * sizeof *moved->is_worked_out);
        moved->index_count = index_count;
    }
    for (uint32_t i = 0; i < view->count; i++)
        moved->is_worked_out[view->draw->entities[view->entities[i].index].index] = true;
}

// Works out the weights of the view's entities from first to end, on any thread.
static void work_out_weights(void *payload, uint32_t first, uint32_t end) {
    const morphed_view *view = payload;
    for (uint32_t i = first; i < end; i++) {
        morphed_entity *entity = &view->entities[i];
        const mesh_anim_morph_mesh *morphs = entity->morphs;
        float weights[COG_MORPH_MAX_TARGETS];
        mesh_anim_work_out_morph_weights(view->world, view->draw->entities[entity->index], morphs, entity->showing,
                                         entity->showing_count, weights);
        for (uint32_t target = 0; target < morphs->target_count; target++)
            if (weights[target] != 0 && morphs->targets[target].first_block != mesh_anim_no_block)
                entity->weights[entity->weight_count++] =
                    (shown_weight){morphs->targets[target].first_block, weights[target]};
    }
}

static int compare_meshes(const void *a, const void *b) {
    const uintptr_t first = (uintptr_t)((const morphed_entity *)a)->morphs,
                    second = (uintptr_t)((const morphed_entity *)b)->morphs;
    return (first > second) - (first < second);
}

// Puts the entities of one mesh one after another, as a crowd's are already.
static void sort_by_mesh(morphed_view *view) {
    uint32_t sorted = 1;
    while (sorted < view->count && compare_meshes(&view->entities[sorted - 1], &view->entities[sorted]) <= 0) sorted++;
    if (sorted < view->count) qsort(view->entities, view->count, sizeof *view->entities, compare_meshes);
}

// Warns, once, that the frame has no room for the moved vertices of entity.
static void warn_of_no_room(cog_entity entity) {
    static bool is_warned;
    if (is_warned) return;
    is_warned = true;
    core_api->log(COG_LOG_WARN, "mesh_anim: morph targets move more vertices in a frame than there is room for, so "
                                "entity %u is drawn in its mesh's own shape, as is all else that does not fit",
                  entity.index);
}

// Asks for room for each of count entities of one mesh that has a weight on, and leaves in entities those given some,
// whose number it gives. The others are drawn in their mesh's own shape.
static uint32_t ask_for_vertices(const cog_scene_draw_data *draw, morphed_entity *entities, uint32_t count) {
    uint32_t given_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        morphed_entity *entity = &entities[i];
        if (!entity->weight_count) continue;
        entity->first_vertex = scene_api->moved_vertices_add(draw->scene, entity->morphs->vertex_count);
        if (!entity->first_vertex) {
            warn_of_no_room(draw->entities[entity->index]);
            continue;
        }
        draw->first_vertices[entity->index] = entity->first_vertex;
        entities[given_count++] = *entity;
    }
    return given_count;
}

// Adds to moved the dispatch of count entities of one mesh, each given its vertices.
static void add_dispatch(moved_scene *moved, const morphed_entity *entities, uint32_t count) {
    const uint32_t first_entity = moved->job_count;
    uint32_t end = first_entity + count * numbers_an_entity;
    for (uint32_t i = 0; i < count; i++) end += entities[i].weight_count * 2;
    moved->jobs = make_room(moved->jobs, &moved->job_capacity, end, sizeof *moved->jobs);
    uint32_t next_weight = first_entity + count * numbers_an_entity;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t numbers[numbers_an_entity] = {entities[i].first_vertex, next_weight, entities[i].weight_count};
        memcpy(&moved->jobs[first_entity + i * numbers_an_entity], numbers, sizeof numbers);
        memcpy(&moved->jobs[next_weight], entities[i].weights, entities[i].weight_count * sizeof *entities[i].weights);
        next_weight += entities[i].weight_count * 2;
    }
    moved->job_count = end;
    moved->dispatches = make_room(moved->dispatches, &moved->dispatch_capacity, moved->dispatch_count + 1,
                                  sizeof *moved->dispatches);
    moved->dispatches[moved->dispatch_count++] = (morph_dispatch){entities->morphs, first_entity, count};
}

void mesh_anim_give_moved_vertices(void *, void *data) {
    static const char call[] = "scene_api->draw";
    const cog_scene_draw_data *draw = data;
    // Until the dispatch can be made, and in a game with no mesh for it, each mesh is drawn in its own shape.
    if (!draw->entity_count || !mesh_anim_get_morph_pipeline().id) return;
    const cog_world_head *world = ecs_api->world_head(scene_api->get_world(draw->scene, call), call);
    if (!world) return;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    morphed_view view = {draw, world, COG_ARENA_ALLOC_ARRAY(arena, morphed_entity, draw->entity_count), 0};
    list_morphed(&view, arena);
    if (view.count) {
        const double began = mesh_anim_begin_posing();
        moved_scene *moved = begin_moved_scene(draw->scene);
        mark_worked_out(moved, &view);
        list_showing(&view, arena);
        mesh_anim_split_characters(view.count, work_out_weights, &view);
        sort_by_mesh(&view);
        for (uint32_t first = 0, end; first < view.count; first = end) {
            for (end = first + 1; end < view.count && view.entities[end].morphs == view.entities[first].morphs;) end++;
            const uint32_t given_count = ask_for_vertices(draw, &view.entities[first], end - first);
            if (!given_count) continue;
            add_dispatch(moved, &view.entities[first], given_count);
            mesh_anim_count_morphed(given_count, view.entities[first].morphs->vertex_count);
        }
        mesh_anim_end_posing(began);
    }
    core_api->arena_reset_to(arena, mark);
}

// ---- the dispatch

// Uploads the jobs that are not in moved's buffer yet, or all of them into a larger one.
static void upload_jobs(moved_scene *moved) {
    if (moved->job_count > moved->buffer_capacity) {
        gfx_api->buffer_destroy(moved->buffer);
        moved->buffer_capacity = moved->job_capacity;
        moved->buffer = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE,
                                               (cog_bytes){nullptr, moved->buffer_capacity * sizeof *moved->jobs});
        moved->uploaded_count = 0;
    }
    const uint32_t first = moved->uploaded_count;
    if (first == moved->job_count) return;
    gfx_api->buffer_update(moved->buffer, first * sizeof *moved->jobs,
                           (cog_bytes){&moved->jobs[first], (moved->job_count - first) * sizeof *moved->jobs});
    moved->uploaded_count = moved->job_count;
}

// Moves the vertices of dispatch's entities, into vertices.
static void dispatch_mesh(const morph_dispatch *dispatch, cog_gfx_buffer jobs, cog_gfx_buffer vertices) {
    const mesh_anim_morph_mesh *morphs = dispatch->morphs;
    for (uint32_t first = 0; first < dispatch->entity_count; first += most_groups) {
        const struct {
            uint32_t vertex_count;
            float range;
            uint32_t first_block, first_record, first_entity;
        } mesh = {morphs->vertex_count, morphs->range, morphs->vertex_count * 4, morphs->first_record,
                  dispatch->first_entity + first * numbers_an_entity};
        const uint32_t left = dispatch->entity_count - first;
        COG_GFX_SET_GROUP(0, {.data = COG_BYTES(mesh)}, {.buffer = morphs->buffer}, {.buffer = jobs},
                          {.buffer = vertices});
        gfx_api->dispatch((morphs->vertex_count - 1) / vertices_a_group + 1, left < most_groups ? left : most_groups,
                          1);
    }
}

void mesh_anim_move_vertices(void *, void *data) {
    const cog_scene_move_vertices_data *moving = data;
    moved_scene *moved = find_moved_scene(moving->scene);
    if (!moved) return;
    if (moving->is_new) moved->done_count = 0;
    if (moved->done_count == moved->dispatch_count) return;
    upload_jobs(moved);
    gfx_api->set_pipeline(mesh_anim_get_morph_pipeline());
    for (; moved->done_count < moved->dispatch_count; moved->done_count++)
        dispatch_mesh(&moved->dispatches[moved->done_count], moved->buffer, moving->buffer);
}
