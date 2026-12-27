// Models loaded as prefabs (architecture.md, Models), each file a text here, or bytes made of one: as a .gltf and as a
// .glb, what the prefab and its mesh are made of, a copy drawn, its nodes' tree, names and transforms, and what fails a
// file, by its message.
// cog_test_run runs once per process, so each body is a child's, on headless but where only pixels tell.

#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <stdio.h>
#include <string.h>

// ---- the files

// A triangle: 36 bytes of 3 positions, (0, 0, 0), (1, 0, 0) and (0, 1, 0), then 6 of its 16-bit indices, 0, 1 and 2.
#define TRIANGLE_BASE64 "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAABAAIA"
static const float triangle_positions[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
static const uint16_t triangle_indices[3] = {0, 1, 2};

#define ASSET "{\"version\": \"2.0\"}"
#define NODES "{\"mesh\": 0}"
#define PRIMITIVE "{\"attributes\": {\"POSITION\": 0}, \"indices\": 1}"
#define POSITIONS "{\"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}"
#define INDICES "{\"bufferView\": 1, \"componentType\": 5123, \"count\": 3, \"type\": \"SCALAR\"}"
#define VIEWS "{\"buffer\": 0, \"byteLength\": 36}, {\"buffer\": 0, \"byteOffset\": 36, \"byteLength\": 6}"
#define PACKED_BUFFER "{\"byteLength\": 42}"
#define BUFFER "{\"byteLength\": 42, \"uri\": \"data:application/octet-stream;base64," TRIANGLE_BASE64 "\"}"

// The extras stand where glTF lets anything stand, and are passed over.
#define MODEL(asset, nodes, primitive, accessors, views, buffers)                                                      \
    "{\"asset\": " asset ", \"extras\": [{\"buffers\": 1}],\n"                                                         \
    "\"nodes\": [" nodes "],\n"                                                                                        \
    "\"meshes\": [{\"primitives\": [" primitive "]}],\n"                                                               \
    "\"accessors\": [" accessors "],\n"                                                                                \
    "\"bufferViews\": [" views "],\n"                                                                                  \
    "\"buffers\": [" buffers "]}\n"

#define TRIANGLE(buffer) MODEL(ASSET, NODES, PRIMITIVE, POSITIONS ", " INDICES, VIEWS, buffer)

// A .glb being made: its header, then each chunk.
typedef struct packed_file {
    _Alignas(uint32_t) uint8_t bytes[1024];
    uint32_t size;
} packed_file;

static void add_uint32(packed_file *file, uint32_t value) {
    memcpy(file->bytes + file->size, &value, sizeof value);
    file->size += sizeof value;
}

// Adds a chunk, filled up to a multiple of 4 bytes with spaces, as a JSON's is.
static void add_chunk(packed_file *file, const char *type, const void *bytes, uint32_t size) {
    const uint32_t padded_size = (size + 3) / 4 * 4;
    add_uint32(file, padded_size);
    memcpy(file->bytes + file->size, type, 4);
    memset(file->bytes + file->size + 4, ' ', padded_size);
    memcpy(file->bytes + file->size + 4, bytes, size);
    file->size += 4 + padded_size;
}

// The triangle's file as a .glb of a glTF version, its data packed inside it where has_data.
static cog_bytes make_packed_file(uint32_t version, bool has_data) {
    static packed_file file;
    static const char json[] = TRIANGLE(PACKED_BUFFER);
    file = (packed_file){};
    memcpy(file.bytes, "glTF", 4);
    file.size = 4;
    add_uint32(&file, version);
    add_uint32(&file, 0);
    add_chunk(&file, "JSON", json, sizeof json - 1);
    uint8_t data[42];
    memcpy(data, triangle_positions, 36);
    memcpy(data + 36, triangle_indices, 6);
    if (has_data) add_chunk(&file, "BIN", data, sizeof data);
    memcpy(file.bytes + 8, &file.size, 4);
    return (cog_bytes){file.bytes, file.size};
}

static cog_bytes file_bytes; // the file loaded, whatever its id

// The files beside it, the triangle's data in two.
static cog_bytes get_file(const char *path) {
    if (strcmp(path, "models/hero 1.bin") == 0) return (cog_bytes){triangle_positions, sizeof triangle_positions};
    if (strcmp(path, "shared/indices.bin") == 0) return (cog_bytes){triangle_indices, sizeof triangle_indices};
    return strstr(path, ".traits") || strstr(path, ".bin") ? (cog_bytes){} : file_bytes;
}

// ---- running

static char logged[1024];

static void keep_log(void *, cog_log_level level, const char *text) {
    if (level < COG_LOG_WARN) return;
    size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

// Loads bytes to its end as the file of that id.
static cog_prefab load(const char *id, cog_bytes bytes) {
    file_bytes = bytes;
    *logged = '\0';
    cog_prefab prefab = ecs_api->prefab_get(id);
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return prefab;
}

static cog_bytes get_text_bytes(const char *text) {
    return (cog_bytes){text, strlen(text)};
}

static int run_body(void *checks) {
    mount_file_bytes(get_file);
    ((void (*)(void))checks)();
    return 0;
}

// Runs checks in this child's engine, composed already.
static void run(void (*checks)(void)) {
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {64, 64}, .offscreen = true, .no_audio = true}, run_body,
                                 (void *)checks));
}

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// ---- what a model is made of

