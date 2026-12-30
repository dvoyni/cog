// The morph targets of models (architecture.md, Models, Morph targets of a file): what mesh_anim is given of a file's
// in each form that accessors come in, their names and default weights, what is left out of them and said of it, and
// what of them fails the file. Each body is a child's, on headless.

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

// Two triangles that share the edge x = 0, the image mirrored there, so that a normal map repeats its two vertices, and
// how far targets move the four.
static const struct {
    float positions[4][3], normals[4][3], uvs[4][2];
    uint16_t indices[6];
    int8_t bytes[4][4];
    int16_t shorts[4][4];
    float moves[4][3];
    uint16_t changed[2];
    float changes[2][3];
    uint8_t packed[45], filler[3]; // meshopt's: (0, 0, 2) for each vertex, so nothing but the first
    float endless[4][3];
} data = {
    .positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}},
    .normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}},
    .uvs = {{0, 1}, {1, 1}, {0, 0}, {1, 1}},
    .indices = {0, 1, 2, 0, 2, 3},
    .bytes = {{127, -127, 0}, {0, -128, 0}, {1, 2, 3}, {}},
    .shorts = {{32767, 0, -32767}, {0, 0, 0}, {5, -6, 7}, {}},
    .moves = {{1, 2, 3}, {}, {4, 5, 6}, {}},
    .changed = {1, 2},
    .changes = {{7, 8, 9}, {0, 0, 1}},
    .packed = {0xa0, [44] = 0x40},
    .endless = {[2] = {0, INFINITY, 0}},
};
static_assert(offsetof(typeof(data), bytes) == 140 && offsetof(typeof(data), packed) == 264 && sizeof data == 360);

#define OF(view, offset, type, more)                                                                                   \
    "{\"bufferView\": " view ", \"byteOffset\": " offset ", \"componentType\": " type ", \"count\": 4, "               \
    "\"type\": \"VEC3\"" more "}"
#define NORMALIZED ", \"normalized\": true"
#define SPARSE                                                                                                         \
    ", \"sparse\": {\"count\": 2, \"indices\": {\"bufferView\": 0, \"byteOffset\": 236, \"componentType\": 5123}, "    \
    "\"values\": {\"bufferView\": 0, \"byteOffset\": 240}}"
#define NO_DATA(count, more) "{\"componentType\": 5126, \"count\": " count ", \"type\": \"VEC3\"" more "}"

#define ACCESSORS                                                                                                      \
    OF("0", "0", "5126", "") ", " OF("0", "48", "5126", "") ", "                                                       \
    "{\"bufferView\": 0, \"byteOffset\": 96, \"componentType\": 5126, \"count\": 4, \"type\": \"VEC2\"}, "             \
    "{\"bufferView\": 0, \"byteOffset\": 128, \"componentType\": 5123, \"count\": 6, \"type\": \"SCALAR\"}, "          \
    /* 4: */ OF("0", "188", "5126", "") ", " OF("4", "0", "5126", "") ", "                                             \
    /* 6: */ OF("1", "0", "5120", "") ", " OF("1", "0", "5120", NORMALIZED) ", " OF("1", "0", "5121", NORMALIZED) ", " \
    /* 9: */ OF("2", "0", "5122", "") ", " OF("2", "0", "5122", NORMALIZED) ", " OF("2", "0", "5123", "") ", "         \
    /* 12: */ NO_DATA("4", "") ", " NO_DATA("4", SPARSE) ", " OF("0", "188", "5126", SPARSE) ", "                      \
    /* 15: */ OF("3", "0", "5126", "")
#define VIEWS                                                                                                          \
    "{\"buffer\": 0, \"byteLength\": 360}, "                                                                           \
    "{\"buffer\": 0, \"byteOffset\": 140, \"byteLength\": 16, \"byteStride\": 4}, "                                    \
    "{\"buffer\": 0, \"byteOffset\": 156, \"byteLength\": 32, \"byteStride\": 8}, "                                    \
    "{\"buffer\": 0, \"byteLength\": 48, \"extensions\": {\"EXT_meshopt_compression\": {\"buffer\": 0, "               \
    "\"byteOffset\": 264, \"byteLength\": 45, \"byteStride\": 12, \"count\": 4, \"mode\": \"ATTRIBUTES\"}}}, "         \
    "{\"buffer\": 0, \"byteLength\": 96, \"byteStride\": 24}"

