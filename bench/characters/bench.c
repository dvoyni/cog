// Skeletal animation's proof (spec-v0.3.0.md, The proof): mesh_anim's time in a frame, for scenes of characters and
// of things that move by joints, on headless platform and gfx, so that no device is timed, and on one thread.
//
// All that mesh_anim does in a frame it does as a subscriber of scene's two hooks, in the update and as a view is
// drawn, and at a third where that moves vertices, and subscribers are called in the order they subscribed. So the
// benchmark subscribes to each before and after it, and what lies between is its time, with nothing of scene's or ecs's
// own in it.
//
// A scene with morph targets is run once more without them, and what they add is printed too. Their part of the draw is
// left out while the dispatch that moves vertices is not ready, and on headless gfx it gets ready as on a device: that
// each of the meshes was given moved vertices, and that they were then dispatched, is checked in each frame timed.
//
// Prints a row for each scene, the least and the median of its frames in milliseconds: the machine's other work only
// adds, so the least is the nearest to the cost. Fails where a scene shows, moves or writes what it should not.

#include "bench.h"

#include <stdio.h>
#include <stdlib.h>

const cog_core_api *core_api;
const cog_platform_api *platform_api;
const cog_gfx_api *gfx_api;
const cog_ecs_api *ecs_api;
const cog_scene_api *scene_api;
const cog_mesh_anim_api *mesh_anim_api;
const cog_fs_api *fs_api;

#ifdef __wasm__
enum { CROWD_COUNT = 100 }; // the characters asked of the web and of a phone, against a desktop's
#else
enum { CROWD_COUNT = 1000 };
#endif
enum { THING_COUNT = 1000, FRAME_COUNT = 200, WARM_UP_COUNT = 10, GIVEN_COUNT = 2 };

// ---- mesh_anim's time

static double update_began, draw_began;       // seconds
static double update_seconds, draw_seconds;   // of the frame
static double give_seconds;                   // of the frame, in the game's own calls that set weights
static uint32_t bent_count;                   // meshes given joints' matrices in the frame
static uint32_t given_count, moved_count;     // meshes given moved vertices, and those of them that were then moved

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
    for (uint32_t i = 0; i < draw->entity_count; i++) {
        bent_count += draw->first_joints[i] != 0;
        given_count += draw->first_vertices[i] != 0;
    }
}

// The moving of vertices is a part of the draw.
static void end_move(void *, void *) {
    draw_seconds += core_api->get_time() - draw_began;
    moved_count = given_count;
}

// ---- what a scene holds

typedef enum playing {
    PLAYING_ONE,        // a loop
    PLAYING_EVERYTHING, // one fading into another, two more coming in from the chest up, and the chest turned
    PLAYING_HELD,       // one that came to its end and holds
} playing;

// How the game gives the first GIVEN_COUNT targets of each character's mesh weights.
typedef enum giving {
    GIVING_NONE,
    GIVING_ONCE,
    GIVING_ALWAYS, // others before each update
} giving;

// Morph targets that a scene's characters have.
typedef struct morphing {
    const cog_mesh *mesh; // each character's, which a frame should move
    giving gives;         // GIVING_ALWAYS has their boxes written too
    bool plays_face;      // each character a clip of the targets, over its motion
} morphing;

typedef struct scenario {
    const char *name;
    uint32_t count, bent_count; // the entities put there, and the meshes a frame should bend
    void (*fill)(cog_command_buffer buffer, cog_entity *ids, uint32_t count, const struct scenario *filled);
    playing plays;
    bool is_out_of_view, holds_sword;
    bool is_still, is_turning; // whether none of the entities put there is to be written, or some are
    const morphing *morph; // NULL for none
} scenario;

static cog_entity characters[THING_COUNT];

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

