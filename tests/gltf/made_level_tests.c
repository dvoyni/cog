// The simpler levels of detail that cog makes of a model's meshes as it loads (architecture.md, Models, Levels in a
// file, and those cog makes): which get them, where they are turned on and off, what the prefab and a save hold, a lost
// device, meshes with morph targets, moved by cog's mesh_anim or by none of it, a blended mesh's order, the sizes of what
// a skin draws larger, and the line in the log for a mesh that cannot be made simpler. How a mesh's levels are made is in
// mesh_lods_tests.c. Each body is a child's, on headless.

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

// Two balls side by side, their rings of triangles by turns one's and the other's, and leaves with no indices.
enum { SEGMENTS = 16, RINGS = 12, BALL_VERTICES = (SEGMENTS + 1) * (RINGS + 1), LEAVES = 1000 };
static struct {
    float positions[2 * BALL_VERTICES][3];
    uint16_t indices[RINGS][2][SEGMENTS][6];
    float leaves[LEAVES][3][3];
    uint8_t weights[2 * BALL_VERTICES][4]; // of the one joint
} data;
static_assert(sizeof data == 5304 + 4608 + 36000 + 1768);

static void make_data(void) {
    constexpr float pi = 3.14159265f;
    for (uint32_t i = 0; i < 2 * BALL_VERTICES; i++) {
        const uint32_t ball = i / BALL_VERTICES, of_ball = i % BALL_VERTICES;
        const float turn = (float)(of_ball % (SEGMENTS + 1) % SEGMENTS) * (2 * pi / SEGMENTS);
        const float down = (float)(of_ball / (SEGMENTS + 1)) * (pi / RINGS);
        const float position[3] = {sinf(down) * cosf(turn) + 3 * (float)ball, cosf(down), sinf(down) * sinf(turn)};
        memcpy(data.positions[i], position, sizeof position);
        data.weights[i][0] = 255;
    }
    for (uint32_t ring = 0; ring < RINGS; ring++)
        for (uint32_t ball = 0; ball < 2; ball++)
            for (uint32_t segment = 0; segment < SEGMENTS; segment++) {
                const uint32_t a = ball * BALL_VERTICES + ring * (SEGMENTS + 1) + segment, b = a + SEGMENTS + 1;
                const uint16_t square[6] = {(uint16_t)a, (uint16_t)(a + 1), (uint16_t)(b + 1),
                                            (uint16_t)a, (uint16_t)(b + 1), (uint16_t)b};
                memcpy(data.indices[ring][ball][segment], square, sizeof square);
            }
    for (uint32_t i = 0; i < LEAVES; i++) { // each too small for a level
        const float x = (float)(i % 40), y = (float)(i / 40);
        const float corners[3][3] = {{x, y, 0}, {x + 0.1f, y, 0}, {x, y + 0.1f, 0}};
        memcpy(data.leaves[i], corners, sizeof corners);
    }
}

#define ACCESSOR(fields, component, count, type)                                                                       \
    "{" fields "\"componentType\": " component ", \"count\": " count ", \"type\": \"" type "\"}"
#define FILE_OF(meshes, nodes)                                                                                         \
    "{\"asset\": {\"version\": \"2.0\"}, \"meshes\": [" meshes "], \"nodes\": [{\"name\": \"Bone\"}, " nodes "], "     \
    "\"materials\": [{\"name\": \"Stone\"}, {\"name\": \"Glass\", \"alphaMode\": \"BLEND\"}], "                        \
    "\"skins\": [{\"joints\": [0]}], \"accessors\": ["                                                                 \
    ACCESSOR("\"bufferView\": 0, ", "5126", "442", "VEC3") ", "                                                        \
    ACCESSOR("\"bufferView\": 1, ", "5123", "2304", "SCALAR") ", "                                                     \
    ACCESSOR("\"bufferView\": 1, ", "5123", "297", "SCALAR") ", " /* 99 triangles */                                   \
    ACCESSOR("", "5121", "442", "VEC4") ", "                                                                           \
    ACCESSOR("\"bufferView\": 3, \"normalized\": true, ", "5121", "442", "VEC4") ", "                                 \
    ACCESSOR("", "5126", "442", "VEC3") ", " ACCESSOR("\"bufferView\": 2, ", "5126", "3000", "VEC3") "], "             \
    "\"bufferViews\": [{\"buffer\": 0, \"byteLength\": 5304}, "                                                        \
    "{\"buffer\": 0, \"byteOffset\": 5304, \"byteLength\": 4608}, "                                                    \
    "{\"buffer\": 0, \"byteOffset\": 9912, \"byteLength\": 36000}, "                                                   \
    "{\"buffer\": 0, \"byteOffset\": 45912, \"byteLength\": 1768}], "                                                  \
    "\"buffers\": [{\"byteLength\": 47680, \"uri\": \"data.bin\"}]}"