#define FILE_OF(nodes, meshes, more_accessors)                                                                         \
    "{\"asset\": {\"version\": \"2.0\"}, \"nodes\": [" nodes "], \"meshes\": [" meshes "],\n"                          \
    "\"materials\": [{\"normalTexture\": {\"index\": 0}}], \"textures\": [{}],\n"                                      \
    "\"accessors\": [" ACCESSORS more_accessors "], \"bufferViews\": [" VIEWS "], "                                    \
    "\"buffers\": [{\"byteLength\": 360, \"uri\": \"data.bin\"}]}"

#define PRIMITIVE(attributes, targets, more)                                                                           \
    "{\"indices\": 3, \"attributes\": {\"POSITION\": 0" attributes "}, \"targets\": [" targets "]" more "}"
#define NORMALS ", \"NORMAL\": 1"
#define MOVE(accessor) "{\"POSITION\": " accessor "}"
#define EVERY_FORM                                                                                                     \
    "{\"POSITION\": 4, \"NORMAL\": 5}, " MOVE("5") ", " MOVE("6") ", " MOVE("7") ", " MOVE("8") ", " MOVE("9") ", "    \
    MOVE("10") ", " MOVE("11") ", " MOVE("12") ", " MOVE("13") ", " MOVE("14") ", " MOVE("15")

static const char forms_text[] =
    FILE_OF("{\"mesh\": 0}",
            "{\"primitives\": [" PRIMITIVE(NORMALS, EVERY_FORM, "") ", "
            PRIMITIVE(NORMALS ", \"TEXCOORD_0\": 2", EVERY_FORM, ", \"material\": 0") ", "
            PRIMITIVE("", EVERY_FORM, "") "]}", "");

const char *get_targets_text(void) {
    return forms_text;
}

cog_bytes get_targets_data(void) {
    return (cog_bytes){&data, sizeof data};
}

// ---- running

static const char *file_text;   // of the model loaded, whatever its id
static const char *traits_text; // NULL for none

static cog_bytes get_file(const char *path) {
    if (strstr(path, "data.bin")) return get_targets_data();
    const char *text = strstr(path, ".traits") ? traits_text : strstr(path, ".gltf") ? file_text : nullptr;
    return text ? (cog_bytes){text, strlen(text)} : (cog_bytes){};
}

static char logged[2048];

static void keep_log(void *, cog_log_level, const char *text) {
    const size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

// A mesh that mesh_anim was given to make, the first of its targets.
typedef struct made_mesh {
    char id[48];
    uint32_t target_count;
    struct {
        char name[24];
        float weight;
        size_t position_size, normal_size;
        float positions[6][3];
    } targets[12];
} made_mesh;

static made_mesh made_meshes[8];
static uint32_t made_count;

static const cog_mesh_anim_api *wrapped_mesh_anim;

static cog_mesh note_mesh(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                          const cog_morph_target *targets, uint32_t target_count) {
    made_mesh *made = &made_meshes[made_count++ % 8];
    *made = (made_mesh){.target_count = target_count};
    snprintf(made->id, sizeof made->id, "%s", core_api->resource_id_of(res.id));
    for (uint32_t i = 0; i < target_count && i < 12; i++) {
        snprintf(made->targets[i].name, sizeof made->targets[i].name, "%s", targets[i].name);
        made->targets[i].weight = targets[i].weight;
        made->targets[i].position_size = targets[i].positions.size;
        made->targets[i].normal_size = targets[i].normals.size;
        if (targets[i].positions.size && targets[i].positions.size <= sizeof made->targets[i].positions)
            memcpy(made->targets[i].positions, targets[i].positions.ptr, targets[i].positions.size);
    }
    return wrapped_mesh_anim->morph_mesh_create(res, layout, vertices, indices, targets, target_count);
}

static void *wrap_mesh_anim(void *, const void *current, uint32_t *) {
    static cog_mesh_anim_api api;
    wrapped_mesh_anim = current;
    api = *wrapped_mesh_anim;
    api.morph_mesh_create = note_mesh;
    return &api;
}

// The mesh of that id; one of nothing where none was made.
static const made_mesh *find_made(const char *id) {
    static const made_mesh none = {};
    for (uint32_t i = 0; i < made_count && i < 8; i++)
        if (strcmp(made_meshes[i].id, id) == 0) return &made_meshes[i];
    return &none;
}

// Loads text to its end as the file of that id.
static cog_resource_state load(const char *id, const char *text) {
    file_text = text;
    *logged = '\0';
    made_count = 0;
    core_api->resources_load(&id, 1);
    cog_resource_state state;
    while ((state = core_api->get_resource_state(id)) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return state;
}

static int run_body(void *checks) {
    mount_file_bytes(get_file);
    core_api->on_log(keep_log, nullptr);
    core_api->set_log_level(COG_LOG_INFO);
    ((void (*)(void))checks)();
    return 0;
}

// Runs checks in this child's engine, composed already.
static void run(void (*checks)(void)) {
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, (void *)checks));
}