// An entity below parent with shape and one component of its own.
static void put_mesh(cog_command_buffer buffer, cog_entity *id, cog_entity parent, cog_mesh shape, cog_component own,
                     const void *value) {
    const cog_node node = {.parent = parent};
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        scene_api->mesh_component(), scene_api->material_component(), own};
    ecs_api->command_buffer_create_entities(buffer, 1, components,
                                            (const void *const[]){&unmoved, &node, &shape, &material, value}, 5, id);
}

static void put_characters(cog_command_buffer buffer, cog_entity *ids, uint32_t count, const scenario *filled) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        mesh_anim_api->skeleton_component(),
                                        mesh_anim_api->motion_state_component(),
                                        mesh_anim_api->joint_turns_component()};
    const bool has_turns = filled->plays == PLAYING_EVERYTHING;
    const cog_joint_turns turns = {.turns = {{.joint = "chest", .rotation = {0.2f, 0, 0, 0.9797959f},
                                              .space = COG_JOINT_SPACE_CHARACTER, .way = COG_JOINT_TURN_ADD,
                                              .weight = 1}}};
    const cog_joint_bind hand = {"hand.r"};
    for (uint32_t i = 0; i < count; i++) {
        cog_transform place = get_place(i);
        if (filled->is_out_of_view) place.position.x += 5000;
        cog_motion_state state = make_state(filled->plays, i);
        if (filled->morph && filled->morph->plays_face)
            state.motions[1] = (cog_motion_playing){.motion = face_motions[i], .body_part = COG_BODY_PART_MORPHS,
                                                    .end = COG_MOTION_LOOP, .weight = 1, .speed = 1};
        cog_entity held;
        ecs_api->command_buffer_create_entities(
            buffer, 1, components, (const void *const[]){&place, &(cog_node){0}, &hero_skeleton, &state, &turns},
            has_turns ? 5 : 4, &characters[i]);
        put_mesh(buffer, &ids[i], characters[i], filled->morph ? *filled->morph->mesh : mesh,
                 mesh_anim_api->skin_component(), &hero_skin);
        if (filled->holds_sword)
            put_mesh(buffer, &held, characters[i], mesh, mesh_anim_api->joint_bind_component(), &hand);
    }
}

// Things whose one moving part is a node: a windmill turns without end, and a chest was opened and is shut again. ids
// are the moving parts.
static void put_things(cog_command_buffer buffer, cog_entity *ids, uint32_t count, const scenario *filled) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        mesh_anim_api->skeleton_component(),
                                        mesh_anim_api->motion_state_component()};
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
        put_mesh(buffer, &ids[i], root, mesh, mesh_anim_api->joint_bind_component(), &hinge);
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

static const morphing face_morphing = {.mesh = &face_mesh, .plays_face = true},
                      changing_morphing = {.mesh = &crowd_mesh, .gives = GIVING_ALWAYS},
                      resting_morphing = {.mesh = &crowd_mesh, .gives = GIVING_ONCE};

static const scenario morph_scenarios[] = {
    {"faces, each playing a clip", FACE_COUNT, FACE_COUNT, put_characters, PLAYING_ONE, .morph = &face_morphing},
    {"in view, 2 weights changing", CROWD_COUNT, CROWD_COUNT, put_characters, PLAYING_ONE,
     .morph = &changing_morphing},
    {"standing still, 2 weights on", THING_COUNT, THING_COUNT, put_characters, PLAYING_HELD, .is_still = true,
     .morph = &resting_morphing},
};

// ---- a frame

static cog_scene scene;
static const scenario *shown;

static bool is_given(const scenario *filled, giving gives) {
    return filled->morph && filled->morph->gives == gives;
}

static void give_weights(void) {
    static uint32_t round;
    round++;
    for (uint32_t i = 0; i < shown->count; i++)
        for (uint32_t target = 0; target < GIVEN_COUNT; target++)
            mesh_anim_api->morph_set_weight(scene, characters[i], target_names[target],
                                            0.2f + (float)(round % 500) * 0.001f + (float)target * 0.1f);
}