#define MESH(parts) "{\"primitives\": [" parts "]}"
#define BALLS(material) "{\"attributes\": {\"POSITION\": 0}, \"indices\": 1, \"material\": " material "}"
#define FEW "{\"attributes\": {\"POSITION\": 0}, \"indices\": 2}"
#define BENT "{\"attributes\": {\"POSITION\": 0, \"JOINTS_0\": 3, \"WEIGHTS_0\": 4}, \"indices\": 1}"
#define SHAPED "{\"attributes\": {\"POSITION\": 0}, \"indices\": 1, \"targets\": [{\"POSITION\": 0}]}"
#define BOTH                                                                                                           \
    "{\"attributes\": {\"POSITION\": 0, \"JOINTS_0\": 3, \"WEIGHTS_0\": 4}, \"indices\": 1, "                            \
    "\"targets\": [{\"POSITION\": 0}]}"
#define LEAFY "{\"attributes\": {\"POSITION\": 6}}"
#define NODE(name, mesh) "{\"name\": \"" name "\", \"mesh\": " #mesh "}"

static const char hero_text[] =
    FILE_OF(MESH(BALLS("0") ", " FEW ", " BENT) ", " MESH(BALLS("0")) ", " MESH(SHAPED ", " BOTH),
            NODE("Hero", 0) ", " NODE("Ball", 1) ", " NODE("Face", 2));

const char *get_made_levels_text(void) {
    return hero_text;
}

cog_bytes get_made_levels_data(void) {
    make_data();
    return (cog_bytes){&data, sizeof data};
}

static const char *file_text, *traits_text; // of the model being loaded; the latter NULL for none

static cog_bytes get_file(const char *path) {
    if (strstr(path, "data.bin")) return (cog_bytes){&data, sizeof data};
    const char *text = strstr(path, ".gltf.traits") ? traits_text
                       : strstr(path, ".gltf")      ? file_text
                       : strstr(path, ".material.json") && !strstr(path, ".traits")
                           ? "{\"shader\": \"cog:shaders/lit\", \"blend\": \"alpha\"}"
                           : nullptr;
    return text ? (cog_bytes){text, strlen(text)} : (cog_bytes){};
}

// ---- running

static char logged[1024];

static void keep_log(void *, cog_log_level, const char *text) {
    const size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

static const cog_gfx_api *wrapped_gfx;
static uint16_t made_indices[6000]; // of the last index buffer made
static size_t made_index_count;
static float made_positions[1000][3]; // of the last vertex buffer, where its vertices have no more

static cog_gfx_buffer create_buffer_part(cog_resource res, uint32_t usage, cog_bytes bytes) {
    if (usage & COG_GFX_BUFFER_INDEX && bytes.size <= sizeof made_indices) {
        memcpy(made_indices, bytes.ptr, bytes.size);
        made_index_count = bytes.size / sizeof *made_indices;
    }
    if (usage & COG_GFX_BUFFER_VERTEX && bytes.size <= sizeof made_positions)
        memcpy(made_positions, bytes.ptr, bytes.size);
    return wrapped_gfx->buffer_create_part(res, usage, bytes);
}

static const cog_scene_api *wrapped_scene;
static float listed_pixels[COG_MESH_MAX_LODS]; // of the last list made

static cog_mesh_lods create_mesh_lods(cog_resource res, const cog_mesh_lod *lods, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) listed_pixels[i] = lods[i].pixels;
    return wrapped_scene->mesh_lods_create(res, lods, count);
}

static void *wrap_scene(void *, const void *current, uint32_t *) {
    static cog_scene_api api;
    wrapped_scene = current;
    api = *wrapped_scene;
    api.mesh_lods_create = create_mesh_lods;
    return &api;
}

static void *wrap_gfx(void *, const void *current, uint32_t *) {
    static cog_gfx_api api;
    wrapped_gfx = current;
    api = *wrapped_gfx;
    api.buffer_create_part = create_buffer_part;
    return &api;
}

