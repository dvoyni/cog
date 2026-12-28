// The clips of models (architecture.md, Models, Skeletons, skins and clips): which of a file's become motions, by which
// names, what is left out of them and what is said of it, and where their joints stand. Each body is a child's, on
// headless.

#include "gltf/good_files.h"
#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- the file

static const struct {
    float times[3];
    float moves[3][3];
    float curve[2][3][3]; // for each key a tangent, the value and a tangent
    int16_t turns[2][4];
    float falling_times[3];
    float endless_moves[2][3];
} keys = {
    .times = {0, 1, 2},
    .moves = {{1, 0, 0}, {2, 0, 0}, {4, 0, 0}},
    .curve = {{{0}, {0}, {2, 0, 0}}, {{0}, {1, 0, 0}, {0}}},
    .turns = {{0, 0, 0, 32767}, {0, 0, 32767, 0}},
    .falling_times = {0, 2, 1},
    .endless_moves = {{0, 0, 0}, {INFINITY, 0, 0}},
};

static_assert(sizeof keys == 172);

#define FLOATS(at, count, type)                                                                                        \
    "{\"bufferView\": 0, \"byteOffset\": " at ", \"componentType\": 5126, \"count\": " count ", \"type\": \"" type "\"}"

// The accessors, as a sampler names them.
#define TIMES "0"
#define MOVES "1"
#define TWO_TIMES "2"
#define CURVE "3"
#define TURNS "4"
#define FALLING_TIMES "5"
#define ENDLESS_MOVES "6"

#define SAMPLER(times, values, way)                                                                                    \
    "{\"input\": " times ", \"output\": " values ", \"interpolation\": \"" way "\"}"
#define CHANNEL(sampler, node, path)                                                                                   \
    "{\"sampler\": " sampler ", \"target\": {\"node\": " node ", \"path\": \"" path "\"}}"
#define CLIP(name, channels, samplers) "{" name "\"channels\": [" channels "], \"samplers\": [" samplers "]}"
#define NAME(name) "\"name\": \"" name "\", "
#define POINTER                                                                                                        \
    "{\"sampler\": 0, \"target\": {\"path\": \"pointer\", \"extensions\": {\"KHR_animation_pointer\": "                \
    "{\"pointer\": \"/nodes/3/scale\"}}}}"

// A character of two joints, with a lamp beside them.
#define MODEL(clips)                                                                                                   \
    "{\"asset\": {\"version\": \"2.0\"}, \"extensionsUsed\": [\"KHR_animation_pointer\"], \"nodes\": ["                \
    "{\"name\": \"Hero\", \"children\": [1, 3]}, {\"name\": \"hips\", \"children\": [2]}, {\"name\": \"hand\"}, "      \
    "{\"name\": \"Lamp\"}], \"skins\": [{\"joints\": [1, 2]}], \"animations\": [" clips "], \"accessors\": ["          \
    FLOATS("0", "3", "SCALAR") ", " FLOATS("12", "3", "VEC3") ", " FLOATS("0", "2", "SCALAR") ", "                     \
    FLOATS("48", "6", "VEC3") ", {\"bufferView\": 0, \"byteOffset\": 120, \"componentType\": 5122, \"count\": 2, "     \
    "\"type\": \"VEC4\", \"normalized\": true}, " FLOATS("136", "3", "SCALAR") ", " FLOATS("148", "2", "VEC3")         \
    "], \"bufferViews\": [{\"buffer\": 0, \"byteLength\": 172}], "                                                     \
    "\"buffers\": [{\"byteLength\": 172, \"uri\": \"data.bin\"}]}"

#define LINE SAMPLER(TIMES, MOVES, "LINEAR")