// What scene was last given to make a mesh of, by a wrapper of it, as a game's plugin wraps an api.
static struct {
    cog_resource res;
    cog_mesh_layout layout;
    float positions[9];
    uint32_t indices[3];
    size_t vertices_size, indices_size;
} made_mesh;

static const cog_scene_api *wrapped_scene;

static cog_mesh note_mesh(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices) {
    made_mesh = (typeof(made_mesh)){
        .res = res, .layout = layout, .vertices_size = vertices.size, .indices_size = indices.size};
    if (vertices.size <= sizeof made_mesh.positions) memcpy(made_mesh.positions, vertices.ptr, vertices.size);
    if (indices.size == sizeof made_mesh.indices) memcpy(made_mesh.indices, indices.ptr, indices.size);
    return wrapped_scene->mesh_create(res, layout, vertices, indices);
}

static void *wrap_scene(void *, const void *current, uint32_t *) {
    static cog_scene_api api;
    wrapped_scene = current;
    api = *wrapped_scene;
    api.mesh_create = note_mesh;
    return &api;
}

// Checks the prefab of the triangle's file, loaded as id, and the mesh it was made with.
static void check_triangle(const char *id, cog_bytes bytes) {
    const cog_prefab prefab = load(id, bytes);
    CHECK_EQ_STR("", logged);
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(prefab, false));
    char mesh_id[64];
    snprintf(mesh_id, sizeof mesh_id, "%s#mesh/0/0", id);
    const cog_mesh mesh = scene_api->mesh_get(mesh_id);
    const cog_mesh *shown = ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->mesh_component());
    CHECK(shown);
    CHECK_EQ_UINT(mesh.id, shown->id);
    CHECK(ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->node_component()));
    CHECK(ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->transform_component()));
    CHECK(!ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->material_component()));

    CHECK_EQ_UINT(mesh.id, made_mesh.res.id);
    CHECK_EQ_UINT(COG_GFX_VERTEX_FLOAT32X3, made_mesh.layout.formats[0]);
    CHECK_EQ_UINT(COG_GFX_VERTEX_NONE, made_mesh.layout.formats[1]);
    CHECK_EQ_UINT(sizeof triangle_positions, made_mesh.vertices_size);
    CHECK(memcmp(triangle_positions, made_mesh.positions, sizeof triangle_positions) == 0);
    CHECK_EQ_UINT(sizeof made_mesh.indices, made_mesh.indices_size);
    for (uint32_t i = 0; i < 3; i++) CHECK_EQ_UINT(triangle_indices[i], made_mesh.indices[i]);
}

static void check_containers(void) {
    core_api->on_log(keep_log, nullptr);
    check_triangle("models/hero.gltf", get_text_bytes(TRIANGLE(BUFFER)));
    // Told by its bytes, and not by its name.
    check_triangle("hero.glb", make_packed_file(2, true));
    check_triangle("named_wrong.glb", get_text_bytes(TRIANGLE(BUFFER)));
    // Its data in files beside it, one after another, with one in the JSON between them.
    check_triangle("models/beside.gltf",
                   get_text_bytes(MODEL(ASSET, NODES, PRIMITIVE, POSITIONS ", " INDICES,
                                        "{\"buffer\": 0, \"byteLength\": 36}, {\"buffer\": 2, \"byteLength\": 6}",
                                        "{\"byteLength\": 36, \"uri\": \"hero%201.bin\"}, " BUFFER
                                        ", {\"byteLength\": 6, \"uri\": \"../shared/./indices.bin\"}")));
}

TEST_CHILD(loads_a_triangle) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_containers);
}