// Loads text to its end as the file of that id, beside its traits, NULL for none. Gives {0} where it fails.
static cog_prefab load(const char *id, const char *text, const char *traits) {
    file_text = text;
    traits_text = traits;
    *logged = '\0';
    const cog_prefab prefab = ecs_api->prefab_get(id);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return core_api->get_resource_state(id) == COG_RESOURCE_READY ? prefab : (cog_prefab){};
}

// What the entity of that name shows, past the model's id: its list, or else its mesh.
static const char *get_shown(cog_prefab prefab, const char *name) {
    const cog_entity entity = ecs_api->prefab_find(prefab, (cog_entity){}, name);
    const cog_mesh_lods *list = ecs_api->prefab_read(prefab, entity, scene_api->mesh_lods_component());
    const cog_mesh *mesh = ecs_api->prefab_read(prefab, entity, scene_api->mesh_component());
    if (!list == !mesh) return "both or neither";
    return strchr(core_api->resource_id_of(list ? list->id : mesh->id), '#') + 1;
}

static uint32_t count_levels(const char *id) {
    return scene_api->mesh_lods_get_count((cog_mesh_lods){core_api->resource_id(id).id});
}

static int run_body(void *checks) {
    make_data();
    mount_file_bytes(get_file);
    core_api->on_log(keep_log, nullptr);
    core_api->set_log_level(COG_LOG_INFO);
    ((void (*)(void))checks)();
    return 0;
}

// Runs checks in this child's engine, composed already but for what the tests read of gfx.
static void run_registered(void (*checks)(void)) {
    cog_api_register(COG_GFX_API, wrap_gfx, nullptr);
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN); // without cog's start line
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, (void *)checks));
}

static void run(void (*checks)(void)) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    run_registered(checks);
}

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// ---- which meshes get levels, and who says so

static void set_making_levels(bool is_on) {
    cog_gltf_settings settings = cog_gltf_loader_get_settings();
    settings.make_mesh_lods = is_on;
    cog_gltf_loader_set_settings(&settings);
}

static void check_choice(void) {
    const cog_prefab hero = load("hero.gltf", hero_text, nullptr);
    CHECK(hero.id);
    CHECK_EQ_STR("mesh_lods/1/0", get_shown(hero, "Ball"));
    CHECK_EQ_STR("mesh_lods/0/0", get_shown(hero, "Stone"));
    CHECK(count_levels("hero.gltf#mesh_lods/1/0") >= 3);
    CHECK_EQ_STR("", logged);
    CHECK(count_levels("hero.gltf#mesh_lods/0/2") >= 3); // joints or not
    // One of 99 triangles has its mesh alone.
    CHECK_EQ_UINT(0, count_levels("hero.gltf#mesh_lods/0/1"));
    CHECK(scene_api->mesh_get_bounds(scene_api->mesh_get("hero.gltf#mesh/0/1")).max.x > 0);
    // Those with morph targets have them at every level.
    static const char *const shaped[] = {"2/0", "2/1"};
    for (uint32_t i = 0; i < 2; i++) {
        char id[40];
        snprintf(id, sizeof id, "hero.gltf#mesh_lods/%s", shaped[i]);
        const uint32_t count = count_levels(id);
        CHECK(count >= 3);
        for (uint32_t level = 1; level < count; level++) {
            snprintf(id, sizeof id, "hero.gltf#mesh_lods/%s/%u", shaped[i], level);
            const cog_mesh_extra *extra = scene_api->mesh_get_extra(scene_api->mesh_get(id));
            CHECK(extra);
            CHECK_EQ_STR("HAS_MORPH_TARGETS", extra->flag);
        }
    }

    // A save names the list, and not the mesh that scene puts beside it.
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){.prefab = hero, .count = 1}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    scene_api->update(scene);
    cog_json_writer save = {};
    cog_world_write_json(&save, nullptr, world, nullptr);
    CHECK(strstr(save.ptr, "\"hero.gltf#mesh_lods/1/0\""));
    CHECK(!strstr(save.ptr, "\"hero.gltf#mesh/1/0\""));
    core_api->free(save.ptr);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);

    // The game's word is for what it loads from then on, and a model's traits stand in its place.
    set_making_levels(false);
    CHECK_EQ_STR("mesh/1/0", get_shown(load("off.gltf", hero_text, nullptr), "Ball"));
    CHECK_EQ_STR("mesh_lods/1/0", get_shown(load("kept.gltf", hero_text, "{\"make_mesh_lods\": true}"), "Ball"));
    set_making_levels(true);
    CHECK_EQ_STR("mesh/1/0", get_shown(load("plain.gltf", hero_text, "{\"make_mesh_lods\": false}"), "Ball"));

    // What is loaded stays as it is through a device loss, whatever was said since.
    traits_text = nullptr;
    cog_gltf_settings settings = cog_gltf_loader_get_settings();
    settings.make_mesh_lods = false;
    settings.mesh_lods.error_count = 0;
    cog_gltf_loader_set_settings(&settings);
    gfx_api->lose_device();
    do CHECK(platform_api->test_step());
    while (core_api->get_resource_state("hero.gltf") == COG_RESOURCE_PENDING ||
           core_api->get_resource_state("off.gltf") == COG_RESOURCE_PENDING);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("hero.gltf"));
    CHECK_EQ_STR("mesh_lods/1/0", get_shown(hero, "Ball"));
    CHECK(count_levels("hero.gltf#mesh_lods/1/0") >= 3);
    CHECK(count_levels("hero.gltf#mesh_lods/2/0") >= 3);
    CHECK(scene_api->mesh_get_extra(scene_api->mesh_get("hero.gltf#mesh_lods/2/0/1")));
}

