// The skeletons and the skins of models (architecture.md, Models, Skeletons, skins and clips): which nodes of a file
// become joints, by a skin or by a clip, which one the character, what stands below it and hangs on its joints, what
// its skins are made of, and what a broken skin gets. Each body is a child's, on headless.

#include "gltf/good_files.h"
#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- the files

// A triangle whose vertices follow joints 0 and 1 of a skin, one of them both, and the joints' matrices.
typedef struct bent_triangle {
    float positions[3][3], other_positions[3][3];
    float weights[3][4];
    float inverse_binds[2][16];
    uint8_t joints[3][4];
} bent_triangle;

static const bent_triangle data = {
    .positions = {{0, 0, 0}, {2, 0, 0}, {0, 3, 0}},
    .other_positions = {{0, 0, 7}, {2, 0, 0}, {0, 3, 0}},
    .weights = {{1, 0, 0, 0}, {0.5f, 0.5f, 0, 0}, {1, 0, 0, 0}},
    .inverse_binds = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1},
                      {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 1}},
    .joints = {{0, 200, 200, 200}, {0, 1, 200, 200}, {0, 0, 0, 0}}, // no joint is read where the weight is 0
};

static_assert(sizeof data == 260);

#define BENT(positions) "{\"attributes\": {\"POSITION\": " positions ", \"JOINTS_0\": 2, \"WEIGHTS_0\": 3}}"

// Meshes 0 and 1 are bent, the second by two primitives, and 2 is not.
#define MODEL_WITH(more_meshes, joint_count, matrix_count, fields)                                                     \
    "{\"asset\": {\"version\": \"2.0\"}, \"meshes\": [{\"primitives\": [" BENT("0") "]}, "                             \
    "{\"primitives\": [" BENT("0") ", " BENT("1") "]}, {\"primitives\": [{\"attributes\": {\"POSITION\": 0}}]}"        \
    more_meshes "], "                                                                                                  \
    "\"accessors\": [{\"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}, "                 \
    "{\"bufferView\": 0, \"byteOffset\": 36, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}, "             \
    "{\"bufferView\": 0, \"byteOffset\": 248, \"componentType\": 5121, \"count\": " joint_count                        \
    ", \"type\": \"VEC4\"}, "                                                                                          \
    "{\"bufferView\": 0, \"byteOffset\": 72, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC4\"}, "             \
    "{\"bufferView\": 0, \"byteOffset\": 120, \"componentType\": 5126, \"count\": " matrix_count                       \
    ", \"type\": \"MAT4\"}, {\"bufferView\": 0, \"byteOffset\": 8, \"componentType\": 5126, \"count\": 2, "            \
    "\"type\": \"SCALAR\"}, "                                                                                          \
    "{\"bufferView\": 0, \"byteOffset\": 12, \"componentType\": 5126, \"count\": 2, \"type\": \"VEC3\"}, "             \
    "{\"componentType\": 5126, \"count\": 2, \"type\": \"VEC3\"}, "                                                    \
    "{\"componentType\": 5126, \"count\": 2, \"type\": \"SCALAR\"}], "                                                 \
    "\"bufferViews\": [{\"buffer\": 0, \"byteLength\": 260}], "                                                        \
    "\"buffers\": [{\"byteLength\": 260, \"uri\": \"data.bin\"}], " fields "}"
#define MODEL(joint_count, matrix_count, fields) MODEL_WITH("", joint_count, matrix_count, fields)
#define SKINNED(nodes, skins) MODEL("3", "2", "\"nodes\": [" nodes "], \"skins\": [" skins "]")

// With clips, whose samplers' times are the first positions' numbers 0 and 2, and their values two of those, or zeros,
// or for weights those numbers, or zeros. Mesh 3 has a morph target.
#define ANIMATED(nodes, skins, clips)                                                                                  \
    MODEL_WITH(", {\"primitives\": [{\"attributes\": {\"POSITION\": 0}, \"targets\": [{}]}]}", "3", "2",               \
               "\"nodes\": [" nodes "], " skins "\"animations\": [" clips "]")
#define CLIP(channels)                                                                                                 \
    "{\"samplers\": [{\"input\": 5, \"output\": 6}, {\"input\": 5, \"output\": 7}, "                                   \
    "{\"input\": 5, \"output\": 5}, {\"input\": 5, \"output\": 8}], \"channels\": [" channels "]}"
#define CHANNEL(sampler, node)                                                                                         \
    "{\"sampler\": " sampler ", \"target\": {\"node\": " node ", \"path\": \"translation\"}}"
#define MOVE(node) CHANNEL("0", node)
#define KEEP(node) CHANNEL("1", node)
#define WEIGH(sampler, node)                                                                                           \
    "{\"sampler\": " sampler ", \"target\": {\"node\": " node ", \"path\": \"weights\"}}"
#define SHAPE(node) WEIGH("2", node)
#define KEEP_SHAPE(node) WEIGH("3", node)

