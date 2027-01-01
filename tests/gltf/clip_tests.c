// The clips of models (architecture.md, Models, Skeletons, skins and clips): which of a file's become motions, by which
// names, what is left out of them and what is said of it, where their joints stand and what their morph targets weigh.
// Each body is a child's, on headless.

#include "gltf/good_files.h"
#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <stddef.h>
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

// A file of those nodes, and skins where nodes_and_skins has them.
#define MODEL_OF(nodes_and_skins, clips)                                                                               \
    "{\"asset\": {\"version\": \"2.0\"}, \"extensionsUsed\": [\"KHR_animation_pointer\"], " nodes_and_skins          \
    ", \"animations\": [" clips "], \"accessors\": ["                                                                  \
    FLOATS("0", "3", "SCALAR") ", " FLOATS("12", "3", "VEC3") ", " FLOATS("0", "2", "SCALAR") ", "                     \
    FLOATS("48", "6", "VEC3") ", {\"bufferView\": 0, \"byteOffset\": 120, \"componentType\": 5122, \"count\": 2, "     \
    "\"type\": \"VEC4\", \"normalized\": true}, " FLOATS("136", "3", "SCALAR") ", " FLOATS("148", "2", "VEC3")         \
    "], \"bufferViews\": [{\"buffer\": 0, \"byteLength\": 172}], "                                                     \
    "\"buffers\": [{\"byteLength\": 172, \"uri\": \"data.bin\"}]}"

// A character of two joints, with a lamp beside them.
#define MODEL(clips)                                                                                                   \
    MODEL_OF("\"nodes\": [{\"name\": \"Hero\", \"children\": [1, 3]}, {\"name\": \"hips\", \"children\": [2]}, "       \
             "{\"name\": \"hand\"}, {\"name\": \"Lamp\"}], \"skins\": [{\"joints\": [1, 2]}]", clips)

#define LINE SAMPLER(TIMES, MOVES, "LINEAR")

static const char clips_text[] = MODEL(
    // The character itself moves too, by a line of its own.
    CLIP(NAME("Walk"), CHANNEL("0", "0", "translation") ", " CHANNEL("0", "1", "translation"), LINE) ", "
    CLIP("", CHANNEL("0", "1", "translation"), SAMPLER(TIMES, MOVES, "STEP")) ", "
    CLIP(NAME("Walk"), CHANNEL("0", "2", "translation"), SAMPLER(TWO_TIMES, CURVE, "CUBICSPLINE")) ", "
    CLIP(NAME("Turn"), CHANNEL("0", "2", "rotation"), SAMPLER(TWO_TIMES, TURNS, "LINEAR")) ", "
    CLIP(NAME("Glow"), CHANNEL("0", "3", "translation") ", " POINTER, LINE) ", "
    CLIP(NAME("Bent"),
         CHANNEL("1", "1", "translation") ", " CHANNEL("0", "2", "translation") ", " CHANNEL("0", "2", "translation")
         ", " CHANNEL("2", "2", "scale"),
         LINE ", " SAMPLER(FALLING_TIMES, MOVES, "LINEAR") ", " SAMPLER(TWO_TIMES, ENDLESS_MOVES, "LINEAR")));