TEST(a_model_is_a_prefab_with_its_mesh_whichever_way_its_file_holds_it) {
    CHECK_CHILD_PASSED(loads_a_triangle);
}

// The first and the third position alone, 24 bytes apart, and 8-bit indices of a triangle and one more.
static void check_strided_mesh(void) {
    core_api->on_log(keep_log, nullptr);
    file_bytes = get_text_bytes(MODEL(
        ASSET, NODES, PRIMITIVE,
        "{\"bufferView\": 0, \"componentType\": 5126, \"count\": 2, \"type\": \"VEC3\"}, "
        "{\"bufferView\": 1, \"byteOffset\": 34, \"componentType\": 5121, \"count\": 4, \"type\": \"SCALAR\"}",
        "{\"buffer\": 0, \"byteLength\": 36, \"byteStride\": 24}, "
        "{\"buffer\": 0, \"byteOffset\": 2, \"byteLength\": 40}", BUFFER));
    const cog_mesh mesh = scene_api->mesh_get("strided.gltf#mesh/0/0");
    while (core_api->get_resource_state("strided.gltf") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK_EQ_STR("", logged);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("strided.gltf"));
    CHECK_EQ_UINT(mesh.id, made_mesh.res.id);
    CHECK_EQ_UINT(24, made_mesh.vertices_size);
    CHECK(memcmp(triangle_positions, made_mesh.positions, 12) == 0);
    CHECK(memcmp(triangle_positions + 6, made_mesh.positions + 3, 12) == 0);
    CHECK_EQ_UINT(12, made_mesh.indices_size);
    CHECK_EQ_UINT(0, made_mesh.indices[0]);
    CHECK_EQ_UINT(0, made_mesh.indices[1]);
    CHECK_EQ_UINT(1, made_mesh.indices[2]);
}

TEST_CHILD(loads_a_strided_mesh) {
    test_register_headless();
    cog_gltf_loader_register();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_strided_mesh);
}

TEST(a_mesh_had_by_its_sub_id_alone_reads_its_elements_by_their_stride_and_whole_triangles_only) {
    CHECK_CHILD_PASSED(loads_a_strided_mesh);
}

// ---- a copy, drawn

// The colour in the middle of the next frame, its bytes in the target's order; 0 where no more frames come.
static uint32_t read_middle_pixel(void) {
    const cog_gfx_readback readback = gfx_api->read_frame();
    while (gfx_api->readback_poll(readback) == COG_GFX_READBACK_PENDING)
        if (!platform_api->test_step()) return 0;
    const cog_size size = gfx_api->readback_get_size(readback);
    const cog_bytes pixels = gfx_api->readback_get_data(readback);
    uint32_t pixel = 0;
    const size_t middle = ((size_t)(size.h / 2) * (size_t)size.w + (size_t)(size.w / 2)) * 4;
    if (middle + 4 <= pixels.size) memcpy(&pixel, (const uint8_t *)pixels.ptr + middle, 4);
    gfx_api->readback_close(readback);
    return pixel;
}

static cog_scene drawn_scene;

static void update_scene(void *) {
    scene_api->update(drawn_scene);
}

static void check_drawn_copy(void) {
    const cog_world world = ecs_api->world_create();
    drawn_scene = scene_api->create(world);
    scene_api->set_ambient_light(drawn_scene, (cog_vec3){1, 1, 1});
    platform_api->on_update(update_scene, nullptr);
    const cog_prefab prefab = load("hero.gltf", get_text_bytes(TRIANGLE(BUFFER)));

    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 0, 255}};
    // The triangle's middle in the target's, in front of the camera.
    const cog_transform eye = {{0, 0, 10}, cog_quat_identity(), {1, 1, 1}};
    const cog_transform place = {{-20, -20, 0}, cog_quat_identity(), {100, 100, 100}};
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&eye, &camera}, 2, nullptr);
    CHECK(ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1,
                                     .components = (const cog_component[]){scene_api->transform_component()},
                                     .values = (const void *const[]){&place}, .component_count = 1}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    // Black until the shader's variant for the mesh is ready, however long that takes.
    uint32_t pixel;
    do {
        pixel = read_middle_pixel();
        CHECK(pixel);
    } while (pixel == 0xff000000);
    CHECK_EQ_UINT(0xffffffff, pixel);
}

TEST_CHILD(draws_a_copy) {
    test_register_builtins();
    cog_plugin_register_builtins_3d();
    run(check_drawn_copy);
}

TEST(a_copy_of_a_model_shows_its_mesh) {
    CHECK_CHILD_PASSED(draws_a_copy);
}

// ---- the tree