#define NODE(name, fields) "{\"name\": \"" name "\"" fields "}"
#define CHILDREN(list) ", \"children\": [" list "]"
#define BODY(skin) ", \"mesh\": 0, \"skin\": " skin
#define SKIN(joints) "{\"joints\": [" joints "], \"inverseBindMatrices\": 4}"

// As FBX2glTF writes a character: its armature a hundredth of a meter's, and its body moved by nothing but its joints.
// A sword is in its hand, and its two meshes have a skin each, both the same.
static const char hero_text[] = SKINNED(
    NODE("Hero", ", \"translation\": [5, 0, 0]" CHILDREN("1, 4, 5")) ", "
    NODE("Armature", ", \"scale\": [100, 100, 100], \"rotation\": [0, 0, 0.70710678, 0.70710678]" CHILDREN("2")) ", "
    NODE("hips", ", \"translation\": [0.01, 0, 0]" CHILDREN("3")) ", "
    NODE("hand", ", \"translation\": [0, 0.02, 0]" CHILDREN("6")) ", "
    NODE("Body", ", \"translation\": [9, 9, 9]" BODY("0")) ", "
    NODE("Hat", ", \"mesh\": 1, \"skin\": 1") ", "
    NODE("Sword", ", \"mesh\": 2, \"translation\": [0.5, 0, 0]"),
    SKIN("2, 3") ", " SKIN("2, 3"));

const char *get_skinned_text(void) {
    return hero_text;
}

cog_bytes get_skinned_data(void) {
    return (cog_bytes){&data, sizeof data};
}

static const char *file_text; // of the model loaded, whatever its id

static cog_bytes get_file(const char *path) {
    if (strstr(path, "data.bin")) return get_skinned_data();
    return strstr(path, ".traits") ? (cog_bytes){} : (cog_bytes){file_text, strlen(file_text)};
}

// ---- running

static char logged[1024];

static void keep_log(void *, cog_log_level, const char *text) {
    const size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

// Loads text to its end as the file of that id.
static cog_prefab load(const char *id, const char *text) {
    file_text = text;
    *logged = '\0';
    const cog_prefab prefab = ecs_api->prefab_get(id);
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return prefab;
}

static int run_body(void *checks) {
    mount_file_bytes(get_file);
    core_api->set_log_level(COG_LOG_INFO);
    core_api->on_log(keep_log, nullptr);
    ((void (*)(void))checks)();
    return 0;
}

static void run(void (*checks)(void)) {
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, (void *)checks));
}

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// The names of the trees' nodes, since a world's entities have none.
static const char *const names[] = {
    "ArmA", "ArmB", "Armature", "Badge", "Body", "BodyA", "BodyB", "Clothes", "Door", "Empty",
    "Fan", "Flag", "Hair", "Hat", "Hero", "Horse", "HorseBody", "Level", "Lost", "Plain", "Rider",
    "RiderBody", "Shed", "Sword", "Top", "arm", "hair", "hand", "head", "hips", "node/1", "saddle"};
#define NAME_COUNT (sizeof names / sizeof *names)
static cog_entity named_entities[NAME_COUNT]; // the last copy's, by the index of their name; {0} for none

static cog_entity make_copy(cog_world world, cog_prefab prefab) {
    cog_entity root = {}, parts[NAME_COUNT];
    for (uint32_t i = 0; i < NAME_COUNT; i++) parts[i] = ecs_api->prefab_find(prefab, (cog_entity){}, names[i]);
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){.prefab = prefab,
                                                                            .count = 1,
                                                                            .roots = &root,
                                                                            .parts = parts,
                                                                            .part_count = NAME_COUNT,
                                                                            .part_ids = named_entities});
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return root;
}

static const char *get_name(cog_entity entity) {
    for (uint32_t i = 0; i < NAME_COUNT; i++)
        if (named_entities[i].index == entity.index) return names[i];
    return "?";
}

// ---- the tree

// Adds to outline the number of a component that holds a resource's handle, after a sign.
static void outline_part(cog_world world, cog_entity entity, cog_component component, char sign, char *outline,
                         size_t size) {
    const uint64_t *handle = component ? ecs_api->entity_read(world, entity, component) : nullptr;
    const size_t used = strlen(outline);
    if (handle)
        snprintf(outline + used, size - used, "%c%s", sign, strrchr(core_api->resource_id_of(*handle), '/') + 1);
}

// Adds an entity of the last copy to outline, by its name or a ?, with its skeleton's number after a * and its
// skin's after a ~, the joint it hangs on after an @, a ! where it is hidden, and those below it.
static void outline_entity(cog_world world, cog_entity entity, char *outline, size_t size) {
    const cog_mesh_anim_api *api = cog_mesh_anim_api_get();
    size_t used = strlen(outline);
    snprintf(outline + used, size - used, "%s", get_name(entity));
    outline_part(world, entity, api ? api->skeleton_component() : 0, '*', outline, size);
    outline_part(world, entity, api ? api->skin_component() : 0, '~', outline, size);
    const cog_joint_bind *bind = api ? ecs_api->entity_read(world, entity, api->joint_bind_component()) : nullptr;
    used = strlen(outline);
    if (bind) snprintf(outline + used, size - used, "@%s", bind->joint);
    used = strlen(outline);
    if (ecs_api->entity_read(world, entity, scene_api->visibility_component()))
        snprintf(outline + used, size - used, "!");
    const cog_entity first = scene_api->node_get_first_child(world, entity);
    for (cog_entity child = first; child.index; child = scene_api->node_get_next_sibling(world, child)) {
        used = strlen(outline);
        snprintf(outline + used, size - used, child.index == first.index ? "(" : " ");
        outline_entity(world, child, outline, size);
    }
    used = strlen(outline);
    if (first.index) snprintf(outline + used, size - used, ")");
}