// A clip of the character's joints in a file that brings a body along: of its meshes one's data and its image are in
// files that are not there, and of another's indices one is past its vertices. It has a lamp on a bone too.
static const char library_text[] =
    "{\"asset\": {\"version\": \"2.0\"}, \"extensionsUsed\": [\"KHR_lights_punctual\", \"KHR_materials_sheen\"], "
    "\"extensions\": {\"KHR_lights_punctual\": {\"lights\": [{\"type\": \"point\", \"intensity\": 5}]}}, "
    "\"nodes\": [{\"name\": \"Rig\", \"children\": [1, 3, 4]}, {\"name\": \"hips\", \"children\": [2, 5]}, "
    "{\"name\": \"hand\", \"mesh\": 1}, {\"name\": \"Body\", \"mesh\": 0, \"skin\": 0}, {\"name\": \"Empty\"}, "
    "{\"name\": \"Lamp\", \"extensions\": {\"KHR_lights_punctual\": {\"light\": 0}}}], "
    "\"skins\": [{\"joints\": [1, 2]}], \"animations\": ["
    CLIP(NAME("Wave"), CHANNEL("0", "1", "translation"), SAMPLER("0", "1", "LINEAR")) "], "
    "\"meshes\": [{\"primitives\": [{\"attributes\": {\"POSITION\": 2, \"JOINTS_0\": 3, \"WEIGHTS_0\": 4}, "
    "\"material\": 0}]}, {\"primitives\": [{\"attributes\": {\"POSITION\": 1}, \"indices\": 5}]}], "
    "\"materials\": [{\"name\": \"Skin\", \"pbrMetallicRoughness\": {\"baseColorTexture\": {\"index\": 0}}}], "
    "\"textures\": [{\"source\": 0}], \"images\": [{\"uri\": \"skin.png\"}], "
    "\"accessors\": [" FLOATS("0", "3", "SCALAR") ", " FLOATS("12", "3", "VEC3")
    ", {\"bufferView\": 1, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}, "
    "{\"bufferView\": 1, \"componentType\": 5121, \"count\": 3, \"type\": \"VEC4\"}, "
    "{\"bufferView\": 1, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC4\"}, "
    "{\"bufferView\": 0, \"componentType\": 5125, \"count\": 3, \"type\": \"SCALAR\"}], "
    "\"bufferViews\": [{\"buffer\": 0, \"byteLength\": 172}, {\"buffer\": 1, \"byteLength\": 48}], "
    "\"buffers\": [{\"byteLength\": 172, \"uri\": \"data.bin\"}, {\"byteLength\": 48, \"uri\": \"body.bin\"}]}";

static const char library_traits[] =
    "{\"motions_only\": true, \"light_scale\": 1, \"materials\": {\"Skin\": {\"shader\": \"skin.wgsl\"}}}";

const char *get_library_text(void) {
    return library_text;
}

const char *get_library_traits(void) {
    return library_traits;
}

const char *get_clips_text(void) {
    return clips_text;
}

cog_bytes get_clips_data(void) {
    return (cog_bytes){&keys, sizeof keys};
}

static const char *file_text; // of the model loaded, whatever its id

static char asked_paths[256]; // the library's file and those beside it, in the order they were read

static cog_bytes get_library_file(const char *path) {
    const size_t used = strlen(asked_paths);
    snprintf(asked_paths + used, sizeof asked_paths - used, "%s ", path);
    if (strstr(path, "data.bin")) return get_clips_data();
    const char *text = strstr(path, ".gltf.traits") ? library_traits : strstr(path, ".gltf") ? library_text : nullptr;
    return text ? (cog_bytes){text, strlen(text)} : (cog_bytes){};
}

static cog_bytes get_face_file(const char *path);

static cog_bytes get_file(const char *path) {
    if (strncmp(path, "face/", 5) == 0) return get_face_file(path);
    if (strncmp(path, "library/", 8) == 0) return get_library_file(path);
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

static cog_world world;
static cog_scene scene;
static cog_entity hero;

static cog_entity create_copy(cog_prefab prefab) {
    cog_entity root = {};
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1, .roots = &root});
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return root;
}

static void create_hero(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    hero = create_copy(ecs_api->prefab_get("hero.gltf"));
}

// Plays the motion of that name from its start, and half a second of it.
static void play(const char *name) {
    char id[64];
    snprintf(id, sizeof id, "hero.gltf#motion/%s", name);
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, mesh_anim_api->motion_get(id), COG_MOTION_HOLD, 0));
    platform_api->test_step();
    scene_api->update(scene);
}

static cog_transform get_place(const char *joint) {
    cog_transform place;
    if (!mesh_anim_api->joint_get_transform(scene, hero, joint, COG_JOINT_SPACE_PARENT, &place))
        place.position.x = NAN;
    return place;
}