// A model of nodes alone, and one whose nodes have meshes: 0 of one primitive, 1 of three.
#define TREE(fields) "{\"asset\": " ASSET ", " fields "}"
#define TREE_WITH_MESHES(fields)                                                                                       \
    TREE("\"meshes\": [{\"primitives\": [" PRIMITIVE "]}, {\"primitives\": ["                                          \
         "{\"attributes\": {\"POSITION\": 0}, \"material\": 1}, "                                                      \
         "{\"attributes\": {\"POSITION\": 0}, \"material\": 0}, " PRIMITIVE "]}], "                                    \
         "\"materials\": [{}, {\"name\": \"glass\"}], \"accessors\": [" POSITIONS ", " INDICES "], "                   \
         "\"bufferViews\": [" VIEWS "], \"buffers\": [" BUFFER "], " fields)

// A node told from the others by its x, and what else it has.
#define NODE(x, fields) "{\"translation\": [" #x ", 0, 0]" fields "}"

static const struct {
    const char *text;
    const char *outline; // as outline_copy writes it
    const char *log;
} trees[] = {
    // One top node is the root; several, or none, get one of the loader's, at 0.
    {TREE("\"nodes\": [" NODE(1, ", \"children\": [2, 1]") ", " NODE(2, "") ", " NODE(3, "") "]"), "1(3 2)", ""},
    {TREE("\"nodes\": [" NODE(1, ", \"children\": [2]") ", " NODE(2, "") ", " NODE(3, "") "]"), "0(1(3) 2)", ""},
    {TREE("\"nodes\": []"), "0", ""},
    // One of several primitives has a child for each, after its own.
    {TREE_WITH_MESHES("\"nodes\": [" NODE(1, ", \"mesh\": 1, \"children\": [1]") ", " NODE(2, ", \"mesh\": 0") "]"),
     "1(2#0/0 0#1/0 0#1/1 0#1/2)", ""},
    // The file's own scene is followed, in its order, or its first, and the others are named.
    {TREE("\"scene\": 1, \"scenes\": [{\"name\": \"old\", \"nodes\": [0]}, {\"nodes\": [2, 1]}, {}], "
          "\"nodes\": [" NODE(1, "") ", " NODE(2, "") ", " NODE(3, "") "]"),
     "0(3 2)", "\"trees/4.gltf\" is made of scenes[1], and leaves out scenes[0] \"old\", scenes[2] \"\""},
    {TREE("\"scenes\": [{\"nodes\": [1]}, {}], \"nodes\": [" NODE(1, "") ", " NODE(2, "") "]"), "2",
     "\"trees/5.gltf\" is made of scenes[0], and leaves out scenes[1] \"\""},
    // One whose parent is outside the scene stands without it, as Kenney's do.
    {TREE("\"scenes\": [{\"nodes\": [1]}], \"nodes\": [" NODE(1, ", \"children\": [1]") ", "
          NODE(2, ", \"children\": [2]") ", " NODE(3, "") "]"),
     "2(3)", ""},
    // One named with a node two above it, or twice, stands once.
    {TREE("\"scenes\": [{\"nodes\": [2, 0, 0]}], \"nodes\": [" NODE(1, ", \"children\": [1]") ", "
          NODE(2, ", \"children\": [2]") ", " NODE(3, "") "]"),
     "1(2(3))", ""},
};

// Writes the node, by its x, and its mesh's sub-id, then those below it.
static void outline_node(cog_world world, cog_entity node, char *outline, size_t size) {
    const cog_transform *transform = ecs_api->entity_read(world, node, scene_api->transform_component());
    const cog_mesh *mesh = ecs_api->entity_read(world, node, scene_api->mesh_component());
    const char *id = mesh ? core_api->resource_id_of(mesh->id) : nullptr;
    size_t used = strlen(outline);
    snprintf(outline + used, size - used, "%g%s%s", (double)transform->position.x, id ? "#" : "",
             id ? strstr(id, "#mesh/") + 6 : "");
    const cog_entity first = scene_api->node_get_first_child(world, node);
    for (cog_entity child = first; child.index; child = scene_api->node_get_next_sibling(world, child)) {
        used = strlen(outline);
        snprintf(outline + used, size - used, child.index == first.index ? "(" : " ");
        outline_node(world, child, outline, size);
    }
    used = strlen(outline);
    if (first.index) snprintf(outline + used, size - used, ")");
}

// Writes the tree of a copy of the prefab, "1(2 3(4))".
static void outline_copy(cog_world world, cog_prefab prefab, char *outline, size_t size) {
    cog_entity root;
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1, .roots = &root}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    outline_node(world, root, outline, size);
}