typedef struct tree {
    const char *text, *outline, *log;
} tree;

static const tree trees[] = {
    // A bone has an entity only where it holds something, and the two skins are one.
    {hero_text, "Hero*0(hand@hand(Sword) Body~0 Hat(?~0 ?~0))", ""},
    // Two armatures in one level, a mesh beside the first, and a character with a node of its own.
    {SKINNED(NODE("Level", CHILDREN("1, 3, 4")) ", " NODE("ArmA", CHILDREN("2")) ", " NODE("hips", "") ", "
             NODE("BodyA", BODY("0")) ", " NODE("ArmB", CHILDREN("5, 6")) ", " NODE("hips", "") ", "
             NODE("BodyB", BODY("1")),
             "{\"joints\": [2, 2]}, {\"joints\": [5, 5]}"),
     "Level(ArmA*0(BodyA~0) ArmB*1(BodyB~1))", ""},
    // Hair whose skin shares no joint with the body's, on the same armature, below its head.
    {SKINNED(NODE("Hero", CHILDREN("1, 4, 5")) ", " NODE("Armature", CHILDREN("2")) ", "
             NODE("head", CHILDREN("3")) ", " NODE("hair", "") ", " NODE("Body", BODY("0")) ", "
             NODE("Hair", BODY("1")),
             "{\"joints\": [2, 2]}, {\"joints\": [3, 3]}"),
     "Hero*0(Body~0 Hair~1)", ""},
    // A rider on a joint of its horse has a skeleton of its own.
    {SKINNED(NODE("Horse", CHILDREN("1, 4")) ", " NODE("saddle", CHILDREN("2")) ", "
             NODE("Rider", CHILDREN("3, 5")) ", " NODE("hips", "") ", " NODE("HorseBody", BODY("0")) ", "
             NODE("RiderBody", BODY("1")),
             "{\"joints\": [1, 1]}, {\"joints\": [3, 3]}"),
     "Horse*0(saddle@saddle(Rider*1(RiderBody~1)) HorseBody~0)", ""},
    // The loader's root is the character of what is on top. Joints with no name, or one that is taken, have a number.
    {SKINNED(NODE("arm", CHILDREN("1")) ", " NODE("arm", CHILDREN("2, 4")) ", {}, " NODE("Body", BODY("0")) ", "
             NODE("Sword", ""),
             SKIN("0, 2")),
     "?*0(node/1@node/1(Sword) Body~0)",
     "\"skins/4.gltf\": nodes[1]: a joint before it is named \"arm\" too, so this one is \"node/1\""},
    // The one top node may be a joint, or the mesh itself.
    {SKINNED(NODE("hips", CHILDREN("1, 2")) ", " NODE("arm", "") ", " NODE("Body", BODY("0")), SKIN("0, 1")),
     "hips*0(Body~0)", ""},
    {SKINNED(NODE("Body", BODY("0") CHILDREN("1")) ", " NODE("hips", ""), "{\"joints\": [1, 1]}"), "Body*0~0", ""},
    // What a skinned mesh holds stays where the file has it, below an entity with no name, and what a node on the way
    // hid stays hidden.
#define HIDDEN ", \"extensions\": {\"KHR_node_visibility\": {\"visible\": false}}"
    {SKINNED(NODE("Hero", CHILDREN("1, 2")) ", " NODE("hips", "") ", " NODE("Clothes", HIDDEN CHILDREN("3")) ", "
             NODE("Body", BODY("0") CHILDREN("4")) ", " NODE("Badge", ""),
             "{\"joints\": [1, 1]}"),
     "Hero*0(Clothes!(?(Badge)) Body~0!)", ""},
    // A skin left out, by what it lacks or its mesh does.
    {MODEL("3", "2", "\"scenes\": [{\"nodes\": [0]}], \"nodes\": [" NODE("Top", CHILDREN("1, 2, 3")) ", "
                     NODE("Lost", BODY("0")) ", " NODE("Empty", BODY("1")) ", "
                     NODE("Plain", ", \"mesh\": 2, \"skin\": 2")
                     ", " NODE("hips", "") "], \"skins\": [{\"joints\": [0, 4]}, {}, {\"joints\": [0, 0]}]"),
     "Top*0(Lost Empty Plain)",
     "\"skins/8.gltf\": skins[0] has a joint that the model's scene has not, so it is left out\n"
     "\"skins/8.gltf\": skins[1] has no joint, so it is left out\n"
     "\"skins/8.gltf\": nodes[3] has a skin, and meshes[2] no JOINTS_0 and WEIGHTS_0 that cog reads, so it is drawn "
     "with none"},
    // Bones that have a mesh or hold something hang side by side, wherever each is among the others, and what stands
    // below one stands as in the file.
    {SKINNED(NODE("Hero", CHILDREN("1, 6")) ", " NODE("hips", ", \"mesh\": 2" CHILDREN("2")) ", "
             NODE("arm", CHILDREN("3")) ", " NODE("hand", CHILDREN("4")) ", " NODE("Empty", CHILDREN("5")) ", "
             NODE("Sword", ", \"mesh\": 1") ", " NODE("Body", BODY("0")),
             SKIN("1, 3")),
     "Hero*0(hips@hips hand@hand(Empty(Sword(? ?))) Body~0)", ""},
    // A bone that is a skinned mesh's node too: the name is the mesh's.
    {SKINNED(NODE("Hero", CHILDREN("1")) ", " NODE("hips", BODY("0") CHILDREN("2")) ", " NODE("Badge", ""),
             "{\"joints\": [1, 1]}"),
     "Hero*0(?@hips(Badge) hips~0)", ""},
    // Joints in two branches, each below a node that is then a joint too.
    {SKINNED(NODE("Hero", CHILDREN("1, 3, 5")) ", " NODE("arm", ", \"mesh\": 2" CHILDREN("2")) ", "
             NODE("hand", "") ", " NODE("head", CHILDREN("4")) ", " NODE("hair", "") ", " NODE("Body", BODY("0")),
             SKIN("2, 4")),
     "Hero*0(arm@arm Body~0)", ""},
};