static void check_motions(void) {
    file_text = clips_text;
    settle("hero.gltf");
    CHECK_EQ_STR(
        "\"hero.gltf\": its clips move what KHR_animation_pointer names, which cog does not read, left out\n"
        "\"hero.gltf\": animations[0] \"Walk\" moves nodes[0] \"Hero\", the root, whose place is the game's, so that "
        "is left out: what is to move goes below an empty\n"
        "\"hero.gltf\": animations[2] \"Walk\": a clip before it has that name too, so this one is "
        "\"hero.gltf#motion/2\"\n"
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
    play("Glow"); // a lamp beside the bones, which no other clip moves
    CHECK_EQ_FLOAT(1.5, get_place("Lamp").position.x, 1e-6);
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

// ---- a file whose clips move plain nodes

// A chest with no skin, whose lid stands 3 above it, with a ring on the lid that moves with it.
static const char chest_text[] = MODEL_OF(
    "\"nodes\": [{\"name\": \"Chest\", \"children\": [1]}, {\"name\": \"Lid\", \"translation\": [0, 3, 0], "
    "\"children\": [2]}, {\"name\": \"Ring\"}]",
    CLIP(NAME("Open"), CHANNEL("0", "1", "translation") ", " CHANNEL("0", "2", "translation"), LINE));

static cog_transform read_transform(cog_entity entity) {
    const cog_transform *held = ecs_api->entity_read(world, entity, scene_api->transform_component());
    return held ? *held : (cog_transform){{NAN, NAN, NAN}};
}

// The version of the column that entity's transform is in, which a write raises.
static uint64_t get_transform_version(cog_entity entity) {
    const cog_record *record = cog_world_record(ecs_api->world_head(world, nullptr), entity);
    return cog_record_version(record, scene_api->transform_component());
}

static void check_chest(void) {
    file_text = chest_text;
    settle("hero.gltf");
    create_hero();
    const cog_entity lid = scene_api->node_get_first_child(world, hero);
    const cog_entity ring = scene_api->node_get_first_child(world, lid);
    scene_api->update(scene);
    CHECK_EQ_FLOAT(3, read_transform(lid).position.y, 0);
    play("Open");
    CHECK_EQ_FLOAT(1.5, read_transform(lid).position.x, 1e-6);
    CHECK_EQ_FLOAT(0, read_transform(lid).position.y, 1e-6);
    CHECK_EQ_FLOAT(1.5, read_transform(ring).position.x, 1e-6);
    CHECK_EQ_FLOAT(3, scene_api->entity_world_transform(world, ring).m[12], 1e-6);
    // Open, it holds, and is written no more.
    for (int i = 0; i < 5; i++) {
        platform_api->test_step();
        scene_api->update(scene);
    }
    CHECK_EQ_FLOAT(4, read_transform(lid).position.x, 1e-6);
    const uint64_t version = get_transform_version(lid);
    platform_api->test_step();
    scene_api->update(scene);
    CHECK_EQ_UINT(version, get_transform_version(lid));
}

TEST_CHILD(opens_a_chest) {
    run(check_chest);
}

TEST(a_chests_lid_opens_and_holds_with_what_moves_on_it_and_is_written_no_more) {
    CHECK_CHILD_PASSED(opens_a_chest);
}

// ---- a file loaded for its motions alone

static void check_motions_alone(void) {
    settle("library/moves.gltf");
    CHECK_EQ_STR("", logged);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("library/moves.gltf"));
    CHECK(strstr(asked_paths, "library/data.bin "));
    CHECK(!strstr(asked_paths, "body.bin"));
    CHECK(!strstr(asked_paths, "skin."));

    file_text = clips_text;
    settle("hero.gltf");
    create_hero();
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr,
                                     mesh_anim_api->motion_get("library/moves.gltf#motion/Wave"),
                                     COG_MOTION_HOLD, 0));
    platform_api->test_step();
    scene_api->update(scene);
    CHECK_EQ_FLOAT(1.5, get_place("hips").position.x, 1e-6);

    const cog_prefab prefab = ecs_api->prefab_get("library/moves.gltf");
    const cog_entity rig = create_copy(prefab);
    const cog_skeleton *skeleton = ecs_api->entity_read(world, rig, mesh_anim_api->skeleton_component());
    CHECK(skeleton);
    CHECK_EQ_UINT(mesh_anim_api->skeleton_get("library/moves.gltf#skeleton/0").id, skeleton->id);
    CHECK(!ecs_api->entity_read(world, rig, scene_api->mesh_component()));
    CHECK(!scene_api->node_get_first_child(world, rig).index);
}

