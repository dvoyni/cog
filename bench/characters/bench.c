// Skeletal animation's proof (spec-v0.3.0.md, The proof): skeletal_anim's time in a frame, for scenes of characters and
// of things that move by joints, on headless platform and gfx, so that no device is timed, and on one thread.
//
// All that skeletal_anim does in a frame it does as a subscriber of scene's two hooks, in the update and as a view is
// drawn, and subscribers are called in the order they subscribed. So the benchmark subscribes to both before and after
// it, and what lies between is its time, with nothing of scene's or ecs's own in it.
//
// Prints a row for each scene, the least and the median of its frames in milliseconds: the machine's other work only
// adds, so the least is the nearest to the cost. Fails where a scene shows, or writes, what it should not.

#include "bench.h"

#include <stdio.h>
#include <stdlib.h>

const cog_core_api *core_api;
const cog_platform_api *platform_api;
const cog_gfx_api *gfx_api;
const cog_ecs_api *ecs_api;
const cog_scene_api *scene_api;
const cog_skeletal_anim_api *skeletal_anim_api;

#ifdef __wasm__
enum { CROWD_COUNT = 100 }; // the characters asked of the web and of a phone, against a desktop's
#else
enum { CROWD_COUNT = 1000 };
#endif
enum { THING_COUNT = 1000, FRAME_COUNT = 200, WARM_UP_COUNT = 10 };

// ---- skeletal_anim's time

static double update_began, draw_began;       // seconds
static double update_seconds, draw_seconds;   // of the frame
static uint32_t bent_count;                   // meshes given joints' matrices in the frame

static void begin_update(void *, void *) {
    update_began = core_api->get_time();
}

static void end_update(void *, void *) {
    update_seconds += core_api->get_time() - update_began;
}

static void begin_draw(void *, void *) {
    draw_began = core_api->get_time();
}

static void end_draw(void *, void *data) {
    draw_seconds += core_api->get_time() - draw_began;
    const cog_scene_draw_data *draw = data;
    for (uint32_t i = 0; i < draw->entity_count; i++) bent_count += draw->first_joints[i] != 0;
}

static cog_scene scene;

static void render(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    scene_api->render_forward(scene, target);
}

static void run_frame(void) {
    update_seconds = draw_seconds = 0;
    bent_count = 0;
    platform_api->test_step();
}

// ---- what a scene holds

typedef enum playing {
    PLAYING_ONE,        // a loop
    PLAYING_EVERYTHING, // one fading into another, two more coming in from the chest up, and the chest turned
    PLAYING_HELD,       // one that came to its end and holds
} playing;

typedef struct scenario {
    const char *name;
    uint32_t count, bent_count; // the entities put there, and the meshes a frame should bend
    void (*fill)(cog_command_buffer buffer, cog_entity *ids, uint32_t count, const struct scenario *filled);
    playing plays;
    bool is_out_of_view, holds_sword;
    bool is_still, is_turning; // whether none of the entities put there is to be written, or some are
} scenario;

static const cog_transform unmoved = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};

// The place of number in rows of 40, 2 apart, before the camera.
static cog_transform get_place(uint32_t number) {
    cog_transform place = unmoved;
    place.position = (cog_vec3){(float)(number % 40) * 2 - 39, (float)(number / 40) * 2 - 25, 0};
    return place;
}

// What a character plays, each from a moment of its own.
static cog_motion_state make_state(playing plays, uint32_t number) {
    const cog_motion *motions = hero_motions;
    const float start = -(float)number * 0.0137f;
    if (plays == PLAYING_HELD)
        return (cog_motion_state){.motions = {{.motion = motions[number % HERO_MOTION_COUNT], .end = COG_MOTION_HOLD,
                                               .weight = 1, .speed = 1, .start = -2}}};
    cog_motion_state state = {.motions = {{.motion = motions[number % HERO_MOTION_COUNT], .end = COG_MOTION_LOOP,
                                           .weight = 1, .speed = 1, .start = start}}};
    if (plays == PLAYING_ONE) return state;
    // Fades of 1000 seconds, half through, so that they last for the whole run.
    state.motions[0].leaving = 1, state.motions[0].fade_start = -500, state.motions[0].fade_length = 1000;
    for (uint32_t i = 1; i < 4; i++)
        state.motions[i] = (cog_motion_playing){
            .motion = motions[(number + i) % HERO_MOTION_COUNT], .body_part = i > 1 ? "chest" : NULL,
            .end = COG_MOTION_LOOP, .weight = 1, .speed = 1, .start = start, .fade_start = -500, .fade_length = 1000};
    return state;
}