// Checks each of count trees, loaded as the first of folder's files, the second and so on.
static void check_all(const char *folder, const tree *all, size_t count) {
    const cog_world world = ecs_api->world_create();
    scene_api->create(world);
    for (uint32_t i = 0; i < count; i++) {
        char id[32], outline[128] = "";
        snprintf(id, sizeof id, "%s/%u.gltf", folder, i);
        const cog_prefab prefab = load(id, all[i].text);
        CHECK_EQ_STR(all[i].log, logged);
        const cog_entity root = make_copy(world, prefab);
        outline_entity(world, root, outline, sizeof outline);
        CHECK_EQ_STR(all[i].outline, outline);
    }
}

static void check_trees(void) {
    check_all("skins", trees, sizeof trees / sizeof *trees);
}

TEST_CHILD(loads_skinned_trees) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    run(check_trees);
}

TEST(a_files_bones_are_joints_of_the_character_above_them_and_its_skinned_meshes_stand_below_it) {
    CHECK_CHILD_PASSED(loads_skinned_trees);
}

// ---- nodes that clips move

#define TWO_JOINTS "\"skins\": [{\"joints\": [2, 2]}], "

static const tree moved_trees[] = {
    // A part that moves keeps its entity, one on the way to another too, and one a clip keeps at rest is the game's.
    {ANIMATED(NODE("Top", CHILDREN("1, 4")) ", " NODE("hips", CHILDREN("2")) ", " NODE("arm", CHILDREN("3")) ", "
              NODE("hand", "") ", " NODE("Hat", ""), "", CLIP(MOVE("1") ", " KEEP("4")) ", " CLIP(MOVE("3"))),
     "Top*0(hips@hips(arm@arm(hand@hand)) Hat)", ""},
    // The character is the lowest node above what moves, and doors that no clip ties together may share it.
    {ANIMATED(NODE("Level", CHILDREN("1, 2")) ", " NODE("Hat", "") ", " NODE("Shed", CHILDREN("3, 4")) ", "
              NODE("Door", "") ", " NODE("Fan", ""), "", CLIP(MOVE("3")) ", " CLIP(MOVE("4"))),
     "Level(Hat Shed*0(Door@Door Fan@Fan))", ""},
    // Below an empty of its own each is played by itself, but where one clip moves both.
#define TWO_SHEDS                                                                                                      \
    NODE("Level", CHILDREN("1, 3")) ", " NODE("Shed", CHILDREN("2")) ", " NODE("Door", "") ", "                        \
    NODE("Empty", CHILDREN("4")) ", " NODE("Fan", "")
    {ANIMATED(TWO_SHEDS, "", CLIP(MOVE("2")) ", " CLIP(MOVE("4"))), "Level(Shed*0(Door@Door) Empty*1(Fan@Fan))", ""},
    {ANIMATED(TWO_SHEDS, "", CLIP(MOVE("2") ", " MOVE("4"))),
     "Level*0(Shed@Shed(Door@Door) Empty@Empty(Fan@Fan))", ""},
    // The root is never moved, and one that the loader adds leaves all to move.
    {ANIMATED(NODE("Fan", ""), "", CLIP(MOVE("0"))), "Fan",
     "\"moved/4.gltf\": animations[0] moves nodes[0] \"Fan\", the root, whose place is the game's, so that is left "
     "out: what is to move goes below an empty"},
    {ANIMATED(NODE("Fan", "") ", " NODE("Hat", ""), "", CLIP(MOVE("0"))), "?*0(Fan@Fan Hat)", ""},
    // Beside a skin's joints: one skeleton where a clip moves both, or both have one character, and else two.
#define HERO_AND_FAN                                                                                                   \
    NODE("Level", CHILDREN("1, 4")) ", " NODE("Hero", CHILDREN("2, 3")) ", " NODE("hips", "") ", "                     \
    NODE("Body", BODY("0")) ", " NODE("Fan", "")
    {ANIMATED(HERO_AND_FAN, TWO_JOINTS, CLIP(MOVE("2") ", " MOVE("4"))),
     "Level*0(Hero@Hero Fan@Fan Body~0)", ""},
    {ANIMATED(HERO_AND_FAN, TWO_JOINTS, CLIP(KEEP("2") ", " MOVE("4"))),
     "Level*1(Hero*0(Body~0) Fan@Fan)", ""},
    {ANIMATED(NODE("Hero", CHILDREN("1, 3, 4")) ", " NODE("Armature", CHILDREN("2")) ", " NODE("hips", "") ", "
              NODE("Body", BODY("0")) ", " NODE("Fan", ""), TWO_JOINTS, CLIP(MOVE("2")) ", " CLIP(MOVE("4"))),
     "Hero*0(Fan@Fan Body~0)", ""},
    // What moves on a bone, and a character that a clip moves, which is then a joint of one further up.
    {ANIMATED(NODE("Hero", CHILDREN("1, 4")) ", " NODE("arm", CHILDREN("2")) ", " NODE("hand", CHILDREN("3")) ", "
              NODE("Sword", "") ", " NODE("Body", BODY("0")), TWO_JOINTS, CLIP(MOVE("3"))),
     "Hero*0(hand@hand(Sword@Sword) Body~0)", ""},
    {ANIMATED(NODE("Top", CHILDREN("1")) ", " NODE("Hero", CHILDREN("2, 3")) ", " NODE("hips", "") ", "
              NODE("Body", BODY("0")), TWO_JOINTS, CLIP(MOVE("1"))),
     "Top*0(Hero@Hero Body~0)", ""},
    // Two skins that one clip moves stay two characters, and a node that it moves too is of the one it moves most.
    {ANIMATED(NODE("Level", CHILDREN("1, 3")) ", " NODE("ArmA", CHILDREN("2, 5")) ", " NODE("hips", "") ", "
              NODE("ArmB", CHILDREN("4")) ", " NODE("arm", "") ", " NODE("Fan", ""),
              "\"skins\": [{\"joints\": [2, 2]}, {\"joints\": [4, 4]}], ",
              CLIP(MOVE("4") ", " MOVE("5") ", " MOVE("2"))),
     "Level*0(ArmA@ArmA(Fan@Fan) ArmB@ArmB)", ""},
};