TEST_CHILD(chooses_meshes) {
    run(check_choice);
}

TEST(each_mesh_of_100_triangles_gets_levels_unless_the_game_or_its_traits_say_no_and_keeps_them) {
    CHECK_CHILD_PASSED(chooses_meshes);
}

// ---- a mesh_anim of the game's own

static cog_mesh create_unmoved(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                               const cog_morph_target *, uint32_t) {
    return scene_api->mesh_create(res, layout, vertices, indices);
}

static void *make_own_mesh_anim(void *, const void *, uint32_t *version) {
    static cog_mesh_anim_api api = {.morph_mesh_create = create_unmoved};
    *version = COG_MESH_ANIM_API_VERSION;
    return &api;
}

static void check_own_mesh_anim(void) {
    static char text[] = FILE_OF(MESH(SHAPED) ", " MESH(BALLS("0")), NODE("Face", 0) ", " NODE("Ball", 1));
    memset(strstr(text, "\"skins\""), ' ', strlen("\"skins\": [{\"joints\": [0]}],")); // it can make none
    const cog_prefab face = load("face.gltf", text, nullptr);
    CHECK_EQ_STR("mesh/0/0", get_shown(face, "Face"));
    CHECK_EQ_STR("mesh_lods/1/0", get_shown(face, "Ball"));
    const cog_morph_target target = {.positions = {data.positions, sizeof data.positions}};
    uint32_t indices[sizeof data.indices / sizeof(uint16_t)];
    for (size_t i = 0; i < sizeof indices / sizeof *indices; i++) indices[i] = (&data.indices[0][0][0][0])[i];
    const cog_mesh_lods alone =
        cog_morph_mesh_lods_make(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                 COG_BYTES(data.positions), COG_BYTES(indices), &target, 1, nullptr);
    CHECK_EQ_UINT(1, scene_api->mesh_lods_get_count(alone));
}

TEST_CHILD(has_own_mesh_anim) {
    test_register_headless();
    cog_api_register(COG_MESH_ANIM_API, make_own_mesh_anim, nullptr);
    cog_gltf_loader_register();
    run_registered(check_own_mesh_anim);
}

TEST(a_mesh_with_targets_gets_no_levels_where_a_mesh_anim_of_the_games_would_have_to_move_them) {
    CHECK_CHILD_PASSED(has_own_mesh_anim);
}

static void check_artists_choice(void) {
    static const char text[] = FILE_OF(MESH(BALLS("0")) ", " MESH(BALLS("0")) ", " MESH(BALLS("0")),
                                       NODE("Rock_LOD0", 0) ", " NODE("Rock_LOD1", 1) ", " NODE("Bush", 2));
    const cog_prefab rocks = load("rocks.gltf", text, nullptr);
    CHECK_EQ_UINT(2, count_levels("rocks.gltf#mesh_lods/0/0"));
    CHECK_EQ_UINT(0, count_levels("rocks.gltf#mesh_lods/1/0"));
    CHECK_EQ_STR("mesh_lods/2/0", get_shown(rocks, "Bush"));
    CHECK(count_levels("rocks.gltf#mesh_lods/2/0") >= 3);
}

TEST_CHILD(leaves_an_artists_levels) {
    run(check_artists_choice);
}

