// What moves the vertices of a frame's meshes (api.md, scene; architecture.md, Scene, Skinning and Morphing, and Morph
// targets, How the vertices are moved): one buffer a scene, group 0's binding 7, with the joints' matrices and the
// moved vertices that COG_SCENE_DRAW_HOOK's subscribers gave entities, and the places that lead to both.
//
// Places in it are given from one count, in steps of a matrix's 48 bytes, so what the CPU writes, matrices and places,
// and what a subscriber's dispatch does, vertices, never overlap; the first step is nobody's, so that 0 means none.
// What the CPU writes is kept until the next prepare, one after another, with the runs that say where in the buffer
// each part goes. Once a view's subscribers have all asked, and its draws have taken their numbers, what is new goes
// up, by writes that land before all of the frame's commands, and COG_SCENE_MOVE_VERTICES_HOOK has the vertices
// written. Where the buffer is too small one of more room takes its place, with all the CPU wrote in the frame, and the
// hook is called for the vertices of the views before too, whoever asked in this one, since it may draw them; the views
// drawn before keep theirs.
//
// Each thing's joints' matrices have a content number too, made as a shadow's map that they are in first asks.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

// A step's bytes, and how many of them the buffer has at most, the 128 MiB that WebGPU promises for one binding, and
// vertices may reach, the last 8 MiB kept for what the CPU writes.
constexpr uint32_t step_size = sizeof(cog_joint_matrix), vertices_a_step = step_size / sizeof(cog_moved_vertex),
                   max_steps = 128 * 1024 * 1024 / step_size, max_vertex_steps = 120 * 1024 * 1024 / step_size;

static uint64_t uploaded_matrices;

uint64_t scene_uploaded_joint_matrices_get(void) {
    return uploaded_matrices;
}

void scene_moved_begin_frame(scene_moved *moved) {
    moved->step_count = 1;
    moved->written_count = moved->uploaded_run = moved->run_count = 0;
    moved->has_vertices = moved->is_asked = false;
}

void scene_moved_free(scene_moved *moved) {
    const cog_core_api *core = core_api;
    core->free(moved->given);
    core->free(moved->written);
    core->free(moved->written_numbers);
    core->free(moved->runs);
    gfx_api->buffer_destroy(moved->buffer);
}

// The capacity that holds count: twice capacity, or more.
static uint32_t grow_capacity(uint32_t capacity, uint32_t count) {
    return count > capacity * 2 ? count : capacity * 2;
}

void *scene_make_room(void *items, uint32_t *capacity, uint32_t count, size_t size) {
    if (count <= *capacity) return items;
    *capacity = grow_capacity(*capacity, count);
    return core_api->realloc(items, *capacity * size);
}

// Room for count steps that the CPU writes, giving in *place where they go in the buffer.
static cog_joint_matrix *add_written(scene_moved *moved, uint32_t count, uint32_t *place) {
    const uint32_t first = moved->written_count, end = first + count;
    uint32_t capacity = moved->written_capacity;
    moved->written_numbers =
        scene_make_room(moved->written_numbers, &capacity, end, sizeof *moved->written_numbers);
    moved->written = scene_make_room(moved->written, &moved->written_capacity, end, sizeof *moved->written);
    memset(&moved->written_numbers[first], 0, count * sizeof *moved->written_numbers);
    moved->written_numbers[first] = 1;
    // The last run goes on where it is not uploaded yet and nothing else was given a place since.
    const scene_moved_run *last = moved->run_count > moved->uploaded_run ? &moved->runs[moved->run_count - 1] : nullptr;
    if (!last || last->place + (first - last->first) != moved->step_count) {
        moved->runs = scene_make_room(moved->runs, &moved->run_capacity, moved->run_count + 1, sizeof *moved->runs);
        moved->runs[moved->run_count++] = (scene_moved_run){moved->step_count, first};
    }
    *place = moved->step_count;
    moved->step_count += count;
    moved->written_count = end;
    return &moved->written[first];
}