static void run_with_mesh_anim(void (*checks)(void)) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_api_register(COG_MESH_ANIM_API, wrap_mesh_anim, nullptr);
    run(checks);
}

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// ---- how far they move a vertex

static const float expected_moves[12][4][3] = {
    {{1, 2, 3}, {}, {4, 5, 6}, {}},
    {{0, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 1}}, // every other of the positions and the normals
    {{127, -127, 0}, {0, -128, 0}, {1, 2, 3}, {}},
    {{1, -1, 0}, {0, -1, 0}, {1 / 127.0f, 2 / 127.0f, 3 / 127.0f}, {}},
    {{127 / 255.0f, 129 / 255.0f, 0}, {0, 128 / 255.0f, 0}, {1 / 255.0f, 2 / 255.0f, 3 / 255.0f}, {}},
    {{32767, 0, -32767}, {}, {5, -6, 7}, {}},
    {{1, 0, -1}, {}, {5 / 32767.0f, -6 / 32767.0f, 7 / 32767.0f}, {}},
    {{32767, 0, 32769}, {}, {5, 65530, 7}, {}},
    {}, // of no data
    {{}, {7, 8, 9}, {0, 0, 1}, {}},
    {{1, 2, 3}, {7, 8, 9}, {0, 0, 1}, {}},
    {{0, 0, 2}, {0, 0, 2}, {0, 0, 2}, {0, 0, 2}},
};

static void check_forms(void) {
    CHECK_EQ_INT(COG_RESOURCE_READY, load("face.gltf", forms_text));
    static const struct {
        const char *id;
        uint32_t vertex_count, normal_count;
    } meshes[] = {{"face.gltf#mesh/0/0", 4, 4}, {"face.gltf#mesh/0/1", 6, 6}, {"face.gltf#mesh/0/2", 4, 0}};
    static const uint32_t sources[6] = {0, 1, 2, 3, 0, 2}; // the edge's two again, for their other tangents
    for (uint32_t i = 0; i < 3; i++) {
        const made_mesh *made = find_made(meshes[i].id);
        CHECK_EQ_UINT(12, made->target_count);
        CHECK_EQ_UINT(meshes[i].normal_count * sizeof(cog_vec3), made->targets[0].normal_size);
        for (uint32_t target = 0; target < 12; target++) {
            CHECK_EQ_UINT(target == 8 ? 0 : meshes[i].vertex_count * sizeof(cog_vec3),
                          made->targets[target].position_size);
            for (uint32_t at = 0; at < meshes[i].vertex_count * 3; at++)
                CHECK_EQ_FLOAT(expected_moves[target][sources[at / 3]][at % 3],
                               made->targets[target].positions[at / 3][at % 3], 1e-6);
        }
    }
    CHECK(scene_api->mesh_get_extra(scene_api->mesh_get("face.gltf#mesh/0/1")));
}

TEST_CHILD(loads_every_form) {
    run_with_mesh_anim(check_forms);
}

TEST(a_files_targets_are_read_in_every_form_and_repeated_with_the_vertices_that_tangents_repeat) {
    CHECK_CHILD_PASSED(loads_every_form);
}

// ---- their names and weights, and what is left out

#define NAMES(names) "\"extras\": {\"targetNames\": [" names "]}"
#define MESH(more, primitives) "{" more "\"primitives\": [" primitives "]}"
#define WITH_NONE PRIMITIVE("", "", "")

