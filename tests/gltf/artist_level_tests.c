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
    cog_mesh_layout layout;
    uint8_t bytes[120];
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

static made_mesh *note_mesh(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices) {
    made_mesh *made = &made_meshes[__atomic_fetch_add(&made_count, 1, __ATOMIC_RELAXED) % 32];
    *made = (made_mesh){.triangle_count = (uint32_t)(indices.size / sizeof(uint32_t[3])), .layout = layout};
    snprintf(made->id, sizeof made->id, "%s", get_part(res.id));
    if (vertices.size == sizeof made->vertices) memcpy(made->vertices, vertices.ptr, vertices.size);
    if (vertices.size <= sizeof made->bytes) memcpy(made->bytes, vertices.ptr, vertices.size);
    if (indices.size == sizeof made->indices) memcpy(made->indices, indices.ptr, indices.size);
    return made;
}

static cog_mesh create_mesh(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices) {
    note_mesh(res, layout, vertices, indices);
    return wrapped_scene->mesh_create(res, layout, vertices, indices);
}

static cog_mesh create_morph_mesh(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                                  const cog_morph_target *targets, uint32_t target_count) {
    made_mesh *made = note_mesh(res, layout, vertices, indices);
    if (targets->positions.size == sizeof made->target && targets->normals.size == sizeof made->target_normals) {
        memcpy(made->target, targets->positions.ptr, sizeof made->target);
        memcpy(made->target_normals, targets->normals.ptr, sizeof made->target_normals);
    }
    return wrapped_mesh_anim->morph_mesh_create(res, layout, vertices, indices, targets, target_count);
}

// The last skin made, and the names of its joints.
static cog_mat4 made_binds[8];
static char made_joints[8][16];
static uint32_t made_joint_count, made_skin_count;

static cog_skin create_skin(cog_resource res, const cog_skin_desc *desc) {
    made_skin_count++;
    made_joint_count = desc->joint_count < 8 ? desc->joint_count : 8;
    for (uint32_t i = 0; i < made_joint_count; i++) {
        made_binds[i] = desc->joints[i].inverse_bind;
        snprintf(made_joints[i], sizeof made_joints[i], "%s", desc->joints[i].name);
    }
    return wrapped_mesh_anim->skin_create(res, desc);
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
    api.skin_create = create_skin;
    return &api;
}

// Loads text to its end as the file of that id. Gives {0} where it fails.
static cog_prefab load(const char *id, const char *text) {
    file_text = text;
    *logged = *lists = *featured_materials = '\0';
    made_count = made_skin_count = 0;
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

#define BIND(y) {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, y, 0, 1}

static const struct {
    float positions[3][3], normals[3][3], tangents[3][4];
    int16_t shorts[3][4]; // the positions, 1 as 32767
    uint16_t indices[4];
    float moves[3][3], times[2], weights[2];
    float binds[5][16]; // of the hip and the hand, then of the tip, the hand and the hip
    float shares[3][4];
    uint8_t joints[3][4], other_joints[3][4]; // in those two orders, the last vertex on the hand, then on the tip
} data = {
    .positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}},
    .normals = {{0, 0, 1}, {1, 0, 0}, {0.6f, 0.8f, 0}},
    .tangents = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, -1}},
    .shorts = {{}, {32767, 0, 0}, {0, 32767, 0}},
    .indices = {0, 1, 2},
    .moves = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
    .times = {0, 1},
    .weights = {0, 1},
    .binds = {BIND(-1), BIND(-2), BIND(-4), BIND(-2), BIND(-1)},
    .shares = {{1}, {0.5f, 0.5f}, {1}},
    .joints = {{0, 200, 200, 200}, {0, 1, 200, 200}, {1, 0, 0, 0}}, // no joint is read where the share is 0
    .other_joints = {{2, 200, 200, 200}, {2, 1, 200, 200}, {0, 0, 0, 0}},
};
static_assert(sizeof data == 596);

#define VECTORS(offset, count, type)                                                                                   \
    "{\"bufferView\": 0, \"byteOffset\": " offset ", \"componentType\": 5126, \"count\": " count                       \
    ", \"type\": \"" type "\"}"