static void render(void *, cog_gfx_texture target) {
    if (is_given(shown, GIVING_ALWAYS)) {
        const double began = core_api->get_time();
        give_weights();
        give_seconds = core_api->get_time() - began;
    }
    scene_api->update(scene);
    scene_api->render_forward(scene, target);
}

static void run_frame(void) {
    update_seconds = draw_seconds = give_seconds = 0;
    bent_count = given_count = moved_count = 0;
    platform_api->test_step();
}

// ---- the rows

typedef enum column {
    COLUMN_FRAME,
    COLUMN_UPDATE,
    COLUMN_DRAW,
    COLUMN_COUNT,
} column;

typedef struct spread {
    double least, median;
} spread;

static double times[COLUMN_COUNT][FRAME_COUNT], give_times[FRAME_COUNT]; // milliseconds

static void keep_frame(uint32_t frame) {
    times[COLUMN_FRAME][frame] = (update_seconds + draw_seconds) * 1e3;
    times[COLUMN_UPDATE][frame] = update_seconds * 1e3;
    times[COLUMN_DRAW][frame] = draw_seconds * 1e3;
    give_times[frame] = give_seconds * 1e3;
}

static int compare_times(const void *a, const void *b) {
    const double first = *(const double *)a, second = *(const double *)b;
    return (first > second) - (first < second);
}

static spread find_spread(double *sorted, uint32_t count) {
    qsort(sorted, count, sizeof *sorted, compare_times);
    return (spread){sorted[0], sorted[count / 2]};
}

static void print_row(uint32_t count, const char *name, const spread *columns, uint32_t column_count) {
    if (count) printf("%5u %-30s", count, name);
    else printf("%5s %-30s", "", name);
    for (uint32_t i = 0; i < column_count; i++) printf("  %7.3f %7.3f", columns[i].least, columns[i].median);
    printf("\n");
    fflush(stdout);
}

void print_single(const char *name, double *single, uint32_t count) {
    const spread found = find_spread(single, count);
    print_row(1, name, &found, 1);
}