static const char clips_text[] = MODEL(
    // The character itself moves too, by a line of its own.
    CLIP(NAME("Walk"), CHANNEL("0", "0", "translation") ", " CHANNEL("0", "1", "translation"), LINE) ", "
    CLIP("", CHANNEL("0", "1", "translation"), SAMPLER(TIMES, MOVES, "STEP")) ", "
    CLIP(NAME("Walk"), CHANNEL("0", "2", "translation"), SAMPLER(TWO_TIMES, CURVE, "CUBICSPLINE")) ", "
    CLIP(NAME("Turn"), CHANNEL("0", "2", "rotation"), SAMPLER(TWO_TIMES, TURNS, "LINEAR")) ", "
    CLIP(NAME("Glow"), CHANNEL("0", "3", "translation") ", " CHANNEL("0", "1", "weights") ", " POINTER, LINE) ", "
    CLIP(NAME("Bent"),
         CHANNEL("1", "1", "translation") ", " CHANNEL("0", "2", "translation") ", " CHANNEL("0", "2", "translation")
         ", " CHANNEL("2", "2", "scale"),
         LINE ", " SAMPLER(FALLING_TIMES, MOVES, "LINEAR") ", " SAMPLER(TWO_TIMES, ENDLESS_MOVES, "LINEAR")));

const char *get_clips_text(void) {
    return clips_text;
}

cog_bytes get_clips_data(void) {
    return (cog_bytes){&keys, sizeof keys};
}

static const char *file_text; // of the model loaded, whatever its id

static cog_bytes get_file(const char *path) {
    if (strstr(path, "data.bin")) return get_clips_data();
    return strstr(path, ".traits") ? (cog_bytes){} : (cog_bytes){file_text, strlen(file_text)};
}

// ---- running

static char logged[1024];

static void keep_log(void *, cog_log_level, const char *text) {
    const size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

static void settle(const char *id) {
    core_api->resources_load(&id, 1);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
}

static int run_body(void *checks) {
    mount_file_bytes(get_file);
    core_api->on_log(keep_log, nullptr);
    core_api->set_log_level(COG_LOG_INFO);
    ((void (*)(void))checks)();
    return 0;
}

// Runs checks in a loop whose steps are half a second long.
static void run(void (*checks)(void)) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true, .frame_time = 0.5f}, run_body, (void *)checks));
}

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// ---- the motions

static cog_scene scene;
static cog_entity hero;

static void create_hero(void) {
    const cog_world world = ecs_api->world_create();
    scene = scene_api->create(world);
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = ecs_api->prefab_get("hero.gltf"), .count = 1, .roots = &hero});
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

// Plays the motion of that name from its start, and half a second of it.
static void play(const char *name) {
    char id[64];
    snprintf(id, sizeof id, "hero.gltf#motion/%s", name);
    CHECK(skeletal_anim_api->motion_play(scene, hero, nullptr, skeletal_anim_api->motion_get(id), COG_MOTION_HOLD, 0));
    platform_api->test_step();
    scene_api->update(scene);
}

static cog_transform get_place(const char *joint) {
    cog_transform place;
    if (!skeletal_anim_api->joint_get_transform(scene, hero, joint, COG_JOINT_SPACE_PARENT, &place))
        place.position.x = NAN;
    return place;
}

static void check_motions(void) {
    file_text = clips_text;
    settle("hero.gltf");
    CHECK_EQ_STR(
        "\"hero.gltf\": its clips move morph targets and what KHR_animation_pointer names, which cog does not read, "
        "left out\n"
        "\"hero.gltf\": its clips move nodes that are no joints, nodes[3] \"Lamp\" the first of 1, which cog "
        "leaves at rest\n"
        "\"hero.gltf\": animations[2] \"Walk\": a clip before it has that name too, so this one is "
        "\"hero.gltf#motion/2\"\n"
        "\"hero.gltf\": animations[0] \"Walk\" moves nodes[0] \"Hero\", the character itself, whose place is the "
        "game's, so that is left out: what is to move goes below an empty\n"
        "\"hero.gltf\": animations[5] \"Bent\": channels[0] has times that do not rise, the first of 3 left out",
        logged);
    create_hero();
    play("Walk");
    CHECK_EQ_FLOAT(1.5, get_place("hips").position.x, 1e-6);
    play("1"); // that steps
    CHECK_EQ_FLOAT(1, get_place("hips").position.x, 1e-6);
    play("2"); // a curve, which a line would have at 0.5
    CHECK_EQ_FLOAT(0.75, get_place("hand").position.x, 1e-6);
    play("Turn"); // half of half a turn
    CHECK_EQ_FLOAT(0.70710678, get_place("hand").rotation.z, 1e-4);
    play("Bent"); // what is right of it
    CHECK_EQ_FLOAT(1.5, get_place("hand").position.x, 1e-6);
    CHECK_EQ_FLOAT(0, get_place("hips").position.x, 0);
}