const char *get_moved_text(void) {
    return ANIMATED(HERO_AND_FAN, TWO_JOINTS, CLIP(MOVE("2") ", " MOVE("4")) ", " CLIP(MOVE("0") ", " KEEP("1")));
}

static void check_moved_trees(void) {
    check_all("moved", moved_trees, sizeof moved_trees / sizeof *moved_trees);
}

TEST_CHILD(loads_moved_trees) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    run(check_moved_trees);
}

TEST(a_node_that_a_clip_moves_is_a_joint_that_keeps_its_entity_below_the_lowest_node_above_all_that_move_together) {
    CHECK_CHILD_PASSED(loads_moved_trees);
}

// ---- meshes whose morph targets clips move

#define FLAG ", \"mesh\": 3"

static const tree shaped_trees[] = {
    // Alone in its file it is its own character, and below another node that is, no joint being there.
    {ANIMATED(NODE("Flag", FLAG), "", CLIP(SHAPE("0"))), "Flag*0", ""},
    {ANIMATED(NODE("Level", CHILDREN("1")) ", " NODE("Flag", FLAG), "", CLIP(SHAPE("1"))), "Level*0(Flag)", ""},
    {ANIMATED(NODE("Flag", FLAG) ", " NODE("Hat", ""), "", CLIP(SHAPE("0"))), "?*0(Flag Hat)", ""},
    // Below an empty of its own each has its own, and one for both where a clip moves both, or none where it keeps them.
#define TWO_FLAGS                                                                                                      \
    NODE("Level", CHILDREN("1, 3")) ", " NODE("Shed", CHILDREN("2")) ", " NODE("Flag", FLAG) ", "                      \
    NODE("Empty", CHILDREN("4")) ", " NODE("Fan", FLAG)
    {ANIMATED(TWO_FLAGS, "", CLIP(SHAPE("2")) ", " CLIP(SHAPE("4") ", " KEEP_SHAPE("2"))),
     "Level(Shed*0(Flag) Empty*1(Fan))", ""},
    {ANIMATED(TWO_FLAGS, "", CLIP(SHAPE("2") ", " SHAPE("4"))), "Level*0(Shed(Flag) Empty(Fan))", ""},
    {ANIMATED(TWO_FLAGS, "", CLIP(KEEP_SHAPE("2") ", " KEEP_SHAPE("4"))), "Level(Shed(Flag) Empty(Fan))", ""},
    // With a node that a clip moves too, of which alone the way up is of joints, whether the root is a flag or not.
    {ANIMATED(TWO_FLAGS, "", CLIP(SHAPE("2") ", " MOVE("4"))), "Level*0(Shed(Flag) Empty@Empty(Fan@Fan))", ""},
    {ANIMATED(NODE("Flag", FLAG CHILDREN("1")) ", " NODE("Shed", CHILDREN("2")) ", " NODE("Door", ""), "",
              CLIP(SHAPE("0") ", " MOVE("2"))),
     "Flag*0(Shed@Shed(Door@Door))", ""},
    // One that a skeleton is at or above uses that.
    {ANIMATED(NODE("Level", CHILDREN("1")) ", " NODE("Flag", FLAG CHILDREN("2")) ", " NODE("Door", CHILDREN("3")) ", "
              NODE("Fan", FLAG), "", CLIP(MOVE("2")) ", " CLIP(SHAPE("1") ", " SHAPE("3"))),
     "Level(Flag*0(Door@Door(Fan)))", ""},
    // Beside a skin's skeleton: of that where a clip moves both, and of one further up where none does.
#define HERO_AND_FLAG                                                                                                  \
    NODE("Level", CHILDREN("1, 4")) ", " NODE("Hero", CHILDREN("2, 3")) ", " NODE("hips", "") ", "                     \
    NODE("Body", BODY("0")) ", " NODE("Flag", FLAG)
    {ANIMATED(HERO_AND_FLAG, TWO_JOINTS, CLIP(MOVE("2") ", " SHAPE("4"))), "Level*0(Hero@Hero Flag Body~0)", ""},
    {ANIMATED(HERO_AND_FLAG, TWO_JOINTS, CLIP(KEEP("2") ", " SHAPE("4"))), "Level*1(Hero*0(Body~0) Flag)", ""},
};