TEST_CHILD(loads_motions_alone) {
    run(check_motions_alone);
}

TEST(a_file_loaded_for_its_motions_alone_reads_nothing_of_its_body_and_plays_on_another_character) {
    CHECK_CHILD_PASSED(loads_motions_alone);
}

// ---- clips that move morph targets

static const struct {
    float times[2];
    float head[2][3], teeth[2][3], jaw_curve[2][3][3]; // a number for each of a mesh's targets
    uint8_t steps[2][3];
} face = {
    .times = {0, 1},
    .head = {{0.25f, 0, 0.5f}, {0.25f, 3, 0.5f}}, // the first stays at its default
    .teeth = {{0, 0, 0.5f}, {0, 1, 0.5f}},
    .jaw_curve = {{{0}, {0.25f}, {0, 2, 0}}, {{0}, {0.25f, 1, 0}, {0}}},
    .steps = {{0, 51, 0}, {0, 255, 0}},
};
static_assert(offsetof(typeof(face), steps) == 128 && sizeof face == 136);

#define NUMBERS(at, count, type, more)                                                                                 \
    "{\"bufferView\": 0, \"byteOffset\": " at ", \"componentType\": " type ", \"count\": " count                       \
    ", \"type\": \"SCALAR\"" more "}"

// A character of a joint, with a head and its teeth, each of three targets, two of which have the same names, and a
// flag that has none.
#define FACE(clips)                                                                                                    \
    "{\"asset\": {\"version\": \"2.0\"}, \"nodes\": [{\"children\": [1, 2, 3, 4]}, {\"name\": \"hips\"}, " \
    "{\"name\": \"Head\", \"mesh\": 0, \"weights\": [0.25, 0, 0]}, {\"name\": \"Teeth\", \"mesh\": 1}, {}], "          \
    "\"skins\": [{\"joints\": [1]}], \"meshes\": ["                                                                    \
    "{\"primitives\": [{\"attributes\": {\"POSITION\": 5}, \"targets\": [{}, {}, {}]}], "                            \
    "\"extras\": {\"targetNames\": [\"Smile\", \"Jaw\", \"Blink\"]}}, "                                                \
    "{\"primitives\": [{\"attributes\": {\"POSITION\": 5}, \"targets\": [{}, {}, {}]}], "                            \
    "\"extras\": {\"targetNames\": [\"Tongue\", \"Jaw\", \"Blink\"]}}], \"animations\": [" clips "], "                 \
    "\"accessors\": [" NUMBERS("0", "2", "5126", "") ", " NUMBERS("8", "6", "5126", "") ", "                           \
    NUMBERS("32", "6", "5126", "") ", " NUMBERS("56", "18", "5126", "") ", "                                           \
    NUMBERS("128", "6", "5121", ", \"normalized\": true")                                                              \
    ", {\"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}], "                                                 \
    "\"bufferViews\": [{\"buffer\": 0, \"byteLength\": 136}], "                                                        \
    "\"buffers\": [{\"byteLength\": 136, \"uri\": \"data.bin\"}]}"

#define WEIGHTS(sampler, node) CHANNEL(sampler, node, "weights")

static const char face_text[] = FACE(
    CLIP(NAME("Talk"), WEIGHTS("0", "2") ", " WEIGHTS("1", "3") ", " WEIGHTS("0", "4"),
         SAMPLER("0", "1", "LINEAR") ", " SAMPLER("0", "2", "LINEAR")) ", "
    CLIP(NAME("Snap"), WEIGHTS("0", "2") ", " WEIGHTS("0", "3"), SAMPLER("0", "4", "STEP")) ", "
    CLIP(NAME("Yawn"), WEIGHTS("0", "2"), SAMPLER("0", "3", "CUBICSPLINE")));

const char *get_face_text(void) {
    return face_text;
}