// Prints the row of the frames kept, and leaves it in columns.
static void print_frames(uint32_t count, const char *name, spread columns[COLUMN_COUNT]) {
    for (int i = 0; i < COLUMN_COUNT; i++) columns[i] = find_spread(times[i], FRAME_COUNT);
    print_row(count, name, columns, COLUMN_COUNT);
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

// Whether the frame showed what it should.
static bool check_frame(const scenario *timed) {
    const uint32_t morph_count = timed->morph ? timed->count : 0;
    if (bent_count == timed->bent_count && moved_count == morph_count) return true;
    printf("%s: %u meshes bent and %u moved, not %u and %u\n", timed->name, bent_count, moved_count,
           timed->bent_count, morph_count);
    return false;
}

// A world with what begun puts there, drawn until all that is made in the background is.
static cog_world begin_scene(const scenario *begun, cog_entity *ids) {
    const cog_world world = make_world();
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    put_camera(buffer);
    begun->fill(buffer, ids, begun->count, begun);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    shown = begun;
    if (is_given(begun, GIVING_ONCE)) give_weights();
    for (int i = 0; i < WARM_UP_COUNT; i++) run_frame();
    return world;
}

static bool time_scene(const scenario *timed, spread columns[COLUMN_COUNT]) {
    cog_entity *ids = malloc(timed->count * sizeof *ids);
    const cog_world world = begin_scene(timed, ids);
    const uint64_t written_before = get_last_write(world, ids, timed->count);
    bool is_right = true;
    for (uint32_t i = 0; i < FRAME_COUNT && is_right; i++) {
        run_frame();
        keep_frame(i);
        is_right = check_frame(timed);
    }
    const bool is_written = get_last_write(world, ids, timed->count) != written_before;
    if (is_right && (is_written ? timed->is_still : timed->is_turning || is_given(timed, GIVING_ALWAYS))) {
        printf("%s: %s was written\n", timed->name, is_written ? "something" : "nothing");
        is_right = false;
    }
    if (is_right) print_frames(timed->count, timed->name, columns);
    free(ids);
    destroy_world(world);
    return is_right;
}

// Times a scene, and one with morph targets without them too, right after it.
static bool time_scenario(const scenario *timed) {
    spread with[COLUMN_COUNT], without[COLUMN_COUNT], added[COLUMN_COUNT];
    if (!time_scene(timed, with)) return false;
    if (!timed->morph) return true;
    const spread given = find_spread(give_times, FRAME_COUNT);
    scenario plain = *timed;
    plain.name = "  the same without targets";
    plain.morph = NULL;
    if (!time_scene(&plain, without)) return false;
    for (int i = 0; i < COLUMN_COUNT; i++)
        added[i] = (spread){with[i].least - without[i].least, with[i].median - without[i].median};
    print_row(0, "  what the targets add", added, COLUMN_COUNT);
    if (is_given(timed, GIVING_ALWAYS)) print_row(0, "  the calls that set them", &given, 1);
    return true;
}

static bool time_scenarios(const scenario *timed, size_t count) {
    for (size_t i = 0; i < count; i++)
        if (!time_scenario(&timed[i])) return false;
    return true;
}

// A motion that plays for the first time.
typedef struct first_play {
    const char *name;
    const scenario *on; // whose first character alone plays it
    const char *body_part;
    cog_motion (*create_motion)(int seed);
    int first_seed; // the motions with one below it play already
} first_play;

// The frame that begins with a motion's first play: its box made, beside what any frame has.
static void time_first_play(const first_play *timed) {
    scenario alone = *timed->on;
    alone.count = 1;
    cog_entity body;
    const cog_world world = begin_scene(&alone, &body);
    for (uint32_t i = 0; i < FRAME_COUNT; i++) {
        const cog_motion motion = timed->create_motion(timed->first_seed + (int)i);
        mesh_anim_api->motion_play(scene, characters[0], timed->body_part, motion, COG_MOTION_LOOP, 0);
        run_frame();
        keep_frame(i);
        mesh_anim_api->motion_destroy(motion);
    }
    spread columns[COLUMN_COUNT];
    print_frames(1, timed->name, columns);
    destroy_world(world);
}

static int run_scenarios(void *) {
    create_models();
    platform_api->on_render(render, NULL);
    printf("least and median ms\n%5s %-30s  %-15s  %-15s  %s\n", "count", "", "in a frame", "its update", "its draw");
    if (!time_scenarios(scenarios, sizeof scenarios / sizeof *scenarios)) return 1;
    // Only now, so that the scenes before are those of a game with no targets.
    create_targets();
    if (!time_scenarios(morph_scenarios, sizeof morph_scenarios / sizeof *morph_scenarios)) return 1;
    time_first_play(&(first_play){"a motion's first play", &scenarios[0], NULL, create_hero_motion,
                                  HERO_MOTION_COUNT});
    time_first_play(&(first_play){"the same, of a face's clip", &morph_scenarios[0], COG_BODY_PART_MORPHS,
                                  create_face_motion, FACE_COUNT});
    platform_api->on_render(NULL, NULL);
    return time_face_packing() ? 0 : 1;
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_gfx_default_font_register();
    cog_audio_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_gltf_loader_register();
    cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, begin_update, NULL);
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, begin_draw, NULL);
    cog_hook_subscribe(COG_SCENE_MOVE_VERTICES_HOOK, begin_draw, NULL);
    cog_mesh_anim_builtin_register();
    cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, end_update, NULL);
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, end_draw, NULL);
    cog_hook_subscribe(COG_SCENE_MOVE_VERTICES_HOOK, end_move, NULL);
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    mesh_anim_api = cog_mesh_anim_api_get();
    fs_api = cog_fs_api_get();
    return cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, run_scenarios, NULL);
}