#define ZEROS(count) "{\"componentType\": 5125, \"count\": " count ", \"type\": \"SCALAR\"}"
#define JOINTS(offset)                                                                                                 \
    "{\"bufferView\": 0, \"byteOffset\": " offset ", \"componentType\": 5121, \"count\": 3, \"type\": \"VEC4\"}"
#define FILE_OF(meshes, fields)                                                                                        \
    "{\"asset\": {\"version\": \"2.0\"}, \"meshes\": [" meshes "], \"materials\": [{}, {}, {\"name\": \"Card\"}], "    \
    "\"accessors\": [" VECTORS("0", "3", "VEC3") ", " VECTORS("36", "3", "VEC3") ", " VECTORS("72", "3", "VEC4") ", "  \
    "{\"bufferView\": 1, \"componentType\": 5122, \"normalized\": true, \"count\": 3, \"type\": \"VEC3\"}, "           \
    "{\"bufferView\": 0, \"byteOffset\": 144, \"componentType\": 5123, \"count\": 3, \"type\": \"SCALAR\"}, "          \
    VECTORS("152", "3", "VEC3") ", " VECTORS("188", "2", "SCALAR") ", " VECTORS("196", "2", "SCALAR") ", "             \
    /* 8: */ ZEROS("1200") ", " ZEROS("300") ", " ZEROS("48") ", " ZEROS("12") ", " ZEROS("600") ", "                  \
    /* 13: */ VECTORS("204", "2", "MAT4") ", " VECTORS("332", "3", "MAT4") ", " VECTORS("524", "3", "VEC4") ", "       \
    /* 16: */ JOINTS("572") ", " JOINTS("584") ", " VECTORS("0", "2", "VEC3") "], "                                    \
    "\"bufferViews\": [{\"buffer\": 0, \"byteLength\": 596}, "                                                         \
    "{\"buffer\": 0, \"byteOffset\": 120, \"byteLength\": 24, \"byteStride\": 8}], "                                   \
    "\"buffers\": [{\"byteLength\": 596, \"uri\": \"data.bin\"}], " fields "}"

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
#define PIXELS(value) ", \"extras\": {\"note\": \"old\", \"lod_pixels\": " value "}"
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
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(100)<69.282 mesh_lods/0/0/2(16)<34.641", ""},
    // The first with no number, or a lone one with Blender's own, and the one that is left is the root.
    {NODES(NODE("Tree", WITH(0)) ", " NODE("Tree_LOD2", WITH(2))), "mesh_lods/0/0",
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(16)<69.282", ""},
    {NODES(NODE("Tree.001", WITH(1)) ", " NODE("Tree", WITH(0)) ", " NODE("Tree.001_LOD1", WITH(3)) ", "
           NODE("Tree_LOD1", WITH(2))),
     "-(mesh_lods/1/0 mesh_lods/0/0)",
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(16)<69.282; mesh_lods/1/0: mesh/1/0(100) mesh_lods/1/0/1(4)<34.641", ""},
    // The lowest number is the full one.
    {NODES(NODE("Tree_LOD2", WITH(1)) ", " NODE("Tree_LOD5", WITH(3))), "mesh_lods/1/0",
     "mesh_lods/1/0: mesh/1/0(100) mesh_lods/1/0/1(4)<34.641", ""},
    // Below an empty for each level, which is none of the model's then, and of neighbours first.
    {NODES(NODE("House_LOD0", ABOVE("1")) ", " NODE("Wall_LOD0", WITH(0)) ", " NODE("House_LOD1", ABOVE("3, 4")) ", "
           NODE("Wall_LOD1", WITH(1)) ", " NODE("Wall_LOD2", WITH(2))),
     "-(mesh_lods/0/0)", "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(100)<69.282 mesh_lods/0/0/2(16)<34.641", ""},
    {NODES(NODE("Near", AT(5) ABOVE("1, 2")) ", " NODE("Tree_LOD1", WITH(2)) ", " NODE("Tree_LOD0", WITH(0)) ", "
           NODE("Far", AT(90) ABOVE("4, 5")) ", " NODE("Tree_LOD1", WITH(3)) ", " NODE("Tree_LOD0", WITH(1))),
     "-(-(mesh_lods/0/0) -(mesh_lods/1/0))",
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(16)<69.282; mesh_lods/1/0: mesh/1/0(100) mesh_lods/1/0/1(4)<34.641", ""},
    // One below the other, whichever.
    {NODES(NODE("Rock_LOD0", WITH(0) ABOVE("1")) ", " NODE("Rock_LOD1", WITH(1))), "mesh_lods/0/0",
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(100)<69.282", ""},
    {NODES(NODE("Rock_LOD1", WITH(1) ABOVE("1")) ", " NODE("Rock_LOD0", WITH(0))), "-(mesh_lods/0/0)",
     "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(100)<69.282", ""},
    // No levels: a lone one, one of an empty, and names that are not quite a level's.
    {NODES(NODE("Rock_LOD1", WITH(1)) ", " NODE("Tree", "") ", " NODE("Tree_LOD1", WITH(2)) ", "
           NODE("_LOD2", WITH(3)) ", " NODE("Bush", WITH(0)) ", " NODE("Bush_LOD", WITH(4)) ", "
           NODE("BushLOD1", WITH(3))),
     "-(mesh/1/0 - mesh/2/0 mesh/3/0 mesh/0/0 mesh/4/0 mesh/3/0)", "", ""},
    // All parts of an object at one size, each by its material, and one of another in the place of the first missing.
    {NODES(NODE("Oak", WITH(5)) ", " NODE("Oak_LOD1", WITH(6)) ", " NODE("Oak_LOD2", WITH(7)) ", "
           NODE("Oak_LOD3", WITH(8))),
     "-(mesh_lods/5/0 mesh_lods/5/1)",
     "mesh_lods/5/0: mesh/5/0(200) mesh_lods/5/0/1(100)<69.282 0<34.641 mesh_lods/5/0/3(4)<6.9282; "
     "mesh_lods/5/1: mesh/5/1(200) mesh_lods/5/1/1(16)<69.282 mesh_lods/5/1/2(4)<34.641 0<6.9282; "
     "material_lods/5/0: material/0 material/0 material/1 material/2; "
     "material_lods/5/1: material/1 material/1 material/1 material/2", ""},
    // At the sizes that an artist gives, and by the rule after one that is given.
    {NODES(NODE("Oak", WITH(5) PIXELS("1")) ", " NODE("Oak_LOD1", WITH(6) PIXELS("200")) ", "
           NODE("Oak_LOD2", WITH(7)) ", " NODE("Oak_LOD3", WITH(8) PIXELS("12.5"))),
     "-(mesh_lods/5/0 mesh_lods/5/1)",
     "mesh_lods/5/0: mesh/5/0(200) mesh_lods/5/0/1(100)<200 0<37.3095 mesh_lods/5/0/3(4)<12.5; "
     "mesh_lods/5/1: mesh/5/1(200) mesh_lods/5/1/1(16)<200 mesh_lods/5/1/2(4)<37.3095 0<12.5; "
     "material_lods/5/0: material/0 material/0 material/1 material/2; "
     "material_lods/5/1: material/1 material/1 material/1 material/2", ""},
    {NODES(NODE("Tree", WITH(0)) ", " NODE("Tree_LOD1", WITH(1) PIXELS("\"60\"")) ", "
           NODE("Tree_LOD2", WITH(2) PIXELS("0"))),
     "mesh_lods/0/0", "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(100)<69.282 mesh_lods/0/0/2(16)<34.641",
     "\"levels/11.gltf\": nodes[1] \"Tree_LOD1\" has a lod_pixels that is no number above 0, which is left out\n"
     "\"levels/11.gltf\": nodes[2] \"Tree_LOD2\" has a lod_pixels that is no number above 0, which is left out"},
    // What is warned of.
    {NODES(NODE("Tree_LOD0", WITH(1)) ", " NODE("Tree_LOD1", WITH(0)) ", " NODE("Tree_LOD2", WITH(3) AT(1.5)) ", "
           NODE("Tree_LOD2.001", WITH(3)) ", " NODE("Tree_LOD2.002", WITH(2))),
     "mesh_lods/1/0", "mesh_lods/1/0: mesh/1/0(100) mesh_lods/1/0/1(400)<34.641 mesh_lods/1/0/2(4)<17.3205",
     "\"levels/12.gltf\": nodes[1] \"Tree_LOD1\" has 400 triangles, more than the 100 of the level of detail before "
     "it\n"
     "\"levels/12.gltf\": nodes[4] \"Tree_LOD2.002\" has the number of nodes[2], another level of detail of nodes[0], "
     "so it is left out\n"
     "\"levels/12.gltf\": nodes[2] \"Tree_LOD2\" stands beside nodes[0], whose level of detail it is, and is drawn "
     "there: lay it over that"},
    {NODES(NODE("A_LOD0", WITH(3)) ", " NODE("A_LOD1", WITH(3)) ", " NODE("A_LOD2", WITH(3)) ", "
           NODE("A_LOD3", WITH(3)) ", " NODE("A_LOD4", WITH(3)) ", " NODE("A_LOD5", WITH(3)) ", "
           NODE("A_LOD6", WITH(3)) ", " NODE("A_LOD7", WITH(3)) ", " NODE("A_LOD08", WITH(2))),
     "mesh_lods/3/0", nullptr,
     "\"levels/13.gltf\": nodes[8] \"A_LOD08\" is left out: nodes[0] has 8 levels of detail before it, which is the "
     "most"},
    {NODES(NODE("House_LOD0", ABOVE("1")) ", " NODE("Wall", WITH(0)) ", " NODE("House_LOD1", ABOVE("3, 5")) ", "
           NODE("Group", ABOVE("4")) ", " NODE("Wall.001", WITH(1)) ", " NODE("Wall_LOD1", WITH(2) ABOVE("6")) ", "
           NODE("Lamp", ", \"extras\": {\"lit\": 1}")),
     "-(mesh_lods/0/0)", "mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(16)<69.282",
     "\"levels/14.gltf\": nodes[2] \"House_LOD1\" is a level of detail by its name, so what is below it is left out, "
     "but for levels: nodes[4] \"Wall.001\", the first of 1\n"
     "\"levels/14.gltf\": nodes[5] \"Wall_LOD1\" is a level of detail by its name, so what is below it is left out, "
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

// Copies prefab into world, and checks what the copy is made of.
static void check_outline(cog_world world, cog_prefab prefab, const char *expected) {
    CHECK(prefab.id);
    char outline[256] = "";
    cog_entity root;
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1, .roots = &root}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    outline_node(world, root, outline, sizeof outline);
    CHECK_EQ_STR(expected, outline);
}

static void check_named(void) {
    const cog_world world = ecs_api->world_create();
    scene_api->create(world);
    for (uint32_t i = 0; i < sizeof named / sizeof *named; i++) {
        char id[32];
        snprintf(id, sizeof id, "levels/%u.gltf", i);
        const cog_prefab prefab = load(id, named[i].text);
        CHECK_EQ_STR(named[i].log, logged);
        if (named[i].lists) CHECK_EQ_STR(named[i].lists, lists);
        check_outline(world, prefab, named[i].outline);
        if (i) continue;
        // A level's own mesh is made for an object that has it, and not for the level alone.
        CHECK(find_made("mesh/1/0"));
        CHECK(!find_made("mesh/2/0"));
    }
    // By the game's own pixels a triangle, for what loads from then on.
    cog_detail_settings settings = scene_api->get_detail_settings();
    settings.triangle_pixels *= 2;
    scene_api->set_detail_settings(&settings);
    CHECK(load("levels/sooner.gltf", copies_text).id);
    CHECK_EQ_STR("mesh_lods/0/0: mesh/0/0(400) mesh_lods/0/0/1(100)<97.9796 mesh_lods/0/0/2(16)<48.9898", lists);
}

TEST_CHILD(loads_named_levels) {
    run(check_named);
}

TEST(an_artists_levels_are_told_by_name_and_belong_to_the_full_mesh_and_are_no_entities) {
    CHECK_CHILD_PASSED(loads_named_levels);
}

static void check_floats(const float *expected, const float *actual, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) CHECK_EQ_FLOAT(expected[i], actual[i], 1e-5f);
}

// ---- characters

#define BENT(joints)                                                                                                   \
    "{\"primitives\": [{\"attributes\": {\"POSITION\": 0, \"JOINTS_0\": " joints ", \"WEIGHTS_0\": 15}}]}"
// Meshes of the full one's joints, of the other order's and with none; then skins by their joints, in those two orders.
#define CHARACTER(nodes, skins)                                                                                        \
    FILE_OF(BENT("16") ", " BENT("17") ", {\"primitives\": [{" ALL_OF "}]}",                                           \
            "\"nodes\": [" nodes "], \"skins\": [" skins "], \"animations\": [{\"name\": \"Nod\", "                    \
            "\"samplers\": [{\"input\": 6, \"output\": 18}], \"channels\": [" NOD("2") ", " NOD("6") "]}]")
#define NOD(node) "{\"sampler\": 0, \"target\": {\"node\": " node ", \"path\": \"translation\"}}"
#define SKIN(joints) "{\"joints\": [" joints "], \"inverseBindMatrices\": 13}"
#define OTHER_SKIN(joints) "{\"joints\": [" joints "], \"inverseBindMatrices\": 14}"
#define BY_SKIN(skin) ", \"skin\": " #skin
#define ALL_OF "\"attributes\": {\"POSITION\": 0, \"NORMAL\": 1, \"TANGENT\": 2}"

// On one armature, ten times as large as its mesh: a level that follows a joint more, in an order of its own, then one
// whose joints no skin bends, and a card, each where the character has it, whatever the full one's own place.
static const char hero_text[] = CHARACTER(
    NODE("Hero", AT(7) ABOVE("1, 5, 6, 7, 8")) ", " NODE("Rig", ", \"scale\": [10, 10, 10]" ABOVE("2")) ", "
    NODE("hip", ABOVE("3")) ", " NODE("hand", AT(1) ABOVE("4")) ", " NODE("tip", AT(1)) ", "
    NODE("Body_LOD0", WITH(0) BY_SKIN(0) AT(900)) ", " NODE("Body_LOD1", WITH(1) BY_SKIN(1)) ", "
    NODE("Body_LOD2", WITH(1)) ", " NODE("Body_LOD3", WITH(2) AT(3)),
    SKIN("2, 3") ", " OTHER_SKIN("4, 3, 2"));

// On two armatures, whose joints have one set of names.
#define TWINS(hip, hand, tip, copy, skins)                                                                             \
    CHARACTER(NODE("Hero", ABOVE("1, 9, 5, 10, 11")) ", " NODE("Rig", ABOVE("2")) ", " NODE("hip", ABOVE("3")) ", "    \
              NODE("hand", AT(1) ABOVE("4")) ", " NODE("tip", AT(1)) ", " NODE("Rig.001", AT(0.5) ABOVE("6")) ", "     \
              NODE(hip, ABOVE("7")) ", " NODE(hand, AT(1) ABOVE("8")) ", " NODE(tip, AT(1)) ", "                       \
              NODE("Body_LOD0", WITH(0) BY_SKIN(0)) ", " NODE("Body_LOD1", WITH(1) BY_SKIN(1)) ", "                    \
              NODE("Copy", copy),                                                                                      \
              OTHER_SKIN("4, 3, 2") ", " OTHER_SKIN("8, 7, 6") skins)
static const char twins_text[] = TWINS("hip", "hand", "tip", "", "");

const char *get_hero_levels_text(void) {
    return hero_text;
}

const char *get_twins_text(void) {
    return twins_text;
}

static cog_mat4 get_place(float x, float y, float turn) {
    return cog_mat4_trs((cog_vec3){x, y, 0}, cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, turn), (cog_vec3){1, 1, 1});
}

// Where a pose has a joint, by its name. Those of the second armature, "l_hip" and on, are elsewhere.
static cog_mat4 get_pose(const char *name) {
    const bool is_other = strncmp(name, "l_", 2) == 0;
    const char *joint = name + (is_other ? 2 : 0);
    const float turn = strcmp(joint, "hip") == 0 ? 0.3f : strcmp(joint, "hand") == 0 ? 0.9f : 2;
    return get_place(is_other ? 20 : 1, turn, turn);
}

// Checks that the mesh of that id, bent by the skin made, has its vertices where joints, by the file's own numbers of
// them, take them.
static void check_bent(const char *id, const uint8_t numbers[3][4], const cog_mat4 *joints) {
    const made_mesh *made = find_made(id);
    CHECK(made);
    const bool is_wide = made->layout.formats[5] == COG_GFX_VERTEX_UINT16X4;
    const size_t stride = is_wide ? 36 : 32;
    for (uint32_t i = 0; i < 3; i++) {
        const uint8_t *vertex = made->bytes + i * stride;
        cog_vec3 position, expected = {}, actual = {};
        float shares[4];
        memcpy(&position, vertex, sizeof position);
        memcpy(shares, vertex + stride - sizeof shares, sizeof shares);
        for (uint32_t k = 0; k < 4; k++) {
            uint16_t number = vertex[12 + k];
            if (is_wide) memcpy(&number, vertex + 12 + 2 * k, sizeof number);
            if (!(shares[k] > 0)) continue;
            CHECK(number < made_joint_count);
            const cog_mat4 drawn = cog_mat4_mul(get_pose(made_joints[number]), made_binds[number]);
            actual = cog_vec3_add(actual, cog_vec3_scale(cog_mat4_transform_point(drawn, position), shares[k]));
            const cog_mat4 own = joints[numbers[i][k]];
            expected = cog_vec3_add(expected, cog_vec3_scale(cog_mat4_transform_point(own, position), shares[k]));
        }
        check_floats(&expected.x, &actual.x, 3);
    }
}

static cog_mat4 get_bind(uint32_t index) {
    cog_mat4 bind;
    memcpy(&bind, data.binds[index], sizeof bind);
    return bind;
}

static void check_joint_names(const char *expected) {
    char names[128] = "";
    for (uint32_t i = 0; i < made_joint_count; i++)
        snprintf(names + strlen(names), sizeof names - strlen(names), i ? " %s" : "%s", made_joints[i]);
    CHECK_EQ_STR(expected, names);
    CHECK_EQ_UINT(1, made_skin_count);
}

static void check_characters(void) {
    CHECK(load("hero.gltf", hero_text).id);
    CHECK_EQ_STR("", logged);
    check_joint_names("hip hand tip");
    CHECK_EQ_STR("mesh_lods/0/0: mesh/0/0(0) mesh_lods/0/0/1(0)<0.34641 mesh_lods/0/0/2(0)<0.173205 "
                 "mesh_lods/0/0/3(0)<0.0866025",
                 lists);
    const cog_mat4 full[] = {cog_mat4_mul(get_pose("hip"), get_bind(0)), cog_mat4_mul(get_pose("hand"), get_bind(1))};
    const cog_mat4 level[] = {cog_mat4_mul(get_pose("tip"), get_bind(2)), full[1], full[0]};
    check_bent("mesh/0/0", data.joints, full);
    check_bent("mesh_lods/0/0/1", data.other_joints, level);
    CHECK_EQ_UINT(COG_GFX_VERTEX_NONE, find_made("mesh_lods/0/0/2")->layout.formats[5]);
    CHECK_EQ_UINT(COG_GFX_VERTEX_NONE, find_made("mesh_lods/0/0/2")->layout.formats[6]);
    CHECK_EQ_FLOAT(3, find_made("mesh_lods/0/0/3")->vertices[0][0], 1e-5f);

    // The full one's joints stand in for those of its names, as far from them as the two armatures are at rest.
    CHECK(load("twins.gltf", twins_text).id);
    CHECK_EQ_STR("", logged);
    check_joint_names("tip hand hip tip hand hip");
    const cog_mat4 apart = get_place(0.5f, 0, 0);
    cog_mat4 twin[3];
    for (uint32_t i = 0; i < 3; i++)
        twin[i] = cog_mat4_mul(get_pose(i == 0 ? "tip" : i == 1 ? "hand" : "hip"),
                               cog_mat4_mul(apart, get_bind(2 + i)));
    check_bent("mesh_lods/0/0/1", data.other_joints, twin);

    // With names of their own they are joints of the one skeleton.
    CHECK(load("strangers.gltf", TWINS("l_hip", "l_hand", "l_tip", "", "")).id);
    CHECK_EQ_STR("", logged);
    check_joint_names("tip hand hip l_tip l_hand l_hip");
    for (uint32_t i = 0; i < 3; i++)
        twin[i] = cog_mat4_mul(get_pose(i == 0 ? "l_tip" : i == 1 ? "l_hand" : "l_hip"), get_bind(2 + i));
    check_bent("mesh_lods/0/0/1", data.other_joints, twin);

    // What another object with the full mesh has no joint for.
    CHECK(load("copies.gltf", TWINS("hip", "hand", "tip", WITH(0) BY_SKIN(2), ", " SKIN("2, 3"))).id);
    CHECK_EQ_STR("\"copies.gltf\": nodes[10] \"Body_LOD1\" is left out: its skin has joints that those of nodes[9] and "
                 "its copies, whose level of detail it is, cannot take over", logged);
}

TEST_CHILD(loads_characters) {
    run(check_characters);
}

TEST(a_characters_levels_bend_by_one_skin_of_all_their_joints_as_each_would_by_its_own) {
    CHECK_CHILD_PASSED(loads_characters);
}

static const struct {
    const char *text, *outline, *log;
} armatures[] = {
    {twins_text, "-(- - mesh_lods/0/0)", ""},
    // A lamp in the hand of a level's armature stays there, and so does the armature.
    {CHARACTER(NODE("Hero", ABOVE("1, 2, 3, 4")) ", " NODE("hip", "") ", " NODE("Body_LOD0", WITH(0) BY_SKIN(0)) ", "
               NODE("Body_LOD1", WITH(1) BY_SKIN(1)) ", " NODE("hip", ABOVE("5")) ", " NODE("Lamp", WITH(2)) ", "
               NODE("Top", ""),
               "{\"joints\": [1, 1]}, {\"joints\": [4, 4, 4]}"), "-(-(-(mesh/2/0) mesh_lods/0/0) -)", ""},
    // An empty for each level: one whose objects have no such names is left out with its armature, but not where the
    // full one's objects are bent by that.
    {CHARACTER(NODE("Man_LOD0", ABOVE("1, 2")) ", " NODE("hip", "") ", " NODE("Body", WITH(0) BY_SKIN(0)) ", "
               NODE("Man_LOD1", ABOVE("4, 5")) ", " NODE("hip", "") ", " NODE("Body.001", WITH(1) BY_SKIN(1)) ", "
               NODE("Top", ""),
               "{\"joints\": [1, 1]}, {\"joints\": [4, 4, 4]}"), "-(-(mesh/0/0) -)",
     "\"armatures/2.gltf\": nodes[3] \"Man_LOD1\" is a level of detail by its name, so what is below it is left out, "
     "but for levels: nodes[5] \"Body.001\", the first of 1"},
    {CHARACTER(NODE("Man_LOD0", ABOVE("1")) ", " NODE("Body_LOD0", WITH(0) BY_SKIN(0)) ", "
               NODE("Man_LOD1", ABOVE("3, 4")) ", " NODE("hip", "") ", " NODE("Body_LOD1", WITH(1) BY_SKIN(1)) ", "
               NODE("Top", "") ", " NODE("Top", ""),
               "{\"joints\": [3, 3]}, {\"joints\": [3, 3, 3]}"), "-(- - - mesh_lods/0/0)", ""},
};

static void check_armatures(void) {
    const cog_world world = ecs_api->world_create();
    scene_api->create(world);
    for (uint32_t i = 0; i < sizeof armatures / sizeof *armatures; i++) {
        char id[32];
        snprintf(id, sizeof id, "armatures/%u.gltf", i);
        check_outline(world, load(id, armatures[i].text), armatures[i].outline);
        CHECK_EQ_STR(armatures[i].log, logged);
    }
}

TEST_CHILD(loads_armatures) {
    run(check_armatures);
}

TEST(the_armature_of_a_level_goes_with_it_unless_something_else_is_bent_by_it_or_hangs_on_it) {
    CHECK_CHILD_PASSED(loads_armatures);
}

// ---- parts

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
    CHECK_EQ_STR("mesh_lods/0/0: mesh/0/0(200) mesh_lods/0/0/1(16)<56.5685 mesh_lods/0/0/2(4)<11.3137; "
                 "mesh_lods/0/1: mesh/0/1(200) 0<69.282 mesh_lods/0/1/2(4)<13.8564; "
                 "material_lods/0/0: material/0 material/2 material/2; "
                 "material_lods/0/1: material/1 material/2 material/default", lists);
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