cog_bytes get_face_data(void) {
    return (cog_bytes){&face, sizeof face};
}

// The head of FACE alone in its file, with no skeleton, which one clip moves and another keeps as it is.
static const char lone_text[] =
    "{\"asset\": {\"version\": \"2.0\"}, \"nodes\": [{\"mesh\": 0}], \"meshes\": ["
    "{\"primitives\": [{\"attributes\": {\"POSITION\": 3}, \"targets\": [{}, {}, {}]}], "
    "\"weights\": [0.25, 0, 0.5], \"extras\": {\"targetNames\": [\"Smile\", \"Jaw\", \"Blink\"]}}], "
    "\"animations\": ["
    CLIP(NAME("Talk"), WEIGHTS("0", "0"), SAMPLER("0", "1", "LINEAR")) ", "
    CLIP(NAME("Still"), WEIGHTS("0", "0"), SAMPLER("4", "2", "LINEAR"))
    "], \"accessors\": [" NUMBERS("0", "2", "5126", "") ", " NUMBERS("8", "6", "5126", "") ", "
    NUMBERS("8", "3", "5126", "") ", {\"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}, "
    NUMBERS("0", "1", "5126", "") "], "
    "\"bufferViews\": [{\"buffer\": 0, \"byteLength\": 136}], "
    "\"buffers\": [{\"byteLength\": 136, \"uri\": \"data.bin\"}]}";

// face/hero.gltf, face/moves.gltf, which is loaded for its motions alone, and face/lone.gltf.
static cog_bytes get_face_file(const char *path) {
    if (strstr(path, "data.bin")) return get_face_data();
    const char *text = !strstr(path, ".traits") ? strstr(path, "lone") ? lone_text : face_text
                       : strstr(path, "moves")  ? "{\"motions_only\": true}"
                                                : nullptr;
    return text ? (cog_bytes){text, strlen(text)} : (cog_bytes){};
}

// Plays the motion of that id on the hero's whole body from its start, and half a second of it.
static void play_face(const char *id) {
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, mesh_anim_api->motion_get(id), COG_MOTION_HOLD, 0));
    platform_api->test_step();
    scene_api->update(scene);
}

static float get_weight(const char *target) {
    float weight;
    return mesh_anim_api->morph_get_weight(scene, hero, target, &weight) ? weight : NAN;
}

static void check_face(void) {
    settle("face/hero.gltf");
    CHECK_EQ_STR("\"face/hero.gltf\": animations[0] \"Talk\" moves morph target \"Jaw\" in one way on nodes[2] "
                 "\"Head\" and in another on nodes[3] \"Teeth\", the first of 1 such, each of which goes the first way "
                 "on both\n"
                 "\"face/hero.gltf\": animations[0] \"Talk\": channels[2] moves the morph targets of a node that has "
                 "none, the first of 1 left out",
                 logged);
    settle("face/moves.gltf");
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    hero = create_copy(ecs_api->prefab_get("face/hero.gltf"));
    static const char *const talks[] = {"face/hero.gltf#motion/Talk", "face/moves.gltf#motion/Talk"};
    for (uint32_t i = 0; i < 2; i++) {
        play_face(talks[i]);
        CHECK_EQ_FLOAT(1.5, get_weight("Jaw"), 1e-6);
        CHECK_EQ_FLOAT(0.5, get_weight("Blink"), 1e-6);
        CHECK_EQ_FLOAT(0.25, get_weight("Smile"), 0);
        play_face("face/hero.gltf#motion/Snap");
        CHECK_EQ_FLOAT(0.2, get_weight("Jaw"), 1e-6);
        CHECK_EQ_FLOAT(0, get_weight("Smile"), 1e-6); // held apart from its default
        CHECK_EQ_FLOAT(0, get_weight("Blink"), 0);
    }
    play_face("face/hero.gltf#motion/Yawn"); // a curve, which a line would have at 0.5
    CHECK_EQ_FLOAT(0.75, get_weight("Jaw"), 1e-6);
    // Over one that holds what it leaves at its default, on a part of the body, it shows what is below.
    play_face("face/hero.gltf#motion/Snap");
    CHECK(mesh_anim_api->motion_play(scene, hero, "hips", mesh_anim_api->motion_get(talks[0]), COG_MOTION_HOLD, 0));
    platform_api->test_step();
    CHECK_EQ_FLOAT(0, get_weight("Smile"), 1e-6);
    CHECK_EQ_FLOAT(0.5, get_weight("Blink"), 1e-6);
}

