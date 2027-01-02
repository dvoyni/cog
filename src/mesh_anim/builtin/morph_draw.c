// Meshes drawn in the shape their morph targets give them (architecture.md, Morph targets, How the vertices are moved).
// At each COG_SCENE_DRAW_HOOK, so for each view once it has chosen what it shows, and at which level of detail, the
// mesh of every row with a weight that is not 0 is given the moved vertices that an earlier view of the frame had made
// for the same entity and mesh, or else room for them in scene's buffer, unless they would be moved less than
// smallest_morph there; and at COG_SCENE_MOVE_VERTICES_HOOK, once all have asked, a dispatch for each different mesh
// writes them.
//
// What a frame moves of a scene's is kept until its next frame, in the numbers the dispatches read, its jobs, since a
// view whose buffer is a new one has all of it dispatched again. The jobs of the views are one after another in one
// buffer, so what a view adds goes up beside what the dispatches before it read.

#include "ecs/api.h"
#include "gfx/api.h"
#include "mesh_anim/builtin/mesh_anim.h"
#include "platform/api.h"
#include "scene/api.h"
#include "scene/content_number.h"
#include "scene/nearest_point.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

constexpr uint32_t vertices_a_group = 64, most_groups = 65535, numbers_an_entity = 4;
static_assert(mesh_anim_most_morph_vertices == vertices_a_group * most_groups);

// ---- what a frame moves of a scene's

typedef struct morph_dispatch {
    const mesh_anim_morph_mesh *morphs;
    uint32_t first_entity, entity_count; // the first's place among the jobs
} morph_dispatch;

// What the frame's views so far found of an entity as one mesh draws it.
typedef struct found_mesh {
    cog_mesh mesh;
    uint32_t first_vertex; // where its moved vertices begin, or 0 for none
    uint64_t version;      // theirs, by cog_scene_draw_data
    // As a morphed_mesh's, where no view was close enough to have it moved, or 0: a later view has nothing to work out.
    float reach;
    uint32_t next; // the next of the entity's, by its place among the scene's counted from 1, or 0
} found_mesh;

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
    found_mesh *found_meshes;
    uint32_t found_count, found_capacity;
    uint32_t *first_found; // by an entity's index, the first of its found meshes, counted from 1, or 0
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
    moved->found_count = moved->index_count = 0;
    if (gfx_api->lost_since(&moved->losses)) moved->buffer_capacity = 0;
    return moved;
}

// ---- what a view adds

// A weight that is on, as the jobs have it.
typedef struct shown_weight {
    uint32_t first_block; // its target's
    float weight;
} shown_weight;

// A row whose mesh has targets, and for which the views before left something to do.
typedef struct morphed_mesh {
    uint32_t index; // among the view's
    uint32_t found; // its found mesh, counted from 1, or 0 while there is none
    const mesh_anim_morph_mesh *morphs;
    shown_weight *weights; // with room for each target's
    uint32_t weight_count, first_vertex;
    uint64_t version; // a number made of the weights that are on
    float reach; // how far in the world its targets take a vertex at the most, endless where one changes normals alone
    const mesh_anim_showing *showing; // what its character shows
    uint32_t showing_count;
} morphed_mesh;

typedef struct morphed_view {
    const cog_scene_draw_data *draw;
    const cog_world_head *world;
    float smallest_morph; // the frame's
    morphed_mesh *meshes;
    uint32_t count;
} morphed_view;

// Whether what takes a vertex of row's entity reach far in the world takes it less than smallest_morph far in view, by
// how large a metre is there at the nearest point of the entity's box. False while it has no box yet.
static bool is_too_small(const morphed_view *view, const cog_record *row, float reach) {
    const cog_bounds *bounds = cog_record_value(row, scene_api->bounds_component());
    if (!bounds) return false;
    const cog_vec3 nearest = scene_find_nearest_point(bounds->box, view->draw->detail.position);
    return reach * cog_scene_detail_get_pixels(&view->draw->detail, nearest) < view->smallest_morph;
}