TEST(a_mesh_with_an_artists_level_gets_none_of_cogs) {
    CHECK_CHILD_PASSED(leaves_an_artists_levels);
}

// ---- a blended mesh's order

// How often the triangles of the first simpler level go from one ball to the other, for the balls on a material, beside
// those traits.
static uint32_t count_turns(const char *id, const char *material, const char *traits) {
    char text[2000];
    snprintf(text, sizeof text, FILE_OF(MESH(BALLS("%s")), NODE("Balls", 0)), material);
    if (!load(id, text, traits).id) return 0;
    constexpr size_t full_count = sizeof data.indices / sizeof(uint16_t);
    uint32_t count = 0;
    for (size_t i = full_count + 3; i < made_index_count; i += 3)
        count += made_positions[made_indices[i]][0] > 1.5f != made_positions[made_indices[i - 3]][0] > 1.5f;
    return count;
}

static void check_order(void) {
    // One ball after the other, in each level, where the order does not show, and ring by ring where it does.
    const uint32_t few = count_turns("stone.gltf", "0", nullptr);
    CHECK(few > 0);
    CHECK(count_turns("glass.gltf", "1", nullptr) > 2 * few);
    CHECK(count_turns("keys.gltf", "0", "{\"materials\": {\"Stone\": {\"blend\": \"alpha\"}}}") > 2 * few);
    CHECK(count_turns("file.gltf", "0", "{\"materials\": {\"Stone\": \"glass.material.json\"}}") > 2 * few);
}

TEST_CHILD(keeps_an_order) {
    run(check_order);
}

TEST(a_blended_meshs_levels_keep_the_order_of_its_triangles) {
    CHECK_CHILD_PASSED(keeps_an_order);
}

// ---- what a skin draws larger than it is stored

// Loads the balls bent by a bone below an armature of that scale, and keeps the sizes of their levels.
static void list_bent_sizes(const char *id, const char *scale, float *pixels) {
    char text[2000];
    snprintf(text, sizeof text,
             FILE_OF(MESH(BENT), "{\"name\": \"Hero\", \"children\": [2, 3]}, "
                                 "{\"name\": \"Armature\", \"scale\": [%s, %s, %s], \"children\": [0]}, "
                                 "{\"name\": \"Body\", \"mesh\": 0, \"skin\": 0}"),
             scale, scale, scale);
    CHECK_EQ_STR("mesh_lods/0/0", get_shown(load(id, text, nullptr), "Body"));
    memcpy(pixels, listed_pixels, sizeof listed_pixels);
}

static void check_bent_sizes(void) {
    float plain[COG_MESH_MAX_LODS], larger[COG_MESH_MAX_LODS];
    list_bent_sizes("plain.gltf", "1", plain);
    list_bent_sizes("larger.gltf", "100", larger);
    const uint32_t count = count_levels("plain.gltf#mesh_lods/0/0");
    CHECK(count >= 3);
    CHECK_EQ_UINT(count, count_levels("larger.gltf#mesh_lods/0/0"));
    for (uint32_t i = 1; i < count; i++) CHECK(fabsf(larger[i] * 100 / plain[i] - 1) < 1e-4f);
    CHECK(plain[1] > 99 && plain[1] < 201);
}

TEST_CHILD(corrects_sizes) {
    run(check_bent_sizes);
}

TEST(a_mesh_stored_a_hundred_times_too_small_changes_level_where_its_skins_size_says) {
    CHECK_CHILD_PASSED(corrects_sizes);
}

// ---- what cannot be made simpler

static void check_leaves(void) {
    static const char text[] = FILE_OF(MESH(LEAFY) ", " MESH(BALLS("0")),
                                       NODE("Bush", 0) ", " NODE("Ball", 1) ", " NODE("Bush.001", 0));
    const cog_prefab garden = load("garden.gltf", text, nullptr);
    CHECK_EQ_STR("mesh/0/0", get_shown(garden, "Bush"));
    CHECK_EQ_STR("\"garden.gltf\": simpler levels of detail would lose too much of these objects' surfaces, so "
                 "far away they still have many triangles, unless an artist makes levels of them: nodes[1] \"Bush\"",
                 logged);
}

TEST_CHILD(tells_of_leaves) {
    run(check_leaves);
}

TEST(a_large_mesh_that_would_lose_its_leaves_is_named_in_one_line_of_the_log) {
    CHECK_CHILD_PASSED(tells_of_leaves);
}