static void keep_info_log(void *, cog_log_level, const char *text) {
    snprintf(logged, sizeof logged, "%s", text);
}

static void check_trees(void) {
    const cog_world world = ecs_api->world_create();
    scene_api->create(world);
    core_api->set_log_level(COG_LOG_INFO);
    core_api->on_log(keep_info_log, nullptr);
    for (uint32_t i = 0; i < sizeof trees / sizeof *trees; i++) {
        char id[32], outline[128] = "";
        snprintf(id, sizeof id, "trees/%u.gltf", i);
        const cog_prefab prefab = load(id, get_text_bytes(trees[i].text));
        CHECK_EQ_STR(trees[i].log, logged);
        outline_copy(world, prefab, outline, sizeof outline);
        CHECK_EQ_STR(trees[i].outline, outline);
    }
}

TEST_CHILD(loads_trees) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_trees);
}

TEST(a_model_has_the_tree_of_its_files_scene_under_one_root) {
    CHECK_CHILD_PASSED(loads_trees);
}

// The x of the first of that name, below an entity or {0}; -1 for none.
static float find_x(cog_prefab prefab, cog_entity below, const char *name) {
    const cog_entity found = ecs_api->prefab_find(prefab, below, name);
    if (!found.index) return -1;
    return ((const cog_transform *)ecs_api->prefab_read(prefab, found, scene_api->transform_component()))->position.x;
}

static void check_names(void) {
    core_api->on_log(keep_log, nullptr);
    const cog_prefab prefab = load(
        "names.gltf", get_text_bytes(TREE_WITH_MESHES(
                          "\"nodes\": [" NODE(1, ", \"name\": \"Car \\u00e9\\\"1\\\"\", \"mesh\": 1, "
                                                 "\"children\": [1, 2]") ", "
                          NODE(2, ", \"name\": \"wheel\", \"children\": [3]") ", " NODE(3, ", \"name\": \"wheel\"") ", "
                          NODE(4, ", \"name\": \"wheel\", \"extensions\": {\"KHR_node_visibility\": "
                                  "{\"visible\": false}}") "]")));
    CHECK_EQ_STR("", logged);
    CHECK_EQ_FLOAT(1, find_x(prefab, (cog_entity){}, "Car é\"1\""), 0);
    CHECK_EQ_FLOAT(2, find_x(prefab, (cog_entity){}, "wheel"), 0);
    const cog_entity wheel = ecs_api->prefab_find(prefab, (cog_entity){}, "wheel");
    CHECK_EQ_FLOAT(4, find_x(prefab, wheel, "wheel"), 0);
    // A primitive's child, by its material's name.
    const cog_entity glass = ecs_api->prefab_find(prefab, (cog_entity){}, "glass");
    const cog_mesh *mesh = ecs_api->prefab_read(prefab, glass, scene_api->mesh_component());
    CHECK(mesh);
    CHECK_EQ_UINT(scene_api->mesh_get("names.gltf#mesh/1/0").id, mesh->id);

    // The hidden one alone says whether it is seen.
    const cog_component visibility = scene_api->visibility_component();
    const cog_entity below = ecs_api->prefab_find(prefab, wheel, "wheel");
    const cog_visibility *hidden = ecs_api->prefab_read(prefab, below, visibility);
    CHECK(hidden);
    CHECK(!hidden->visible);
    CHECK_EQ_UINT(1, hidden->layers);
    CHECK(!ecs_api->prefab_read(prefab, wheel, visibility));
    CHECK(!ecs_api->prefab_read(prefab, glass, visibility));
}

TEST_CHILD(loads_names) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_names);
}

TEST(a_node_and_a_primitives_child_are_found_by_name_and_a_hidden_node_is_not_visible) {
    CHECK_CHILD_PASSED(loads_names);
}

// Checks what the root of a file whose one node has these fields moves points by, against a matrix by columns.
static void check_moved(uint32_t index, const char *fields, const float expected[16]) {
    char id[32], text[512];
    snprintf(id, sizeof id, "moved/%u.gltf", index);
    snprintf(text, sizeof text, TREE("\"nodes\": [{\"name\": \"Arm\", %s}]"), fields);
    const cog_prefab prefab = load(id, get_text_bytes(text));
    const cog_transform *made = ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->transform_component());
    CHECK(made);
    const cog_mat4 matrix = cog_mat4_trs(made->position, made->rotation, made->scale);
    for (int i = 0; i < 16; i++) CHECK_EQ_FLOAT(expected[i], matrix.m[i], 1e-5f);
}

