// The levels of detail that an artist made in a model's file (architecture.md, Models, Levels in a file, and those cog
// makes): which objects are levels of which by their names, what becomes of the model's tree, its meshes and its
// materials, at what sizes they take over, where a level's vertices stand, and what is warned of. Each body is a
// child's, on headless.

#include "gltf/good_files.h"
#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- running

static const char *file_text, *traits_text; // of the model loaded, whatever its id; the latter NULL for none

static cog_bytes get_file(const char *path) {
    if (strstr(path, "data.bin")) return get_levels_data();
    const char *text = strstr(path, ".traits") ? traits_text : file_text;
    return text ? (cog_bytes){text, strlen(text)} : (cog_bytes){};
}

static char logged[1024];

static void keep_log(void *, cog_log_level, const char *text) {
    const size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

// A mesh made, with its triangles and the vertices of a small one.
typedef struct made_mesh {
    char id[40]; // past the model's own
    uint32_t triangle_count;
    float vertices[3][10];
    uint32_t indices[3];
    float target[3][3], target_normals[3][3];
} made_mesh;

static made_mesh made_meshes[32];
static uint32_t made_count; // atomically, since threads make them
static char lists[512]; // those made: of each its id, then each level's mesh, triangles and size, or its material
static char featured_materials[64]; // those made with features, each with its first

static const cog_scene_api *wrapped_scene;
static const cog_mesh_anim_api *wrapped_mesh_anim;

static const char *get_part(uint64_t id) {
    return strchr(core_api->resource_id_of(id), '#') + 1;
}

static made_mesh *note_mesh(cog_resource res, cog_bytes vertices, cog_bytes indices) {
    made_mesh *made = &made_meshes[__atomic_fetch_add(&made_count, 1, __ATOMIC_RELAXED) % 32];
    *made = (made_mesh){.triangle_count = (uint32_t)(indices.size / sizeof(uint32_t[3]))};
    snprintf(made->id, sizeof made->id, "%s", get_part(res.id));
    if (vertices.size == sizeof made->vertices) memcpy(made->vertices, vertices.ptr, vertices.size);
    if (indices.size == sizeof made->indices) memcpy(made->indices, indices.ptr, indices.size);
    return made;
}

static cog_mesh create_mesh(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices) {
    note_mesh(res, vertices, indices);
    return wrapped_scene->mesh_create(res, layout, vertices, indices);
}

static cog_mesh create_morph_mesh(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                                  const cog_morph_target *targets, uint32_t target_count) {
    made_mesh *made = note_mesh(res, vertices, indices);
    if (targets->positions.size == sizeof made->target && targets->normals.size == sizeof made->target_normals) {
        memcpy(made->target, targets->positions.ptr, sizeof made->target);
        memcpy(made->target_normals, targets->normals.ptr, sizeof made->target_normals);
    }
    return wrapped_mesh_anim->morph_mesh_create(res, layout, vertices, indices, targets, target_count);
}

static const made_mesh *find_made(const char *id) {
    for (uint32_t i = 0; i < made_count; i++)
        if (strcmp(made_meshes[i].id, id) == 0) return &made_meshes[i];
    return nullptr;
}

static cog_mesh_lods create_mesh_lods(cog_resource res, const cog_mesh_lod *lods, uint32_t count) {
    size_t used = strlen(lists);
    used += (size_t)snprintf(lists + used, sizeof lists - used, "%s%s:", used ? "; " : "", get_part(res.id));
    for (uint32_t i = 0; i < count; i++) {
        const made_mesh *made = lods[i].mesh.id ? find_made(get_part(lods[i].mesh.id)) : nullptr;
        used += (size_t)snprintf(lists + used, sizeof lists - used, " %s",
                                 made              ? made->id
                                 : lods[i].mesh.id ? "a mesh not made"
                                                   : "0");
        if (made) used += (size_t)snprintf(lists + used, sizeof lists - used, "(%u)", made->triangle_count);
        if (i) used += (size_t)snprintf(lists + used, sizeof lists - used, "<%g", (double)lods[i].pixels);
    }
    return wrapped_scene->mesh_lods_create(res, lods, count);
}

static cog_material_lods create_material_lods(cog_resource res, const cog_material *materials, uint32_t count) {
    size_t used = strlen(lists);
    used += (size_t)snprintf(lists + used, sizeof lists - used, "%s%s:", used ? "; " : "", get_part(res.id));
    for (uint32_t i = 0; i < count; i++)
        used += (size_t)snprintf(lists + used, sizeof lists - used, " %s", get_part(materials[i].id));
    return wrapped_scene->material_lods_create(res, materials, count);
}

static cog_material create_material(cog_resource res, const cog_material_desc *desc) {
    const size_t used = strlen(featured_materials);
    if (desc->feature_count)
        snprintf(featured_materials + used, sizeof featured_materials - used, "%s %s;", get_part(res.id),
                 desc->features[0]);
    return wrapped_scene->material_create(res, desc);
}

static void *wrap_scene(void *, const void *current, uint32_t *) {
    static cog_scene_api api;
    wrapped_scene = current;
    api = *wrapped_scene;
    api.mesh_create = create_mesh;
    api.mesh_lods_create = create_mesh_lods;
    api.material_lods_create = create_material_lods;
    api.material_create = create_material;
    return &api;
}

static void *wrap_mesh_anim(void *, const void *current, uint32_t *) {
    static cog_mesh_anim_api api;
    wrapped_mesh_anim = current;
    api = *wrapped_mesh_anim;
    api.morph_mesh_create = create_morph_mesh;
    return &api;
}

// Loads text to its end as the file of that id. Gives {0} where it fails.
static cog_prefab load(const char *id, const char *text) {
    file_text = text;
    *logged = *lists = *featured_materials = '\0';
    made_count = 0;
    const cog_prefab prefab = ecs_api->prefab_get(id);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return core_api->get_resource_state(id) == COG_RESOURCE_READY ? prefab : (cog_prefab){};
}

static int run_body(void *checks) {
    mount_file_bytes(get_file);
    core_api->on_log(keep_log, nullptr);
    ((void (*)(void))checks)();
    return 0;
}

static void run(void (*checks)(void)) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    cog_api_register(COG_MESH_ANIM_API, wrap_mesh_anim, nullptr);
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

// ---- the file

static const struct {
    float positions[3][3], normals[3][3], tangents[3][4];
    int16_t shorts[3][4]; // the positions, 1 as 32767
    uint16_t indices[4];
    float moves[3][3], times[2], weights[2];
} data = {
    .positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}},
    .normals = {{0, 0, 1}, {1, 0, 0}, {0.6f, 0.8f, 0}},
    .tangents = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, -1}},
    .shorts = {{}, {32767, 0, 0}, {0, 32767, 0}},
    .indices = {0, 1, 2},
    .moves = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
    .times = {0, 1},
    .weights = {0, 1},
};
static_assert(sizeof data == 204);