const char *get_shaped_text(void) {
    return ANIMATED(HERO_AND_FLAG, TWO_JOINTS, CLIP(MOVE("2") ", " SHAPE("4")));
}

static void check_shaped_trees(void) {
    check_all("shaped", shaped_trees, sizeof shaped_trees / sizeof *shaped_trees);
}

TEST_CHILD(loads_shaped_trees) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    run(check_shaped_trees);
}

TEST(a_mesh_below_no_skeleton_whose_targets_a_clip_moves_gets_one_as_a_moved_node_does_but_is_no_joint) {
    CHECK_CHILD_PASSED(loads_shaped_trees);
}

// A level of door_count doors, each with a clip of its own.
static const char *write_doors(uint32_t door_count, char *text, size_t size) {
    char nodes[1024] = "", clips[2048] = "", children[128] = "";
    for (uint32_t i = 1; i <= door_count; i++) {
        size_t used = strlen(children);
        snprintf(children + used, sizeof children - used, "%s%u", used ? ", " : "", i);
        used = strlen(nodes);
        snprintf(nodes + used, sizeof nodes - used, ", {}");
        used = strlen(clips);
        snprintf(clips + used, sizeof clips - used, "%s" CLIP(MOVE("%u")), used ? ", " : "", i);
    }
    snprintf(text, size, ANIMATED(NODE("Level", CHILDREN("%s")) "%s", "", "%s"), children, nodes, clips);
    return text;
}

static void check_doors(void) {
    static char text[4096];
    load("eight.gltf", write_doors(8, text, sizeof text));
    CHECK_EQ_STR("", logged);
    load("nine.gltf", write_doors(9, text, sizeof text));
    CHECK_EQ_STR("\"nine.gltf\": 9 groups of nodes that no clip ties together move below nodes[0], which plays 8 "
                 "motions at once: one below an empty of its own is played by itself", logged);
}

TEST_CHILD(loads_doors) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    run(check_doors);
}

TEST(more_doors_than_play_at_once_below_one_root_are_warned_of) {
    CHECK_CHILD_PASSED(loads_doors);
}

// ---- how a character stands, and its skins

static const cog_mesh_anim_api *wrapped;
static uint32_t made_skin_count;
static cog_skin_joint made_joints[2]; // of the last skin made, which has two
static char made_names[16];

static cog_skin note_skin(cog_resource res, const cog_skin_desc *desc) {
    made_skin_count++;
    memcpy(made_joints, desc->joints, sizeof made_joints);
    snprintf(made_names, sizeof made_names, "%s %s", desc->joints[0].name, desc->joints[1].name);
    return wrapped->skin_create(res, desc);
}

static void *wrap_mesh_anim(void *, const void *current, uint32_t *) {
    static cog_mesh_anim_api api;
    wrapped = current;
    api = *wrapped;
    api.skin_create = note_skin;
    return &api;
}