// What the frame's views so far found of entity as mesh draws it, by its place counted from 1, or 0 for nothing yet.
static uint32_t find_found_mesh(const moved_scene *moved, cog_entity entity, cog_mesh mesh) {
    if (!moved || entity.index >= moved->index_count) return 0;
    uint32_t found = moved->first_found[entity.index];
    while (found && moved->found_meshes[found - 1].mesh.id != mesh.id) found = moved->found_meshes[found - 1].next;
    return found;
}

// Whether the row at index of draw's is its entity's second, by the mesh of the first: two levels may differ by their
// materials alone.
static bool is_repeated(const cog_scene_draw_data *draw, uint32_t index) {
    return index && cog_entity_equal(draw->entities[index - 1], draw->entities[index]) &&
           draw->meshes[index - 1].id == draw->meshes[index].id;
}

// Lists view's, with what they hold in arena, and tells scene where the vertices begin of those moved already.
static void list_morphed(morphed_view *view, cog_arena *arena) {
    const cog_scene_draw_data *draw = view->draw;
    const moved_scene *moved = find_moved_scene(draw->scene);
    // Many rows one after another have one mesh.
    cog_mesh last = {};
    const mesh_anim_morph_mesh *morphs = nullptr;
    for (uint32_t i = 0; i < draw->entity_count; i++) {
        const cog_entity entity = draw->entities[i];
        const uint32_t place = find_found_mesh(moved, entity, draw->meshes[i]);
        if (place) {
            const found_mesh *found = &moved->found_meshes[place - 1];
            draw->first_vertices[i] = found->first_vertex;
            draw->versions[i] = found->version;
            if (!found->reach || is_too_small(view, cog_world_record(view->world, entity), found->reach)) continue;
        }
        if (is_repeated(draw, i)) continue;
        if (draw->meshes[i].id != last.id) morphs = mesh_anim_read_morph_mesh(last = draw->meshes[i]);
        if (!morphs) continue;
        view->meshes[view->count++] =
            (morphed_mesh){.index = i, .found = place, .morphs = morphs,
                           .weights = COG_ARENA_ALLOC_ARRAY(arena, shown_weight, morphs->target_count)};
    }
}

// Lists what the characters of the view's meshes show, once for each: here, on one thread, since it takes the
// resources' lock for every motion, for which the workers would wait on one another.
static void list_showing(morphed_view *view, cog_arena *arena) {
    // By a character's index, the first of the meshes below it, counted from 1, or 0.
    uint32_t *firsts = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, view->world->next_index);
    memset(firsts, 0, view->world->next_index * sizeof *firsts);
    for (uint32_t i = 0; i < view->count; i++) {
        morphed_mesh *mesh = &view->meshes[i];
        const cog_entity shown = view->draw->entities[mesh->index];
        cog_skeleton skeleton;
        const cog_entity character = mesh_anim_find_character_above(view->world, shown, &skeleton);
        if (!character.index) continue;
        uint32_t *first = &firsts[character.index];
        if (*first) {
            mesh->showing = view->meshes[*first - 1].showing;
            mesh->showing_count = view->meshes[*first - 1].showing_count;
            continue;
        }
        *first = i + 1;
        mesh_anim_showing showing[COG_MOTION_MAX_PLAYING];
        mesh->showing_count =
            mesh_anim_list_showing_on(view->draw->scene, view->world, character, skeleton, showing);
        mesh_anim_showing *kept = COG_ARENA_ALLOC_ARRAY(arena, mesh_anim_showing, mesh->showing_count);
        memcpy(kept, showing, mesh->showing_count * sizeof *showing);
        mesh->showing = kept;
    }
}