// An entity below parent with a mesh and one component of its own.
static void put_mesh(cog_command_buffer buffer, cog_entity *id, cog_entity parent, cog_component own,
                     const void *value) {
    const cog_node node = {.parent = parent};
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        scene_api->mesh_component(), scene_api->material_component(), own};
    ecs_api->command_buffer_create_entities(buffer, 1, components,
                                            (const void *const[]){&unmoved, &node, &mesh, &material, value}, 5, id);
}

static void put_characters(cog_command_buffer buffer, cog_entity *ids, uint32_t count, const scenario *filled) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        skeletal_anim_api->skeleton_component(),
                                        skeletal_anim_api->motion_state_component(),
                                        skeletal_anim_api->joint_turns_component()};
    const bool has_turns = filled->plays == PLAYING_EVERYTHING;
    const cog_joint_turns turns = {.turns = {{.joint = "chest", .rotation = {0.2f, 0, 0, 0.9797959f},
                                              .space = COG_JOINT_SPACE_CHARACTER, .way = COG_JOINT_TURN_ADD,
                                              .weight = 1}}};
    const cog_joint_bind hand = {"hand.r"};
    for (uint32_t i = 0; i < count; i++) {
        cog_transform place = get_place(i);
        if (filled->is_out_of_view) place.position.x += 5000;
        const cog_motion_state state = make_state(filled->plays, i);
        cog_entity character, held;
        ecs_api->command_buffer_create_entities(
            buffer, 1, components, (const void *const[]){&place, &(cog_node){0}, &hero_skeleton, &state, &turns},
            has_turns ? 5 : 4, &character);
        put_mesh(buffer, &ids[i], character, skeletal_anim_api->skin_component(), &hero_skin);
        if (filled->holds_sword)
            put_mesh(buffer, &held, character, skeletal_anim_api->joint_bind_component(), &hand);
    }
}

// Things whose one moving part is a node: a windmill turns without end, and a chest was opened and is shut again. ids
// are the moving parts.
static void put_things(cog_command_buffer buffer, cog_entity *ids, uint32_t count, const scenario *filled) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        skeletal_anim_api->skeleton_component(),
                                        skeletal_anim_api->motion_state_component()};
    const cog_joint_bind hinge = {"hinge"};
    for (uint32_t i = 0; i < count; i++) {
        const cog_transform place = get_place(i);
        const cog_motion_state state = {.motions = {
            filled->is_still ? (cog_motion_playing){.motion = hinge_motion, .weight = 1, .speed = -1}
                             : (cog_motion_playing){.motion = hinge_motion, .end = COG_MOTION_LOOP, .weight = 1,
                                                    .speed = 1, .start = -(float)i * 0.0137f}}};
        cog_entity root;
        ecs_api->command_buffer_create_entities(
            buffer, 1, components, (const void *const[]){&place, &(cog_node){0}, &hinge_skeleton, &state}, 4, &root);
        put_mesh(buffer, &ids[i], root, skeletal_anim_api->joint_bind_component(), &hinge);
    }
}

static const scenario scenarios[] = {
    {"in view, playing", CROWD_COUNT, CROWD_COUNT, put_characters, .plays = PLAYING_ONE},
    {"in view, everything at once", CROWD_COUNT, CROWD_COUNT, put_characters, .plays = PLAYING_EVERYTHING},
    {"out of view, playing", CROWD_COUNT, 0, put_characters, .plays = PLAYING_ONE, .is_out_of_view = true},
    {"in view, standing still", CROWD_COUNT, CROWD_COUNT, put_characters, .plays = PLAYING_HELD, .is_still = true},
    {"in view, each with a sword", THING_COUNT, THING_COUNT, put_characters, .plays = PLAYING_ONE, .holds_sword = true},
    {"windmills", THING_COUNT, 0, put_things, .is_turning = true},
    {"shut chests", THING_COUNT, 0, put_things, .is_still = true},
};

// ---- the rows

static double update_times[FRAME_COUNT], draw_times[FRAME_COUNT], frame_times[FRAME_COUNT]; // milliseconds

static void keep_frame(uint32_t frame) {
    update_times[frame] = update_seconds * 1e3;
    draw_times[frame] = draw_seconds * 1e3;
    frame_times[frame] = (update_seconds + draw_seconds) * 1e3;
}

static int compare_times(const void *a, const void *b) {
    const double first = *(const double *)a, second = *(const double *)b;
    return (first > second) - (first < second);
}