static void check_box(cog_box expected, cog_box box) {
    CHECK(memcmp(&expected, &box, sizeof box) == 0);
}

static void check_place(cog_vec3 position, float scale, cog_transform place) {
    CHECK_EQ_FLOAT(position.x, place.position.x, 1e-5);
    CHECK_EQ_FLOAT(position.y, place.position.y, 1e-5);
    CHECK_EQ_FLOAT(position.z, place.position.z, 1e-5);
    CHECK_EQ_FLOAT(scale, place.scale.x, 1e-3);
    CHECK_EQ_FLOAT(0.70710678, place.rotation.z, 1e-5);
}

static void check_origin(cog_vec3 position, cog_mat4 matrix) {
    CHECK_EQ_FLOAT(position.x, matrix.m[12], 1e-4);
    CHECK_EQ_FLOAT(position.y, matrix.m[13], 1e-4);
    CHECK_EQ_FLOAT(position.z, matrix.m[14], 1e-4);
}

static void check_character(void) {
    const cog_prefab prefab = load("hero.gltf", hero_text);
    CHECK_EQ_STR("", logged);
    CHECK_EQ_UINT(1, made_skin_count);
    CHECK_EQ_STR("hips hand", made_names);
    // The boxes of both meshes that have the skin, in each joint's space.
    CHECK(memcmp(data.inverse_binds[1], made_joints[1].inverse_bind.m, sizeof data.inverse_binds[1]) == 0);
    check_box((cog_box){{0, -1, 0}, {2, 2, 7}}, made_joints[0].reach);
    check_box((cog_box){{1, 0, 0}, {1, 0, 0}}, made_joints[1].reach);

    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_entity hero = make_copy(world, prefab);
    const cog_skeleton *skeleton = ecs_api->entity_read(world, hero, mesh_anim_api->skeleton_component());
    CHECK(skeleton);
    CHECK_EQ_UINT(mesh_anim_api->skeleton_get("hero.gltf#skeleton/0").id, skeleton->id);

    // 1 along the armature's x, which is the character's y, then 2 along its y, all in meters.
    cog_transform place;
    CHECK(mesh_anim_api->joint_get_transform(scene, hero, "hand", COG_JOINT_SPACE_CHARACTER, &place));
    check_place((cog_vec3){-2, 1, 0}, 100, place);
    CHECK(mesh_anim_api->joint_get_transform(scene, hero, "hand", COG_JOINT_SPACE_WORLD, &place));
    check_place((cog_vec3){3, 1, 0}, 100, place);
    // What the hand holds is where it is, and the body, whatever its node says, where the character is.
    const cog_component transform = scene_api->transform_component();
    const cog_entity hand = ecs_api->prefab_find(prefab, (cog_entity){}, "hand");
    CHECK(hand.index);
    check_place((cog_vec3){-2, 1, 0}, 100, *(const cog_transform *)ecs_api->prefab_read(prefab, hand, transform));
    const cog_entity body = ecs_api->prefab_find(prefab, (cog_entity){}, "Body");
    const cog_skin *skin = ecs_api->prefab_read(prefab, body, mesh_anim_api->skin_component());
    CHECK(skin);
    CHECK_EQ_UINT(mesh_anim_api->skin_get("hero.gltf#skin/0").id, skin->id);
    const cog_transform *moved = ecs_api->prefab_read(prefab, body, transform);
    CHECK_EQ_FLOAT(0, moved->position.x, 0);
    CHECK_EQ_FLOAT(1, moved->scale.x, 0);
    // The sword half a meter of the armature's along the hand, and after it once that turns.
    cog_entity sword = {};
    for (uint32_t i = 0; i < NAME_COUNT; i++)
        if (strcmp(names[i], "Sword") == 0) sword = named_entities[i];
    CHECK(sword.index);
    scene_api->update(scene);
    check_origin((cog_vec3){3, 51, 0}, scene_api->entity_world_transform(world, sword));
    CHECK(mesh_anim_api->joint_turn(scene, hero, "hand", (cog_quat){0, 0, 0, 1}, COG_JOINT_SPACE_CHARACTER,
                                    COG_JOINT_TURN_REPLACE, 1));
    scene_api->update(scene);
    check_origin((cog_vec3){53, 1, 0}, scene_api->entity_world_transform(world, sword));
}

TEST_CHILD(stands_at_rest) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_api_register(COG_MESH_ANIM_API, wrap_mesh_anim, nullptr);
    run(check_character);
}

TEST(a_copy_of_a_character_stands_in_its_rest_pose_by_the_scale_of_its_armature) {
    CHECK_CHILD_PASSED(stands_at_rest);
}

// ---- what an artist wrote on a bone

typedef struct hold {
    cog_entity target;
    int32_t strength;
} hold;

static cog_component hold_component;