static void check_transforms(void) {
    core_api->on_log(keep_log, nullptr);
    // A quarter turn about z, and a negative scale kept.
    check_moved(0, "\"translation\": [1, 2, 3], \"rotation\": [0, 0, 0.70710678, 0.70710678], \"scale\": [2, -3, 4]",
                (const float[16]){0, 2, 0, 0, 3, 0, 0, 0, 0, 0, 4, 0, 1, 2, 3, 1});
    // Its like as a matrix, a half turn, which no axis moves off its line, and one flattened.
    check_moved(1, "\"matrix\": [0, 2, 0, 0, 3, 0, 0, 0, 0, 0, 4, 0, 1, 2, 3, 1]",
                (const float[16]){0, 2, 0, 0, 3, 0, 0, 0, 0, 0, 4, 0, 1, 2, 3, 1});
    check_moved(2, "\"matrix\": [-1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]",
                (const float[16]){-1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
    check_moved(3, "\"matrix\": [0, 0, 0, 0, 0, 0, 5, 0, 0, -1, 0, 0, 0, 0, 0, 1]",
                (const float[16]){0, 0, 0, 0, 0, 0, 5, 0, 0, -1, 0, 0, 0, 0, 0, 1});
    CHECK_EQ_STR("", logged);
    // Its x and y, each of length 1, lean toward each other alike, so neither is turned: each keeps what lies along it.
    check_moved(4, "\"matrix\": [0.94868330, 0.31622777, 0, 0, 0.31622777, 0.94868330, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]",
                (const float[16]){0.94868330f, 0, 0, 0, 0, 0.94868330f, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
    CHECK_EQ_STR("\"moved/4.gltf\": nodes[0] \"Arm\": its matrix is skewed, so it gets the nearest position, rotation "
                 "and scale", logged);
}

TEST_CHILD(loads_transforms) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_transforms);
}

TEST(a_nodes_matrix_is_split_into_position_rotation_and_scale_the_nearest_for_a_skewed_one) {
    CHECK_CHILD_PASSED(loads_transforms);
}

// A crafted file: each node below the one before it, and the scene naming them all, the last one first.
static void check_deep_tree(void) {
    constexpr uint32_t count = 50'000;
    core_api->on_log(keep_log, nullptr);
    const size_t size = count * 40 + 128;
    char *text = core_api->alloc(size);
    size_t used = (size_t)snprintf(text, size, "{\"asset\": " ASSET ", \"nodes\": [{");
    for (uint32_t i = 1; i < count; i++)
        used += (size_t)snprintf(text + used, size - used, "\"children\": [%u]}, {", i);
    used += (size_t)snprintf(text + used, size - used, "\"name\": \"bottom\"}], \"scenes\": [{\"nodes\": [%u",
                             count - 1);
    for (uint32_t i = count - 1; i > 0; i--) used += (size_t)snprintf(text + used, size - used, ", %u", i - 1);
    snprintf(text + used, size - used, "]}]}");
    const cog_prefab prefab = load("deep.gltf", get_text_bytes(text));
    CHECK_EQ_STR("", logged);
    CHECK_EQ_FLOAT(0, find_x(prefab, (cog_entity){}, "bottom"), 0);
    core_api->free(text);
}

TEST_CHILD(loads_a_deep_tree) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_deep_tree);
}

TEST(a_file_of_nodes_far_below_one_another_loads) {
    CHECK_CHILD_PASSED(loads_a_deep_tree);
}

// ---- what fails

// The triangle's file but for one part of it.
#define WITH_ASSET(asset) MODEL(asset, NODES, PRIMITIVE, POSITIONS ", " INDICES, VIEWS, BUFFER)
#define WITH_NODES(nodes) MODEL(ASSET, nodes, PRIMITIVE, POSITIONS ", " INDICES, VIEWS, BUFFER)
#define WITH_PRIMITIVE(primitive) MODEL(ASSET, NODES, primitive, POSITIONS ", " INDICES, VIEWS, BUFFER)
#define WITH_POSITIONS(positions) MODEL(ASSET, NODES, PRIMITIVE, positions ", " INDICES, VIEWS, BUFFER)
#define WITH_INDICES(indices) MODEL(ASSET, NODES, PRIMITIVE, POSITIONS ", " indices, VIEWS, BUFFER)
#define WITH_VIEWS(views) MODEL(ASSET, NODES, PRIMITIVE, POSITIONS ", " INDICES, views, BUFFER)
#define WITH_URI(uri) TRIANGLE("{\"byteLength\": 42, \"uri\": \"" uri "\"}")