static void print_times(double *times) {
    qsort(times, FRAME_COUNT, sizeof *times, compare_times);
    printf("  %7.3f %7.3f", times[0], times[FRAME_COUNT / 2]);
}

static void print_row(uint32_t count, const char *name) {
    printf("%5u %-28s", count, name);
    print_times(frame_times);
    print_times(update_times);
    print_times(draw_times);
    printf("\n");
    fflush(stdout);
}

// ---- the scenes

static cog_world make_world(void) {
    const cog_world world = ecs_api->world_create();
    scene = scene_api->create(world);
    return world;
}

static void destroy_world(cog_world world) {
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

static void put_camera(cog_command_buffer buffer) {
    cog_transform place = unmoved;
    place.position.z = 50;
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 70, .near_plane = 1, .far_plane = 100};
    cog_entity id;
    ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){scene_api->transform_component(),
                                                                               scene_api->camera_component()},
                                            (const void *const[]){&place, &camera}, 2, &id);
}

// The last version at which a place or a box of any of ids was written.
static uint64_t get_last_write(cog_world world, const cog_entity *ids, uint32_t count) {
    const cog_world_head *head = ecs_api->world_head(world, "bench");
    uint64_t last = 0;
    for (uint32_t i = 0; i < count; i++) {
        const cog_record *row = cog_world_record(head, ids[i]);
        const uint64_t placed = cog_record_version(row, scene_api->transform_component());
        const uint64_t boxed = cog_record_version(row, scene_api->local_bounds_component());
        last = placed > last ? placed : last;
        last = boxed > last ? boxed : last;
    }
    return last;
}

static bool time_scenario(const scenario *timed) {
    const cog_world world = make_world();
    cog_entity *ids = malloc(timed->count * sizeof *ids);
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    put_camera(buffer);
    timed->fill(buffer, ids, timed->count, timed);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);

    for (int i = 0; i < WARM_UP_COUNT; i++) run_frame();
    const uint64_t written_before = get_last_write(world, ids, timed->count);
    bool is_right = true;
    for (uint32_t i = 0; i < FRAME_COUNT; i++) {
        run_frame();
        keep_frame(i);
        if (bent_count == timed->bent_count) continue;
        printf("%s: %u meshes bent, not %u\n", timed->name, bent_count, timed->bent_count);
        is_right = false;
        break;
    }
    const bool is_written = get_last_write(world, ids, timed->count) != written_before;
    if (is_right && (is_written ? timed->is_still : timed->is_turning)) {
        printf("%s: %s was written\n", timed->name, is_written ? "something" : "nothing");
        is_right = false;
    }
    if (is_right) print_row(timed->count, timed->name);
    free(ids);
    destroy_world(world);
    return is_right;
}

// A motion's first play, in the update after it, for one character alone: its box made, beside what any frame has.
static void time_first_play(void) {
    const cog_world world = make_world();
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity body;
    put_camera(buffer);
    put_characters(buffer, &body, 1, &scenarios[0]);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    for (int i = 0; i < WARM_UP_COUNT; i++) run_frame();
    const cog_node *node = cog_record_value(cog_world_record(ecs_api->world_head(world, "bench"), body),
                                            scene_api->node_component());
    const cog_entity character = node->parent;
    for (uint32_t i = 0; i < FRAME_COUNT; i++) {
        const cog_motion motion = create_hero_motion(HERO_MOTION_COUNT + (int)i);
        skeletal_anim_api->motion_play(scene, character, NULL, motion, COG_MOTION_LOOP, 0);
        run_frame();
        keep_frame(i);
        skeletal_anim_api->motion_destroy(motion);
    }
    print_row(1, "a motion's first play");
    destroy_world(world);
}

static int run_scenarios(void *) {
    create_models();
    platform_api->on_render(render, NULL);
    printf("least and median ms\n%5s %-28s  %-15s  %-15s  %s\n", "count", "", "in a frame", "its update", "its draw");
    for (size_t i = 0; i < sizeof scenarios / sizeof *scenarios; i++)
        if (!time_scenario(&scenarios[i])) return 1;
    time_first_play();
    return 0;
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_gfx_default_font_register();
    cog_audio_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, begin_update, NULL);
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, begin_draw, NULL);
    cog_skeletal_anim_builtin_register();
    cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, end_update, NULL);
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, end_draw, NULL);
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    skeletal_anim_api = cog_skeletal_anim_api_get();
    return cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, run_scenarios, NULL);
}