#define VECTORS(offset, count, type)                                                                                   \
    "{\"bufferView\": 0, \"byteOffset\": " offset ", \"componentType\": 5126, \"count\": " count                       \
    ", \"type\": \"" type "\"}"
#define ZEROS(count) "{\"componentType\": 5125, \"count\": " count ", \"type\": \"SCALAR\"}"
#define FILE_OF(meshes, fields)                                                                                        \
    "{\"asset\": {\"version\": \"2.0\"}, \"meshes\": [" meshes "], \"materials\": [{}, {}, {\"name\": \"Card\"}], "    \
    "\"accessors\": [" VECTORS("0", "3", "VEC3") ", " VECTORS("36", "3", "VEC3") ", " VECTORS("72", "3", "VEC4") ", "  \
    "{\"bufferView\": 1, \"componentType\": 5122, \"normalized\": true, \"count\": 3, \"type\": \"VEC3\"}, "           \
    "{\"bufferView\": 0, \"byteOffset\": 144, \"componentType\": 5123, \"count\": 3, \"type\": \"SCALAR\"}, "          \
    VECTORS("152", "3", "VEC3") ", " VECTORS("188", "2", "SCALAR") ", " VECTORS("196", "2", "SCALAR") ", "             \
    /* 8: */ ZEROS("1200") ", " ZEROS("300") ", " ZEROS("48") ", " ZEROS("12") ", " ZEROS("600") "], "                 \
    "\"bufferViews\": [{\"buffer\": 0, \"byteLength\": 204}, "                                                         \
    "{\"buffer\": 0, \"byteOffset\": 120, \"byteLength\": 24, \"byteStride\": 8}], "                                   \
    "\"buffers\": [{\"byteLength\": 204, \"uri\": \"data.bin\"}], " fields "}"