static const char names_text[] = FILE_OF(
    "{\"mesh\": 0, \"weights\": [0.5, 1]}, {\"mesh\": 0}, {\"mesh\": 0, \"weights\": [0.5, 1, 2]}, {\"mesh\": 1}",
    // Its own names, before its primitive's.
    MESH(NAMES("\"Smile\", \"Bl\\u0069nk\", \"Lost\"") ", \"weights\": [0.25], ",
         PRIMITIVE("", MOVE("4") ", " MOVE("5"), ", " NAMES("\"Frown\""))) ", "
    // Its first primitive's, too few, one of which is no text.
    MESH("\"extras\": 5, \"weights\": [0, 0, 1], ", PRIMITIVE("", "{}, {}, {}", ", " NAMES("7, \"Jaw\""))) ", "
    // Two of one name, and one of another's number.
    MESH(NAMES("\"Same\", \"target/3\", \"Same\", \"Own\"") ", ", PRIMITIVE("", "{}, {}, {}, {}", "")) ", "
    // As many as each primitive has, of no names, with what cog does not move.
    MESH("", PRIMITIVE("", MOVE("4"), "") ", "
         PRIMITIVE("", MOVE("4") ", {\"TANGENT\": 4, \"TEXCOORD_0\": 2, \"COLOR_0\": 4}", "") ", " WITH_NONE), "");

static void check_target(const char *id, uint32_t target, const char *name, float weight) {
    const made_mesh *made = find_made(id);
    CHECK_EQ_STR(name, made->targets[target].name);
    CHECK_EQ_FLOAT(weight, made->targets[target].weight, 0);
}

static void check_names(void) {
    CHECK_EQ_INT(COG_RESOURCE_READY, load("a.gltf", names_text));
    CHECK_EQ_STR(
        "\"a.gltf\": textures[0] has no image that cog reads, so it counts as missing\n"
        "\"a.gltf\": meshes[1] names 1 of its 3 morph targets, so the others go by their numbers, from \"target/0\" "
        "on\n"
        "\"a.gltf\": meshes[2]: another of its morph targets goes by \"target/3\", so this one is \"target/1\"\n"
        "\"a.gltf\": meshes[2]: another of its morph targets goes by \"Same\", so this one is \"target/2\"\n"
        "\"a.gltf\": nodes[1] gives the morph targets of meshes[0] other weights than nodes[0], the first with it, "
        "whose it gets\n"
        "\"a.gltf\": the primitives of meshes[3] have different numbers of morph targets, so each is made with its "
        "own\n"
        "\"a.gltf\": its morph targets move more than positions and normals, TEXCOORD_0 among it, which cog does not, "
        "left out",
        logged);
    check_target("a.gltf#mesh/0/0", 0, "Smile", 0.5f);
    check_target("a.gltf#mesh/0/0", 1, "Blink", 1);
    check_target("a.gltf#mesh/1/0", 0, "target/0", 0);
    check_target("a.gltf#mesh/1/0", 1, "Jaw", 0);
    check_target("a.gltf#mesh/1/0", 2, "target/2", 1);
    check_target("a.gltf#mesh/2/0", 0, "Same", 0);
    check_target("a.gltf#mesh/2/0", 3, "Own", 0);
    CHECK_EQ_UINT(1, find_made("a.gltf#mesh/3/0")->target_count);
    CHECK_EQ_UINT(2, find_made("a.gltf#mesh/3/1")->target_count);
    check_target("a.gltf#mesh/3/1", 1, "target/1", 0);
    CHECK_EQ_UINT(0, find_made("a.gltf#mesh/3/1")->targets[1].position_size);
    CHECK_EQ_UINT(5, made_count); // the primitive without any is made as any mesh is

    // For its motions alone their names are read, but nothing of their data, damaged here.
    traits_text = "{\"motions_only\": true}";
    CHECK_EQ_INT(COG_RESOURCE_READY,
                 load("b.gltf", FILE_OF("{\"mesh\": 0}", MESH(NAMES("\"A\", \"A\"") ", ",
                                                              PRIMITIVE("", MOVE("16") ", {\"COLOR_0\": 4}", "")),
                                        ", " OF("0", "312", "5126", ""))));
    CHECK_EQ_STR("\"b.gltf\": meshes[0]: another of its morph targets goes by \"A\", so this one is \"target/1\"",
                 logged);
    CHECK_EQ_UINT(0, made_count);
    traits_text = nullptr;
}

TEST_CHILD(loads_target_names) {
    run_with_mesh_anim(check_names);
}

TEST(targets_have_the_files_names_and_its_first_nodes_weights_with_a_warning_for_what_does_not_fit) {
    CHECK_CHILD_PASSED(loads_target_names);
}