// Lists the weights that are on among weights, one for each of the mesh's targets, and gives how far in the mesh's
// space they take a vertex at the most, all added up: endless where one changes normals alone, which no distance tells
// of.
static float list_weights_on(morphed_mesh *mesh, const float *weights) {
    float reach = 0;
    for (uint32_t i = 0; i < mesh->morphs->target_count; i++) {
        const mesh_anim_morph_target *target = &mesh->morphs->targets[i];
        if (weights[i] == 0 || target->first_block == mesh_anim_no_block) continue;
        mesh->weights[mesh->weight_count++] = (shown_weight){target->first_block, weights[i]};
        reach += target->distance > 0 ? fabsf(weights[i]) * target->distance : INFINITY;
    }
    return reach;
}

// Works out the weights of the view's meshes from first to end, none for one that they take less than smallest_morph
// far there, on any thread.
static void work_out_weights(void *payload, uint32_t first, uint32_t end) {
    const morphed_view *view = payload;
    for (uint32_t i = first; i < end; i++) {
        morphed_mesh *mesh = &view->meshes[i];
        const cog_entity shown = view->draw->entities[mesh->index];
        float weights[COG_MORPH_MAX_TARGETS];
        mesh_anim_work_out_morph_weights(view->world, shown, mesh->morphs, mesh->showing, mesh->showing_count,
                                         weights);
        const float reach = list_weights_on(mesh, weights);
        if (!mesh->weight_count) continue;
        const cog_record *row = cog_world_record(view->world, shown);
        const cog_world_transform *stands = cog_record_value(row, scene_api->world_transform_component());
        const mesh_anim_matrix to_world = mesh_anim_make_matrix(&stands->matrix);
        mesh->reach = reach * mesh_anim_get_worn_stretch(row) * mesh_anim_measure_stretch(&to_world);
        if (is_too_small(view, row, mesh->reach)) mesh->weight_count = 0;
        mesh->version = scene_mix_bytes(1, mesh->weights, mesh->weight_count * sizeof *mesh->weights);
    }
}

// Keeps what the view found of its meshes, for the frame's later ones.
static void keep_found(moved_scene *moved, const morphed_view *view) {
    const uint32_t index_count = view->world->next_index;
    if (index_count > moved->index_count) {
        moved->first_found =
            make_room(moved->first_found, &moved->index_capacity, index_count, sizeof *moved->first_found);
        memset(&moved->first_found[moved->index_count], 0,
               (index_count - moved->index_count) * sizeof *moved->first_found);
        moved->index_count = index_count;
    }
    moved->found_meshes = make_room(moved->found_meshes, &moved->found_capacity, moved->found_count + view->count,
                                    sizeof *moved->found_meshes);
    for (uint32_t i = 0; i < view->count; i++) {
        morphed_mesh *mesh = &view->meshes[i];
        if (!mesh->found) {
            uint32_t *first = &moved->first_found[view->draw->entities[mesh->index].index];
            moved->found_meshes[moved->found_count++] =
                (found_mesh){.mesh = view->draw->meshes[mesh->index], .next = *first};
            *first = mesh->found = moved->found_count;
        }
        moved->found_meshes[mesh->found - 1].reach = mesh->weight_count ? 0 : mesh->reach;
    }
}

static int compare_meshes(const void *a, const void *b) {
    const uintptr_t first = (uintptr_t)((const morphed_mesh *)a)->morphs,
                    second = (uintptr_t)((const morphed_mesh *)b)->morphs;
    return (first > second) - (first < second);
}