static void check_bone_properties(void) {
    static const cog_field fields[] = {COG_FIELD_ENTITY(hold, target), COG_FIELD_INT32(hold, strength)};
    hold_component = ecs_api->component_register("game.hold", sizeof(hold));
    CHECK(ecs_api->component_describe(hold_component, &(cog_component_desc){.fields = fields, .field_count = 2}));
    core_api->set_log_level(COG_LOG_DEBUG);
    const cog_prefab prefab = load(
        "written.gltf",
        SKINNED(NODE("Hero", CHILDREN("1, 4") ", \"extras\": {\"game.hold\": {\"target\": \"hand\"}}") ", "
                NODE("hips", CHILDREN("2") ", \"extras\": {\"game.hodl\": {}}") ", "
                NODE("arm", CHILDREN("3") ", \"extras\": {\"game.note\": 1, \"game.hold\": {\"strength\": 3}}") ", "
                NODE("hand", CHILDREN("5")) ", " NODE("Body", BODY("0")) ", " NODE("Sword", ""),
                SKIN("1, 3")));
    // A name on a bone that has no entity is looked at too, so that a mistyped one is found.
    const char *ignored = strstr(logged, "\"written.gltf\": custom properties");
    CHECK(ignored);
    CHECK(strstr(ignored, "ignored: game.hodl, game.note"));

    const cog_world world = ecs_api->world_create();
    scene_api->create(world);
    char outline[128] = "";
    const cog_entity hero = make_copy(world, prefab);
    outline_entity(world, hero, outline, sizeof outline);
    CHECK_EQ_STR("Hero*0(arm@arm hand@hand(Sword) Body~0)", outline);
    const cog_entity arm = scene_api->node_get_first_child(world, hero);
    const hold *written = ecs_api->entity_read(world, arm, hold_component);
    CHECK(written);
    CHECK_EQ_INT(3, written->strength);
    written = ecs_api->entity_read(world, hero, hold_component);
    CHECK(written);
    CHECK(cog_entity_equal(scene_api->node_get_next_sibling(world, arm), written->target));
}

TEST_CHILD(loads_bone_properties) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    run(check_bone_properties);
}

TEST(a_component_written_on_a_bone_is_on_an_entity_hung_on_its_joint_and_a_field_finds_such_an_entity) {
    CHECK_CHILD_PASSED(loads_bone_properties);
}

// ---- without skeletal animation

static void check_plain(void) {
    const cog_world world = ecs_api->world_create();
    scene_api->create(world);
    char outline[128] = "";
    const cog_prefab prefab = load("hero.gltf", hero_text);
    CHECK_EQ_STR("\"hero.gltf\": cog.mesh_anim is not registered, so its bones are plain nodes and its skinned "
                 "meshes stand as they were bound", logged);
    const cog_entity root = make_copy(world, prefab);
    outline_entity(world, root, outline, sizeof outline);
    CHECK_EQ_STR("Hero(Armature(hips(hand(Sword))) Body Hat(? ?))", outline);
}

TEST_CHILD(loads_without_mesh_anim) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_plain);
}

TEST(a_character_stands_as_it_was_bound_in_a_game_without_skeletal_animation_and_the_log_says_so) {
    CHECK_CHILD_PASSED(loads_without_mesh_anim);
}

// ---- broken skins

#define ONE_BODY(skin) SKINNED(NODE("Body", BODY("0")) ", " NODE("hips", ""), skin)

static const struct {
    const char *text, *problem;
} broken_files[] = {
    {ONE_BODY("{\"joints\": [1, 2]}"), "skins[0]: its joint 1 is no node"},
    {ONE_BODY(""), "nodes[0] names no skin"},
    {ONE_BODY("{\"joints\": [1], \"inverseBindMatrices\": 9}"), "skins[0]: its inverseBindMatrices name no accessor"},
    {ONE_BODY("{\"joints\": [1], \"inverseBindMatrices\": 3}"),
     "skins[0]: its inverseBindMatrices are no MAT4 of floats"},
    {ONE_BODY(SKIN("1, 0, 1")), "skins[0] has 3 joints, and 2 inverseBindMatrices"},
    {ONE_BODY("{\"joints\": [1]}"),
     "meshes[0].primitives[0]: vertex 1 follows joint 1, past the 1 of skins[0]"},
    // Two joints that numbers cannot tell apart.
    {SKINNED(NODE("Body", BODY("0")) ", " NODE("node/2", "") ", {}", SKIN("1, 2")),
     "its skeleton 0: mesh_anim_api->skeleton_create: two joints are named \"node/2\""},
};

static void check_broken(void) {
    for (uint32_t i = 0; i < sizeof broken_files / sizeof *broken_files; i++) {
        char id[32], expected[256];
        snprintf(id, sizeof id, "broken/%u.gltf", i);
        snprintf(expected, sizeof expected, "\"%s\": %s", id, broken_files[i].problem);
        const cog_prefab prefab = load(id, broken_files[i].text);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(prefab, false));
        const char *last = strrchr(logged, '\n');
        CHECK_EQ_STR(expected, last ? last + 1 : logged);
    }
}

TEST_CHILD(loads_broken_skins) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    run(check_broken);
}

TEST(a_broken_skin_fails_its_model_naming_the_place) {
    CHECK_CHILD_PASSED(loads_broken_skins);
}