// The largest number of 64 bits, which an addition to it wraps around.
#define LARGEST "18446744073709551615"

static const struct {
    const char *text, *problem;
} broken_files[] = {
    {"{\"asset\": " ASSET ",\n\"meshes\": [}", "line 2: expected an object"},
    {WITH_ASSET("{\"version\": \"1.0\"}"), "asset.version is 1.0, and cog reads 2.0"},
    {WITH_ASSET("{}"), "asset has no version, so it is no glTF that cog reads"},
    // Past the end, by a little and by a number that wraps.
    {WITH_VIEWS("{\"buffer\": 0, \"byteLength\": 36}, {\"buffer\": 0, \"byteOffset\": 37, \"byteLength\": 6}"),
     "bufferViews[1] goes past the end of buffers[0]"},
    {WITH_VIEWS("{\"buffer\": 0, \"byteOffset\": " LARGEST ", \"byteLength\": 36}"),
     "bufferViews[0] goes past the end of buffers[0]"},
    {WITH_POSITIONS("{\"bufferView\": 0, \"componentType\": 5126, \"count\": 4, \"type\": \"VEC3\"}"),
     "accessors[0] goes past the end of bufferViews[0]"},
    {WITH_POSITIONS("{\"bufferView\": 0, \"byteOffset\": " LARGEST
                    ", \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}"),
     "accessors[0] goes past the end of bufferViews[0]"},
    {WITH_POSITIONS("{\"bufferView\": 0, \"componentType\": 5126, \"count\": 1431655766, \"type\": \"VEC3\"}"),
     "accessors[0] goes past the end of bufferViews[0]"},
    {WITH_VIEWS("{\"buffer\": 0, \"byteLength\": 36, \"byteStride\": 4}"),
     "accessors[0]: its elements are larger than the byteStride of bufferViews[0]"},
    // 0x3f80 is half of the float 1.
    {WITH_INDICES("{\"bufferView\": 0, \"byteOffset\": 12, \"componentType\": 5123, \"count\": 3, "
                  "\"type\": \"SCALAR\"}"),
     "meshes[0].primitives[0]: index 1 is 16256, past its 3 vertices"},
    {WITH_INDICES("{\"bufferView\": 1, \"componentType\": 5123, \"count\": 2, \"type\": \"SCALAR\"}"),
     "meshes[0].primitives[0]: its indices make no triangle"},
    // What is not there, or of another kind.
    {WITH_NODES("{\"mesh\": 1}"), "nodes[0] names no mesh"},
    {WITH_NODES("{\"children\": [1]}"), "nodes[0] has a child that is no node"},
    {WITH_NODES("{\"children\": [2]}, {\"children\": [2]}, {}"),
     "nodes[2] is a child twice, of nodes[0] and of nodes[1]"},
    // A round apart from the rest, with a node below it.
    {WITH_NODES("{}, {}, {\"children\": [3]}, {\"children\": [2, 1]}"),
     "nodes[2] is below itself: its parents go round"},
    {WITH_NODES("{\"scale\": [1, 1]}"), "line 2: 2 numbers, where 3 are due"},
    {TREE("\"scenes\": [{\"nodes\": [0]}]"), "scenes[0] names no node"},
    {TREE("\"scene\": 0"), "scene names no scene"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 2}}"), "meshes[0].primitives[0] has no POSITION"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 0}, \"material\": 0}"),
     "meshes[0].primitives[0] names no material"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 1}}"),
     "meshes[0].primitives[0]: its POSITION is not of 3 floats"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 0}, \"indices\": 2}"),
     "meshes[0].primitives[0]: its indices name no accessor"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 0}, \"indices\": 0}"),
     "meshes[0].primitives[0]: its indices are not whole numbers from 0"},
    {WITH_POSITIONS("{\"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}"),
     "meshes[0].primitives[0]: its POSITION has no data"},
    {WITH_POSITIONS("{\"bufferView\": 2, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}"),
     "accessors[0] names no bufferView"},
    {WITH_POSITIONS("{\"bufferView\": 0, \"componentType\": 5124, \"count\": 3, \"type\": \"VEC3\"}"),
     "accessors[0] has no type, or no componentType of glTF's"},
    {WITH_VIEWS("{\"buffer\": 1, \"byteLength\": 36}"), "bufferViews[0] names no buffer"},
    {TRIANGLE(PACKED_BUFFER), "buffers[0] has no uri, and nothing is packed in the file"},
    {TRIANGLE("{\"byteLength\": 43, \"uri\": \"data:;base64," TRIANGLE_BASE64 "\"}"),
     "buffers[0] has 42 bytes of its 43"},
    {WITH_URI("data:;base64,AAA*"), "buffers[0]: its data is not in base64"},
    // The files beside it, from its folder, "broken".
    {WITH_URI("hero.bin"), "buffers[0]: its file \"broken/hero.bin\" is not found"},
    {WITH_URI("../shared/indices.bin"), "buffers[0] has 6 bytes of its 42"},
    {WITH_URI("../../hero.bin"), "buffers[0]: its uri leaves the game's root"},
    {WITH_URI("%2e%2e/%2e%2e/hero.bin"), "buffers[0]: its uri leaves the game's root"},
    {WITH_URI("/hero.bin"),
     "buffers[0]: its uri is an address or an absolute path, and not a file beside the model"},
    {WITH_URI("https://example.com/hero.bin"),
     "buffers[0]: its uri is an address or an absolute path, and not a file beside the model"},
    {WITH_URI("hero%2.bin"), "buffers[0]: its uri is no path"},
    {WITH_URI("hero\\ud800.bin"), "buffers[0]: its uri is no path"},
};