cog_joint_matrix *scene_joint_matrices_add(cog_scene scene, uint32_t count, uint32_t *first) {
    static const char call[] = "scene_api->joint_matrices_add";
    if (!first) {
        core_api->fail_at_call(call, "first is NULL");
        return nullptr;
    }
    *first = 0;
    scene_moved *moved = scene_get_moved_for_count(scene, count, call);
    return moved ? add_written(moved, count, first) : nullptr;
}

uint32_t scene_moved_vertices_add(cog_scene scene, uint32_t count) {
    scene_moved *moved = scene_get_moved_for_count(scene, count, "scene_api->moved_vertices_add");
    if (!moved) return 0;
    const uint32_t first = moved->step_count, steps = (count - 1) / vertices_a_step + 1;
    if (first >= max_vertex_steps || steps > max_vertex_steps - first) return 0;
    moved->step_count += steps;
    moved->is_asked = true;
    return first * vertices_a_step;
}

uint32_t scene_moved_add_places(scene_moved *moved, scene_moved_places places) {
    uint32_t place;
    // They take a step, so that everything the CPU writes is of one size, and the rest of it is never read.
    memcpy(add_written(moved, 1, &place), &places, sizeof places);
    return place * vertices_a_step | 1u << 31;
}

// The number of the step that place leads to, NULL where the CPU wrote none there.
static uint64_t *find_written_number(const scene_moved *moved, uint32_t place) {
    uint32_t first = 0, end = moved->run_count; // the last run that begins at place or before is among those
    while (end - first > 1) {
        const uint32_t middle = (first + end) / 2;
        *(moved->runs[middle].place <= place ? &first : &end) = middle;
    }
    if (first == end || place < moved->runs[first].place) return nullptr;
    const uint32_t step = moved->runs[first].first + (place - moved->runs[first].place);
    return step < moved->written_count ? &moved->written_numbers[step] : nullptr;
}

void scene_moved_mark_joints(scene_moved *moved, uint32_t first_joint) {
    uint64_t *number = find_written_number(moved, first_joint);
    if (number && !*number) *number = 1;
}

uint64_t scene_moved_get_joints_number(scene_moved *moved, uint32_t first_joint) {
    uint64_t *number = find_written_number(moved, first_joint);
    if (!number) return 0;
    if (*number > 1) return *number;
    const size_t first = (size_t)(number - moved->written_numbers);
    size_t end = first + 1;
    while (end < moved->written_count && !moved->written_numbers[end]) end++;
    // Never one of the two that say where it begins.
    return *number = scene_mix_bytes(0, &moved->written[first], (end - first) * sizeof *moved->written) | 2;
}

void scene_moved_upload(cog_scene scene, scene_moved *moved) {
    if (moved->step_count == 1) return; // nobody was given any
    const cog_gfx_api *gfx = gfx_api;
    bool is_new = false;
    if (moved->step_count > moved->buffer_capacity) {
        gfx->buffer_destroy(moved->buffer);
        const uint32_t doubled = grow_capacity(moved->buffer_capacity, moved->step_count);
        moved->buffer_capacity = moved->step_count > max_steps || doubled < max_steps ? doubled : max_steps;
        moved->buffer = gfx->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE,
                                           (cog_bytes){nullptr, (size_t)moved->buffer_capacity * step_size});
        moved->uploaded_run = 0;
        is_new = moved->has_vertices;
    }
    for (uint32_t i = moved->uploaded_run; i < moved->run_count; i++) {
        const scene_moved_run *run = &moved->runs[i];
        const uint32_t count = (i + 1 < moved->run_count ? run[1].first : moved->written_count) - run->first;
        gfx->buffer_update(moved->buffer, (size_t)run->place * step_size,
                           (cog_bytes){&moved->written[run->first], (size_t)count * step_size});
        uploaded_matrices += count;
    }
    moved->uploaded_run = moved->run_count;
    if (moved->is_asked || is_new)
        cog_hook_trigger(moved->hook, &(cog_scene_move_vertices_data){scene, moved->buffer, is_new});
    moved->has_vertices |= moved->is_asked;
    moved->is_asked = false;
}