TEST_CHILD(plays_a_files_clips) {
    run(check_motions);
}

TEST(a_files_clips_are_motions_by_their_names_without_what_cog_cannot_play) {
    CHECK_CHILD_PASSED(plays_a_files_clips);
}

// ---- a name the file has not

#define LACKED "\"hero.gltf#motion/Wlak\" holds no motion: \"hero.gltf\" has #motion/1, #motion/2, #motion/Bent, "     \
               "#motion/Turn, #motion/Walk"

static void check_lacked(void) {
    file_text = clips_text;
    core_api->set_log_level(COG_LOG_ERROR);
    // Asked for before the file is there, twice, and once for one it has.
    const cog_motion lacked = skeletal_anim_api->motion_get("hero.gltf#motion/Wlak");
    skeletal_anim_api->motion_get("hero.gltf#motion/Wlak");
    skeletal_anim_api->motion_get("hero.gltf#motion/Walk");
    settle("hero.gltf");
    platform_api->test_step();
    platform_api->test_step();
    CHECK_EQ_STR(LACKED, logged);
    // And after.
    skeletal_anim_api->motion_get("hero.gltf#motion/Wlak");
    CHECK_EQ_STR("skeletal_anim_api->motion_get: " LACKED, core_api->get_last_error());
    create_hero();
    CHECK(!skeletal_anim_api->motion_play(scene, hero, nullptr, lacked, COG_MOTION_HOLD, 0));
    CHECK_EQ_STR("skeletal_anim_api->motion_play: " LACKED, core_api->get_last_error());
}

TEST_CHILD(asks_for_what_is_not_there) {
    run(check_lacked);
}

TEST(a_motion_a_file_has_not_is_an_error_that_lists_those_it_has) {
    CHECK_CHILD_PASSED(asks_for_what_is_not_there);
}

// ---- broken files

static const struct {
    const char *text, *problem;
} broken_files[] = {
    {MODEL(CLIP("", CHANNEL("0", "4", "scale"), LINE)), "names no node"},
    {MODEL(CLIP("", CHANNEL("1", "1", "scale"), LINE)), "names no sampler"},
    {MODEL(CLIP("", CHANNEL("0", "1", "scale"), SAMPLER("7", MOVES, "LINEAR"))),
     ": its sampler's input names no accessor"},
    {MODEL(CLIP("", CHANNEL("0", "1", "scale"), SAMPLER(MOVES, MOVES, "LINEAR"))), ": its times are no floats"},
    {MODEL(CLIP("", CHANNEL("0", "1", "rotation"), LINE)),
     ": its values are no VEC4 of floats, or of what stands for them"},
    {MODEL(CLIP("", CHANNEL("0", "1", "scale"), SAMPLER(TWO_TIMES, MOVES, "LINEAR"))), " has 2 times, and 3 values"},
};

static void check_broken_files(void) {
    for (uint32_t i = 0; i < sizeof broken_files / sizeof *broken_files; i++) {
        char id[32], expected[160];
        snprintf(id, sizeof id, "broken/%u.gltf", i);
        const char *problem = broken_files[i].problem;
        snprintf(expected, sizeof expected, "\"%s\": animations[0].channels[0]%s%s", id,
                 *problem == ':' || *problem == ' ' ? "" : " ", problem);
        file_text = broken_files[i].text;
        *logged = '\0';
        settle(id);
        CHECK_EQ_STR(expected, logged);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(id));
    }
}

TEST_CHILD(loads_broken_clips) {
    run(check_broken_files);
}

TEST(a_file_whose_clip_names_what_is_not_there_fails) {
    CHECK_CHILD_PASSED(loads_broken_clips);
}