// Checks that bytes fail as the index-th file, its log naming it and problem alone.
static void check_failing(uint32_t index, cog_bytes bytes, const char *problem) {
    char id[32], expected[256];
    snprintf(id, sizeof id, "broken/%u.gltf", index);
    snprintf(expected, sizeof expected, "\"%s\": %s", id, problem);
    const cog_prefab prefab = load(id, bytes);
    CHECK_EQ_STR(expected, logged);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(prefab, false));
}

static void check_broken_files(void) {
    constexpr uint32_t text_count = sizeof broken_files / sizeof *broken_files;
    core_api->on_log(keep_log, nullptr);
    for (uint32_t i = 0; i < text_count; i++)
        check_failing(i, get_text_bytes(broken_files[i].text), broken_files[i].problem);

    check_failing(text_count, make_packed_file(1, true), "the .glb is of glTF version 1, and cog reads 2");
    check_failing(text_count + 1, make_packed_file(2, false),
                  "buffers[0] has no uri, and nothing is packed in the file");
    cog_bytes cut = make_packed_file(2, true);
    char problem[128];
    snprintf(problem, sizeof problem, "the .glb is cut short: it has %zu bytes of its %zu", cut.size - 1, cut.size);
    cut.size--;
    check_failing(text_count + 2, cut, problem);
    check_failing(text_count + 3, (cog_bytes){cut.ptr, 11}, "the .glb is cut short in its header");
    // Its JSON's size, made the largest there is.
    memset((uint8_t *)cut.ptr + 12, 0xff, 4);
    cut.size++;
    check_failing(text_count + 4, cut, "the .glb's chunk at byte 12 goes past its end");
}

TEST_CHILD(loads_broken_files) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_broken_files);
}

TEST(a_broken_file_fails_its_model_naming_the_place) {
    CHECK_CHILD_PASSED(loads_broken_files);
}

// ---- a composition without what a model is made of

static const char *missing_api; // the one this child leaves out

static void *drop_api(void *, const void *, uint32_t *) {
    return nullptr;
}

static void check_missing_api(void) {
    core_api->on_log(keep_log, nullptr);
    file_bytes = get_text_bytes(TRIANGLE(BUFFER));
    const char *id = "hero.gltf";
    core_api->resources_load(&id, 1);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    char expected[128];
    snprintf(expected, sizeof expected, "\"hero.gltf\": a model needs %s, which is not registered", missing_api);
    CHECK_EQ_STR(expected, logged);
}

static void run_without(const char *api) {
    test_register_headless();
    cog_gltf_loader_register();
    missing_api = api;
    cog_api_register(api, drop_api, nullptr);
    run(check_missing_api);
}

TEST_CHILD(loads_without_ecs) {
    run_without(COG_ECS_API);
}

TEST_CHILD(loads_without_scene) {
    run_without(COG_SCENE_API);
}

TEST_CHILD(loads_without_gfx) {
    run_without(COG_GFX_API);
}

TEST(a_model_fails_naming_the_api_that_the_game_did_not_register) {
    CHECK_CHILD_PASSED(loads_without_ecs);
    CHECK_CHILD_PASSED(loads_without_scene);
    CHECK_CHILD_PASSED(loads_without_gfx);
}