static void check_without_mesh_anim(void) {
    CHECK_EQ_INT(COG_RESOURCE_READY, load("a.gltf", FILE_OF("{\"mesh\": 0}", MESH("", PRIMITIVE("", MOVE("4"), "")),
                                                            "")));
    CHECK_EQ_STR("\"a.gltf\": textures[0] has no image that cog reads, so it counts as missing\n"
                 "\"a.gltf\": cog.mesh_anim is not registered, so its meshes are made without their morph targets",
                 logged);
    CHECK_EQ_FLOAT(1, scene_api->mesh_get_bounds(scene_api->mesh_get("a.gltf#mesh/0/0")).max.x, 0);
}

TEST_CHILD(loads_without_targets) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_without_mesh_anim);
}

TEST(a_model_loads_without_its_targets_in_a_game_without_mesh_anim) {
    CHECK_CHILD_PASSED(loads_without_targets);
}

// ---- what fails the file, and what is too many

#define BROKEN(targets, more_accessors) FILE_OF("{\"mesh\": 0}", MESH("", PRIMITIVE("", targets, "")), more_accessors)

static const struct {
    const char *text, *problem;
} broken_files[] = {
    {BROKEN("{}, " MOVE("16"), ", " NO_DATA("5", "")),
     "meshes[0].primitives[0].targets[1]: its POSITION has 5 elements, and the primitive's POSITION 4"},
    {BROKEN("{\"NORMAL\": 16}", ""), "meshes[0].primitives[0].targets[0]: its NORMAL names no accessor"},
    {BROKEN("{\"NORMAL\": 2}", ""), "meshes[0].primitives[0].targets[0]: its NORMAL is no VEC3"},
    {BROKEN(MOVE("16"), ", " OF("0", "316", "5126", "")), "accessors[16] goes past the end of bufferViews[0]"},
    // Sparse, by positions' own numbers, the last of which are past the vertices.
    {BROKEN(MOVE("16"), ", " NO_DATA("4", ", \"sparse\": {\"count\": 2, \"indices\": {\"bufferView\": 0, "
                                          "\"byteOffset\": 188, \"componentType\": 5123}, \"values\": "
                                          "{\"bufferView\": 0}}")),
     "accessors[16].sparse changes element 16256 of its 4"},
    {BROKEN(MOVE("16"), ", " OF("0", "312", "5126", "")),
     "meshes[0].primitives[0]: mesh_anim_api->morph_mesh_create: target \"target/0\": positions has a number that is "
     "not finite"},
};

// A file of a mesh of vertex_count vertices, which have no data, and target_count targets.
static const char *write_many(char *text, size_t size, const char *vertex_count, uint32_t target_count) {
    size_t used = (size_t)snprintf(text, size, "{\"asset\": {\"version\": \"2.0\"}, \"accessors\": ["
                                               NO_DATA("%s", "") "], \"meshes\": [{\"primitives\": [{\"attributes\": "
                                               "{\"POSITION\": 0}, \"targets\": [{}", vertex_count);
    for (uint32_t i = 1; i < target_count; i++) used += (size_t)snprintf(text + used, size - used, ",{}");
    snprintf(text + used, size - used, "]}]}]}");
    return text;
}

static void check_broken(void) {
    core_api->set_log_level(COG_LOG_ERROR);
    for (uint32_t i = 0; i < sizeof broken_files / sizeof *broken_files; i++) {
        char id[32], expected[256];
        snprintf(id, sizeof id, "%u.gltf", i);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, load(id, broken_files[i].text));
        snprintf(expected, sizeof expected, "\"%s\": %s", id, broken_files[i].problem);
        CHECK(strstr(logged, expected));
    }
    char text[2048];
    CHECK_EQ_INT(COG_RESOURCE_FAILED, load("large.gltf", write_many(text, sizeof text, "174763", 256)));
    CHECK_EQ_STR("\"large.gltf\": meshes[0].primitives[0]: with them, the model's morph targets hold more than 1024 MB",
                 logged);

    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(COG_RESOURCE_READY, load("many.gltf", write_many(text, sizeof text, "3", 257)));
    CHECK_EQ_STR("\"many.gltf\": meshes[0] has 257 morph targets, and is made with the first 256", logged);
    CHECK_EQ_UINT(256, find_made("many.gltf#mesh/0/0")->target_count);
}

TEST_CHILD(loads_broken_targets) {
    run_with_mesh_anim(check_broken);
}

TEST(wrong_targets_fail_the_file_and_those_past_the_most_a_mesh_has_are_left_out) {
    CHECK_CHILD_PASSED(loads_broken_targets);
}

const char *get_target_names_text(void) {
    return names_text;
}