// Puts the rows of one mesh one after another, as a crowd's are already.
static void sort_by_mesh(morphed_view *view) {
    uint32_t sorted = 1;
    while (sorted < view->count && compare_meshes(&view->meshes[sorted - 1], &view->meshes[sorted]) <= 0) sorted++;
    if (sorted < view->count) qsort(view->meshes, view->count, sizeof *view->meshes, compare_meshes);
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

// Asks for room for each of count of meshes, rows of one mesh, that has a weight on, and leaves in meshes those given
// some, whose number it gives. The others are drawn in their mesh's own shape.
static uint32_t ask_for_vertices(const cog_scene_draw_data *draw, moved_scene *moved, morphed_mesh *meshes,
                                 uint32_t count) {
    uint32_t given_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        morphed_mesh *mesh = &meshes[i];
        if (!mesh->weight_count) continue;
        mesh->first_vertex = scene_api->moved_vertices_add(draw->scene, mesh->morphs->vertex_count);
        if (!mesh->first_vertex) {
            warn_of_no_room(draw->entities[mesh->index]);
            continue;
        }
        moved->found_meshes[mesh->found - 1].first_vertex = mesh->first_vertex;
        moved->found_meshes[mesh->found - 1].version = mesh->version;
        draw->first_vertices[mesh->index] = mesh->first_vertex;
        draw->versions[mesh->index] = mesh->version;
        const uint32_t next = mesh->index + 1;
        if (next < draw->entity_count && is_repeated(draw, next)) {
            draw->first_vertices[next] = mesh->first_vertex;
            draw->versions[next] = mesh->version;
        }
        meshes[given_count++] = *mesh;
    }
    return given_count;
}

// Adds to moved the dispatch of count of meshes, rows of one mesh, each given its vertices.
static void add_dispatch(moved_scene *moved, const morphed_mesh *meshes, uint32_t count) {
    const uint32_t first_entity = moved->job_count;
    uint32_t end = first_entity + count * numbers_an_entity;
    for (uint32_t i = 0; i < count; i++) end += meshes[i].weight_count * 2;
    moved->jobs = make_room(moved->jobs, &moved->job_capacity, end, sizeof *moved->jobs);
    uint32_t next_weight = first_entity + count * numbers_an_entity;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t numbers[numbers_an_entity] = {meshes[i].first_vertex, next_weight, meshes[i].weight_count};
        memcpy(&moved->jobs[first_entity + i * numbers_an_entity], numbers, sizeof numbers);
        memcpy(&moved->jobs[next_weight], meshes[i].weights, meshes[i].weight_count * sizeof *meshes[i].weights);
        next_weight += meshes[i].weight_count * 2;
    }
    moved->job_count = end;
    moved->dispatches = make_room(moved->dispatches, &moved->dispatch_capacity, moved->dispatch_count + 1,
                                  sizeof *moved->dispatches);
    moved->dispatches[moved->dispatch_count++] = (morph_dispatch){meshes->morphs, first_entity, count};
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
    morphed_view view = {draw, world, mesh_anim_get_smallest_morph(),
                         COG_ARENA_ALLOC_ARRAY(arena, morphed_mesh, draw->entity_count), 0};
    list_morphed(&view, arena);
    if (view.count) {
        const double began = mesh_anim_begin_posing();
        moved_scene *moved = begin_moved_scene(draw->scene);
        list_showing(&view, arena);
        mesh_anim_split_characters(view.count, work_out_weights, &view);
        keep_found(moved, &view);
        sort_by_mesh(&view);
        for (uint32_t first = 0, end; first < view.count; first = end) {
            for (end = first + 1; end < view.count && view.meshes[end].morphs == view.meshes[first].morphs;) end++;
            const uint32_t given_count = ask_for_vertices(draw, moved, &view.meshes[first], end - first);
            if (!given_count) continue;
            add_dispatch(moved, &view.meshes[first], given_count);
            mesh_anim_count_morphed(given_count, view.meshes[first].morphs->vertex_count);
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
    const mesh_anim_packed_targets *packed = morphs->packed;
    for (uint32_t first = 0; first < dispatch->entity_count; first += most_groups) {
        const struct {
            uint32_t first_vertex, vertex_count;
            float range;
            uint32_t first_block, first_record, first_entity;
        } mesh = {morphs->first_vertex, morphs->vertex_count, packed->range, packed->vertex_count * 4,
                  packed->first_record, dispatch->first_entity + first * numbers_an_entity};
        const uint32_t left = dispatch->entity_count - first;
        COG_GFX_SET_GROUP(0, {.data = COG_BYTES(mesh)}, {.buffer = packed->buffer}, {.buffer = jobs},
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