TEST_CHILD(plays_a_files_weights) {
    run(check_face);
}

TEST(a_files_clips_move_its_morph_targets_by_name_without_those_that_stay_at_their_default) {
    CHECK_CHILD_PASSED(plays_a_files_weights);
}

static void check_lone_head(void) {
    settle("face/lone.gltf");
    settle("face/hero.gltf");
    CHECK(!strstr(logged, "lone"));
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    hero = create_copy(ecs_api->prefab_get("face/lone.gltf"));
    play_face("face/lone.gltf#motion/Talk");
    CHECK_EQ_FLOAT(1.5, get_weight("Jaw"), 1e-6);
    play_face("face/hero.gltf#motion/Snap");
    CHECK_EQ_FLOAT(0.2, get_weight("Jaw"), 1e-6);
    // The search for the game's weights ends at it, though it stands below a character of joints.
    const cog_entity body = create_copy(ecs_api->prefab_get("face/hero.gltf"));
    scene_api->node_set_parent(world, hero, body);
    CHECK(mesh_anim_api->morph_set_weight(scene, body, "Jaw", 8));
    CHECK_EQ_FLOAT(0.2, get_weight("Jaw"), 1e-6);
    CHECK(mesh_anim_api->morph_set_weight(scene, hero, "Jaw", 4));
    CHECK_EQ_FLOAT(4, get_weight("Jaw"), 0);
    // What moves nothing fits any character too, and shows each mesh's own.
    *logged = '\0';
    hero = body;
    CHECK(mesh_anim_api->morph_clear_weight(scene, hero, nullptr));
    play_face("face/lone.gltf#motion/Still");
    CHECK_EQ_FLOAT(0, get_weight("Jaw"), 0);
    CHECK_EQ_FLOAT(0, get_place("hips").position.x, 0);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(plays_a_lone_head) {
    run(check_lone_head);
}

TEST(a_head_with_no_skeleton_in_its_file_is_a_character_that_plays_its_clips_and_anothers) {
    CHECK_CHILD_PASSED(plays_a_lone_head);
}

// ---- a name the file has not

#define LACKED "\"hero.gltf#motion/Wlak\" holds no motion: \"hero.gltf\" has #motion/1, #motion/2, #motion/Bent, "     \
               "#motion/Glow, #motion/Turn, #motion/Walk"

static void check_lacked(void) {
    file_text = clips_text;
    core_api->set_log_level(COG_LOG_ERROR);
    // Asked for before the file is there, twice, and once for one it has.
    const cog_motion lacked = mesh_anim_api->motion_get("hero.gltf#motion/Wlak");
    mesh_anim_api->motion_get("hero.gltf#motion/Wlak");
    mesh_anim_api->motion_get("hero.gltf#motion/Walk");
    settle("hero.gltf");
    platform_api->test_step();
    platform_api->test_step();
    CHECK_EQ_STR(LACKED, logged);
    // And after.
    mesh_anim_api->motion_get("hero.gltf#motion/Wlak");
    CHECK_EQ_STR("mesh_anim_api->motion_get: " LACKED, core_api->get_last_error());
    create_hero();
    CHECK(!mesh_anim_api->motion_play(scene, hero, nullptr, lacked, COG_MOTION_HOLD, 0));
    CHECK_EQ_STR("mesh_anim_api->motion_play: " LACKED, core_api->get_last_error());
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
    {FACE(CLIP("", WEIGHTS("0", "2"), SAMPLER("0", "5", "LINEAR"))),
     ": its values are no SCALAR of floats, or of what stands for them"},
    {FACE(CLIP("", WEIGHTS("0", "2"), SAMPLER("0", "1", "CUBICSPLINE"))),
     " has 2 times, and 6 values for 3 morph targets"},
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