#define PART(indices, material) PART_AT("0", indices, material)
#define PART_AT(positions, indices, material)                                                                          \
    "{\"attributes\": {\"POSITION\": " positions "}, \"indices\": " indices ", \"material\": " material "}"
#define MESH(parts) "{\"primitives\": [" parts "]}"

// Meshes of 400, 100, 16, 4 and 100 triangles, then of two parts of 200, and of fewer, in another order, of one of
// their materials and of another.
#define NODES(nodes)                                                                                                   \
    FILE_OF(MESH(PART("8", "0")) ", " MESH(PART("9", "0")) ", " MESH(PART("10", "0")) ", " MESH(PART("11", "0")) ", "  \
            MESH(PART("9", "0")) ", " MESH(PART("12", "0") ", " PART("12", "1")) ", "                                  \
            MESH(PART("10", "1") ", " PART("9", "0")) ", " MESH(PART("11", "1")) ", " MESH(PART("11", "2")),           \
            "\"nodes\": [" nodes "]")
#define NODE(name, fields) "{\"name\": \"" name "\"" fields "}"
#define WITH(mesh) ", \"mesh\": " #mesh
#define AT(x) ", \"translation\": [" #x ", 0, 0]"
#define ABOVE(nodes) ", \"children\": [" nodes "]"

static const char copies_text[] =
    NODES(NODE("Tree_LOD1.001", WITH(1) AT(50)) ", " NODE("Tree_LOD0", WITH(0)) ", "
          NODE("Tree_LOD0.001", WITH(0) AT(50)) ", " NODE("Tree_LOD1", WITH(1)) ", " NODE("Tree_lod3", WITH(2)) ", "
          NODE("Tree_LOD0.002", WITH(0) AT(90)) ", " NODE("Bush", WITH(1) AT(20)));

static const struct {
    const char *text;
    const char *outline; // the tree, of each entity its list or its mesh, or - for one of neither
    const char *lists;
    const char *log;
} named[] = {
    // As Blender writes copies, of one mesh: each of the full one's has the levels, and a level goes by the one it
    // stands beside. A mesh that is a level's and an object's is made as both.
    {copies_text, "-(mesh_lods/0/0 mesh_lods/0/0 mesh_lods/0/0 mesh/1/0)",
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(100)<70 mesh_lods/0/0/2(16)<35", ""},
    // The first with no number, or a lone one with Blender's own, and the one that is left is the root.
    {NODES(NODE("Tree", WITH(0)) ", " NODE("Tree_LOD2", WITH(2))), "mesh_lods/0/0",
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(16)<70", ""},
    {NODES(NODE("Tree.001", WITH(1)) ", " NODE("Tree", WITH(0)) ", " NODE("Tree.001_LOD1", WITH(3)) ", "
           NODE("Tree_LOD1", WITH(2))),
     "-(mesh_lods/1/0 mesh_lods/0/0)",
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(16)<70; mesh_lods/1/0: mesh/1/0(100) mesh_lods/1/0/1(4)<35", ""},
    // The lowest number is the full one.
    {NODES(NODE("Tree_LOD2", WITH(1)) ", " NODE("Tree_LOD5", WITH(3))), "mesh_lods/1/0",
     "mesh_lods/1/0: mesh/1/0(100) mesh_lods/1/0/1(4)<35", ""},
    // Below an empty for each level, which is none of the model's then, and of neighbours first.
    {NODES(NODE("House_LOD0", ABOVE("1")) ", " NODE("Wall_LOD0", WITH(0)) ", " NODE("House_LOD1", ABOVE("3, 4")) ", "
           NODE("Wall_LOD1", WITH(1)) ", " NODE("Wall_LOD2", WITH(2))),
     "-(mesh_lods/0/0)", "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(100)<70 mesh_lods/0/0/2(16)<35", ""},
    {NODES(NODE("Near", AT(5) ABOVE("1, 2")) ", " NODE("Tree_LOD1", WITH(2)) ", " NODE("Tree_LOD0", WITH(0)) ", "
           NODE("Far", AT(90) ABOVE("4, 5")) ", " NODE("Tree_LOD1", WITH(3)) ", " NODE("Tree_LOD0", WITH(1))),
     "-(-(mesh_lods/0/0) -(mesh_lods/1/0))",
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(16)<70; mesh_lods/1/0: mesh/1/0(100) mesh_lods/1/0/1(4)<35", ""},
    // One below the other, whichever.
    {NODES(NODE("Rock_LOD0", WITH(0) ABOVE("1")) ", " NODE("Rock_LOD1", WITH(1))), "mesh_lods/0/0",
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(100)<70", ""},
    {NODES(NODE("Rock_LOD1", WITH(1) ABOVE("1")) ", " NODE("Rock_LOD0", WITH(0))), "-(mesh_lods/0/0)",
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(100)<70", ""},
    // No levels: a lone one, one of an empty, and names that are not quite a level's.
    {NODES(NODE("Rock_LOD1", WITH(1)) ", " NODE("Tree", "") ", " NODE("Tree_LOD1", WITH(2)) ", "
           NODE("_LOD2", WITH(3)) ", " NODE("Bush", WITH(0)) ", " NODE("Bush_LOD", WITH(4)) ", "
           NODE("BushLOD1", WITH(3))),
     "-(mesh/1/0 - mesh/2/0 mesh/3/0 mesh/0/0 mesh/4/0 mesh/3/0)", "", ""},
    // All parts of an object at one size, each by its material, and one of another in the place of the first missing.
    {NODES(NODE("Oak", WITH(5)) ", " NODE("Oak_LOD1", WITH(6)) ", " NODE("Oak_LOD2", WITH(7)) ", "
           NODE("Oak_LOD3", WITH(8))),
     "-(mesh_lods/5/0 mesh_lods/5/1)",
     "mesh_lods/5/0: mesh/5/0(200) mesh_lods/5/0/1(100)<70 0<35 mesh_lods/5/0/3(4)<7; "
     "mesh_lods/5/1: mesh/5/1(200) mesh_lods/5/1/1(16)<70 mesh_lods/5/1/2(4)<35 0<7; "
     "material_lods/5/0: material/0 material/0 material/0 material/2", ""},
    // What is warned of.
    {NODES(NODE("Tree_LOD0", WITH(1)) ", " NODE("Tree_LOD1", WITH(0)) ", " NODE("Tree_LOD2", WITH(3) AT(1.5)) ", "
           NODE("Tree_LOD2.001", WITH(3)) ", " NODE("Tree_LOD2.002", WITH(2))),
     "mesh_lods/1/0", "mesh_lods/1/0: mesh/1/0(100) mesh_lods/1/0/1(400)<35 mesh_lods/1/0/2(4)<17.5",
     "\"levels/10.gltf\": nodes[1] \"Tree_LOD1\" has 400 triangles, more than the 100 of the level of detail before "
     "it\n"
     "\"levels/10.gltf\": nodes[4] \"Tree_LOD2.002\" has the number of nodes[2], another level of detail of nodes[0], "
     "so it is left out\n"
     "\"levels/10.gltf\": nodes[2] \"Tree_LOD2\" stands beside nodes[0], whose level of detail it is, and is drawn "
     "there: lay it over that"},
    {NODES(NODE("A_LOD0", WITH(3)) ", " NODE("A_LOD1", WITH(3)) ", " NODE("A_LOD2", WITH(3)) ", "
           NODE("A_LOD3", WITH(3)) ", " NODE("A_LOD4", WITH(3)) ", " NODE("A_LOD5", WITH(3)) ", "
           NODE("A_LOD6", WITH(3)) ", " NODE("A_LOD7", WITH(3)) ", " NODE("A_LOD08", WITH(2))),
     "mesh_lods/3/0", nullptr,
     "\"levels/11.gltf\": nodes[8] \"A_LOD08\" is left out: nodes[0] has 8 levels of detail before it, which is the "
     "most"},
    {NODES(NODE("House_LOD0", ABOVE("1")) ", " NODE("Wall", WITH(0)) ", " NODE("House_LOD1", ABOVE("3, 5")) ", "
           NODE("Group", ABOVE("4")) ", " NODE("Wall.001", WITH(1)) ", " NODE("Wall_LOD1", WITH(2) ABOVE("6")) ", "
           NODE("Lamp", ", \"extras\": {\"lit\": 1}")),
     "-(mesh_lods/0/0)", "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(16)<70",
     "\"levels/12.gltf\": nodes[2] \"House_LOD1\" is a level of detail by its name, so what is below it is left out, "
     "but for levels: nodes[4] \"Wall.001\", the first of 1\n"
     "\"levels/12.gltf\": nodes[5] \"Wall_LOD1\" is a level of detail by its name, so what is below it is left out, "
     "but for levels: nodes[6] \"Lamp\", the first of 1"},
};

const char *get_levels_text(void) {
    return copies_text;
}

cog_bytes get_levels_data(void) {
    return (cog_bytes){&data, sizeof data};
}

// ---- which are levels of which

static void outline_node(cog_world world, cog_entity node, char *outline, size_t size) {
    const cog_mesh_lods *list = ecs_api->entity_read(world, node, scene_api->mesh_lods_component());
    const cog_mesh *mesh = ecs_api->entity_read(world, node, scene_api->mesh_component());
    CHECK(!list || !mesh); // scene gives it the first, at an update
    size_t used = strlen(outline);
    snprintf(outline + used, size - used, "%s", list ? get_part(list->id) : mesh ? get_part(mesh->id) : "-");
    const cog_entity first = scene_api->node_get_first_child(world, node);
    for (cog_entity child = first; child.index; child = scene_api->node_get_next_sibling(world, child)) {
        used = strlen(outline);
        snprintf(outline + used, size - used, child.index == first.index ? "(" : " ");
        outline_node(world, child, outline, size);
    }
    used = strlen(outline);
    if (first.index) snprintf(outline + used, size - used, ")");
}

static void check_named(void) {
    const cog_world world = ecs_api->world_create();
    scene_api->create(world);
    for (uint32_t i = 0; i < sizeof named / sizeof *named; i++) {
        char id[32], outline[256] = "";
        snprintf(id, sizeof id, "levels/%u.gltf", i);
        const cog_prefab prefab = load(id, named[i].text);
        CHECK_EQ_STR(named[i].log, logged);
        CHECK(prefab.id);
        if (named[i].lists) CHECK_EQ_STR(named[i].lists, lists);
        cog_entity root;
        const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
        CHECK(ecs_api->command_buffer_instantiate_prefab(
            buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1, .roots = &root}));
        ecs_api->world_submit(world, buffer);
        ecs_api->world_drain_buffers(world);
        outline_node(world, root, outline, sizeof outline);
        CHECK_EQ_STR(named[i].outline, outline);
        if (i) continue;
        // A level's own mesh is made for an object that has it, and not for the level alone.
        CHECK(find_made("mesh/1/0"));
        CHECK(!find_made("mesh/2/0"));
    }
}

TEST_CHILD(loads_named_levels) {
    run(check_named);
}

TEST(an_artists_levels_are_told_by_name_and_belong_to_the_full_mesh_and_are_no_entities) {
    CHECK_CHILD_PASSED(loads_named_levels);
}

// Two objects with a skin each, which cog leaves as they are.
static void check_skinned(void) {
    CHECK(load("skinned.gltf",
         FILE_OF(MESH(PART("8", "0")) ", " MESH(PART("9", "0")),
                 "\"nodes\": [" NODE("Rig", ABOVE("1, 2, 3")) ", " NODE("Bone", "") ", "
                 NODE("Body_LOD0", WITH(0) ", \"skin\": 0") ", " NODE("Body_LOD1", WITH(1) ", \"skin\": 0")
                 "], \"skins\": [{\"joints\": [1]}]")).id);
    CHECK_EQ_STR("", lists);
    CHECK(find_made("mesh/0/0"));
    CHECK(find_made("mesh/1/0"));
}

TEST_CHILD(loads_skinned_levels) {
    run(check_skinned);
}

TEST(what_a_skin_bends_is_no_level_by_its_name) {
    CHECK_CHILD_PASSED(loads_skinned_levels);
}

// ---- parts

static void check_floats(const float *expected, const float *actual, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) CHECK_EQ_FLOAT(expected[i], actual[i], 1e-5f);
}

// A tree of a trunk and of larger leaves, then a card of another material for both, turned by the model's traits, then
// three parts for the two places.
static const char tree_text[] = FILE_OF(
    MESH(PART("12", "0") ", " PART_AT("5", "12", "1")) ", " MESH(PART("10", "2")) ", "
    MESH(PART("11", "2") ", {\"attributes\": {\"POSITION\": 0}, \"indices\": 11}, " PART("11", "2")),
    "\"nodes\": [" NODE("Tree_LOD0", WITH(0)) ", " NODE("Tree_LOD1", WITH(1)) ", " NODE("Tree_LOD2", WITH(2)) "]");

static void check_parts(void) {
    traits_text = "{\"materials\": {\"Card\": {\"features\": [\"FACE_CAMERA\"]}}}";
    const cog_prefab prefab = load("tree.gltf", tree_text);
    CHECK(prefab.id);
    // The trunk's box is by the root of 2/3 as large as the tree's, and so are its sizes.
    CHECK_EQ_STR("mesh_lods/0/0: mesh/0/0(200) mesh_lods/0/0/1(16)<57.1548 mesh_lods/0/0/2(4)<11.431; "
                 "mesh_lods/0/1: mesh/0/1(200) 0<70 mesh_lods/0/1/2(4)<14; "
                 "material_lods/0/0: material/0 material/2 material/2; "
                 "material_lods/0/1: material/1 material/1 material/default", lists);
    CHECK_EQ_STR("material/2 FACE_CAMERA;", featured_materials);
    CHECK_EQ_STR("\"tree.gltf\": nodes[2] \"Tree_LOD2\" has more materials than nodes[0], whose level of detail it is, "
                 "has places for, so what has them is left out: meshes[2].primitives[2], the first of 1", logged);
    // An entity with a list of materials has it in the place of its own.
    const cog_world world = ecs_api->world_create();
    scene_api->create(world);
    cog_entity root;
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1, .roots = &root}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    const cog_entity trunk = scene_api->node_get_first_child(world, root);
    const cog_material_lods *materials = ecs_api->entity_read(world, trunk, scene_api->material_lods_component());
    CHECK(materials);
    CHECK_EQ_STR("material_lods/0/0", get_part(materials->id));
    CHECK(!ecs_api->entity_read(world, trunk, scene_api->material_component())); // scene gives it at an update
    // Each part is measured where the whole tree is nearest to a camera: by its own box the trunk, which reaches less
    // far, would go before the leaves do.
    for (cog_entity part = trunk; part.index; part = scene_api->node_get_next_sibling(world, part)) {
        const cog_local_bounds *bounds = ecs_api->entity_read(world, part, scene_api->local_bounds_component());
        CHECK(bounds);
        check_floats((float[]){0, 0, 0, 1, 1, 1}, &bounds->box.min.x, 6);
    }
}

TEST_CHILD(loads_levels_of_parts) {
    run(check_parts);
}

TEST(a_card_takes_a_missing_parts_place_with_its_material_and_all_parts_change_at_one_distance) {
    CHECK_CHILD_PASSED(loads_levels_of_parts);
}

// ---- where a level stands

#define ALL_OF "\"attributes\": {\"POSITION\": 0, \"NORMAL\": 1, \"TANGENT\": 2}"
#define TARGETS ", \"targets\": [{\"POSITION\": 5, \"NORMAL\": 5}]"
#define CHANNEL(node) "{\"sampler\": 0, \"target\": {\"node\": " node ", \"path\": \"weights\"}}"

// Mirrored across x and twice as tall as the full one, with its targets, which a clip moves on both; turned by a
// quarter about z, from short numbers; and mirrored with no indices.
static const char placed_text[] = FILE_OF(
    MESH("{" ALL_OF ", \"indices\": 4" TARGETS "}") ", " MESH("{" ALL_OF ", \"indices\": 4" TARGETS "}") ", "
    MESH("{\"attributes\": {\"POSITION\": 3, \"NORMAL\": 1, \"TANGENT\": 2}, \"indices\": 4}") ", "
    MESH("{" ALL_OF "}"),
    "\"nodes\": [" NODE("Top", AT(3) ABOVE("1, 2, 3, 4")) ", "
    NODE("Flag_LOD0", WITH(0) AT(10) ", \"scale\": [2, 2, 2]") ", "
    NODE("Flag_LOD1", WITH(1) AT(10) ", \"scale\": [-2, 4, 2]") ", "
    NODE("Flag_LOD2", WITH(2) AT(12) ", \"scale\": [2, 2, 2], \"rotation\": [0, 0, 0.70710678, 0.70710678]") ", "
    NODE("Flag_LOD3", WITH(3) AT(10) ", \"scale\": [-2, 2, 2]") "], "
    "\"animations\": [{\"name\": \"Wave\", \"samplers\": [{\"input\": 6, \"output\": 7}], "
    "\"channels\": [" CHANNEL("1") ", " CHANNEL("2") "]}]");

static void check_level(const char *id, const float vertices[3][10], const uint32_t indices[3]) {
    const made_mesh *made = find_made(id);
    CHECK(made);
    check_floats(&vertices[0][0], &made->vertices[0][0], 30);
    for (uint32_t i = 0; i < 3; i++) CHECK_EQ_UINT(indices[i], made->indices[i]);
}

static void check_placed(void) {
    CHECK(load("placed.gltf", placed_text).id);
    CHECK_EQ_STR("", logged);
    // Of each vertex its position, its normal and its tangent.
    check_level("mesh/0/0", (float[3][10]){{0, 0, 0, 0, 0, 1, 1, 0, 0, 1}, {1, 0, 0, 1, 0, 0, 0, 1, 0, 1},
                                           {0, 1, 0, 0.6f, 0.8f, 0, 0, 0, 1, -1}},
                (uint32_t[]){0, 1, 2});
    check_level("mesh_lods/0/0/1", (float[3][10]){{0, 0, 0, 0, 0, 1, -1, 0, 0, -1}, {-1, 0, 0, -1, 0, 0, 0, 1, 0, -1},
                                                  {0, 2, 0, -0.8320503f, 0.5547002f, 0, 0, 0, 1, 1}},
                (uint32_t[]){2, 1, 0});
    check_level("mesh_lods/0/0/2", (float[3][10]){{1, 0, 0, 0, 0, 1, 0, 1, 0, 1}, {1, 1, 0, 0, 1, 0, -1, 0, 0, 1},
                                                  {0, 0, 0, -0.8f, 0.6f, 0, 0, 0, 1, -1}},
                (uint32_t[]){0, 1, 2});
    check_level("mesh_lods/0/0/3", (float[3][10]){{0, 0, 0, 0, 0, 1, -1, 0, 0, -1}, {-1, 0, 0, -1, 0, 0, 0, 1, 0, -1},
                                                  {0, 1, 0, -0.6f, 0.8f, 0, 0, 0, 1, 1}},
                (uint32_t[]){2, 1, 0});
    // Its targets are turned as it is, their normals by how a normal is, as long as the stretch of 2 leaves them.
    const made_mesh *made = find_made("mesh_lods/0/0/1");
    check_floats(&(float[3][3]){{-1, 0, 0}, {0, 2, 0}, {0, 0, 1}}[0][0], &made->target[0][0], 9);
    const float length = cbrtf(2);
    check_floats(&(float[3][3]){{-length, 0, 0}, {0, length / 2, 0}, {0, 0, length}}[0][0],
                 &made->target_normals[0][0], 9);
}

TEST_CHILD(loads_placed_levels) {
    run(check_placed);
}

TEST(a_level_stands_beside_its_full_mesh_as_in_the_file_mirrored_stretched_or_turned_with_its_targets) {
    CHECK_CHILD_PASSED(loads_placed_levels);
}
