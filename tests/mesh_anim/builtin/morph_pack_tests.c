// The form of morph targets (architecture.md, Morph targets, The form of a target), read back from the packed data as
// the dispatch's shader reads it, a mesh's and those of levels of detail that share copies of its vertices; and what a
// mesh with targets carries of them, from its create until it is destroyed or lost with its device, drawn meanwhile as
// any mesh.

#include "mesh_anim/builtin/mesh_anim.h"
#include "mesh_anim/characters.h"
#include "mesh_anim/builtin/packed_numbers.h"
#include "scene/builtin/offscreen.h"
#include "run.h"
#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

// ---- read back

// What target of morphs, packed into numbers, does to a vertex. False for one it does not move.
static bool read_record(const mesh_anim_morph_mesh *morphs, const uint32_t *numbers, uint32_t target,
                        uint32_t vertex, cog_vec3 *position, cog_vec3 *normal) {
    *position = *normal = (cog_vec3){};
    if (morphs->targets[target].first_block == mesh_anim_no_block) return false;
    const uint32_t *block =
        &numbers[morphs->packed->vertex_count * 4 + 2 * (morphs->targets[target].first_block + vertex / 32)];
    const uint32_t bit = 1u << vertex % 32;
    if (!(block[0] & bit)) return false;
    const uint32_t *record =
        &numbers[morphs->packed->first_record + 3 * (block[1] + (uint32_t)__builtin_popcount(block[0] & (bit - 1)))];
    *position = cog_vec3_scale(
        (cog_vec3){read_snorm(record[0], 0, 16), read_snorm(record[0], 16, 16), read_snorm(record[1], 0, 16)},
        morphs->packed->range);
    *normal = cog_vec3_scale(
        (cog_vec3){read_snorm(record[1], 16, 8), read_snorm(record[1], 24, 8), read_snorm(record[2], 0, 8)}, 2);
    return true;
}

static float get_farthest_apart(cog_vec3 a, cog_vec3 b) {
    return fmaxf(fabsf(a.x - b.x), fmaxf(fabsf(a.y - b.y), fabsf(a.z - b.z)));
}

enum { VERTEX_COUNT = 1000, TARGET_COUNT = 5 }; // no whole number of blocks

// A head's vertices, its normals in a format that is no float's, and targets of a face's size: two that move a part of
// it, one of them its normals too, one that moves all, one that moves nothing and one too little to be told.
typedef struct face {
    struct {
        cog_vec3 position;
        int16_t normal[4];
    } vertices[VERTEX_COUNT];
    cog_vec3 positions[TARGET_COUNT][VERTEX_COUNT], normals[TARGET_COUNT][VERTEX_COUNT];
} face;

static const cog_mesh_layout face_layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_SNORM16X4}};

static void make_face(face *made) {
    cog_rng rng = core_api->rng_seed(3);
    for (int i = 0; i < VERTEX_COUNT; i++) {
        made->vertices[i].position = pick_vector(&rng, 0.12f);
        const cog_vec3 normal = cog_vec3_normalize(pick_vector(&rng, 1));
        made->vertices[i].normal[0] = (int16_t)(normal.x * 32767);
        made->vertices[i].normal[1] = (int16_t)(normal.y * 32767);
        made->vertices[i].normal[2] = (int16_t)(normal.z * 32767);
        if (i % 7 < 2) made->positions[0][i] = pick_vector(&rng, 0.03f);
        if (i > 600) made->positions[1][i] = pick_vector(&rng, 0.002f), made->normals[1][i] = pick_vector(&rng, 1.9f);
        made->positions[2][i] = pick_vector(&rng, 0.01f);
        made->positions[4][i] = pick_vector(&rng, 1e-7f);
    }
    // Normals alone, one past what a record holds.
    made->normals[1][5] = (cog_vec3){0.5f, 0, -3};
}

static mesh_anim_morph_mesh *make_morphs(mesh_anim_packed_targets *packed, uint32_t first_vertex,
                                         uint32_t vertex_count) {
    mesh_anim_morph_mesh *morphs =
        core_api->alloc_zero(sizeof *morphs + TARGET_COUNT * sizeof(mesh_anim_morph_target));
    *morphs = (mesh_anim_morph_mesh){packed, first_vertex, vertex_count, .target_count = TARGET_COUNT};
    return morphs;
}

static void read_back(void) {
    static face made;
    make_face(&made);
    cog_morph_target targets[TARGET_COUNT];
    mesh_anim_largest_change largest[TARGET_COUNT];
    for (int i = 0; i < TARGET_COUNT; i++) {
        targets[i] = (cog_morph_target){.positions = COG_BYTES(made.positions[i]),
                                        .normals = COG_BYTES(made.normals[i])};
        largest[i] = (mesh_anim_largest_change){mesh_anim_find_largest(targets[i].positions),
                                                mesh_anim_find_largest(targets[i].normals)};
    }
    targets[0].normals = (cog_bytes){};
    mesh_anim_packed_targets shared;
    mesh_anim_morph_mesh *morphs = make_morphs(&shared, 0, VERTEX_COUNT);
    const mesh_anim_morph_vertices own = {
        .layout = &face_layout, .bytes = COG_BYTES(made.vertices), .own_count = VERTEX_COUNT};
    const cog_bytes packed = mesh_anim_pack_targets(&own, targets, largest, &shared, &morphs, 1);
    const uint32_t *numbers = packed.ptr;

    // The mesh's own, a normal within a hundredth of a degree.
    float normal_off = 0;
    for (uint32_t i = 0; i < VERTEX_COUNT; i++) {
        CHECK(memcmp(&numbers[i * 4], &made.vertices[i].position, sizeof(cog_vec3)) == 0);
        const int16_t *normal = made.vertices[i].normal;
        const cog_vec3 own = cog_vec3_normalize((cog_vec3){normal[0], normal[1], normal[2]});
        normal_off = fmaxf(normal_off, cog_vec3_length(cog_vec3_sub(unpack_normal(numbers[i * 4 + 3]), own)));
    }
    CHECK(normal_off < 0.01f * 0.0174533f);

    // Each target, off by half a step at the most, and no farther than it is said to reach.
    float farthest_off = 0, turned_off = 0;
    uint32_t record_count = 0;
    for (uint32_t target = 0; target < TARGET_COUNT; target++) {
        cog_box reach = {};
        float distance = 0;
        for (uint32_t i = 0; i < VERTEX_COUNT; i++) {
            cog_vec3 position, normal, asked = made.normals[target][i];
            record_count += read_record(morphs, numbers, target, i, &position, &normal);
            asked.z = fmaxf(asked.z, -2);
            farthest_off = fmaxf(farthest_off, get_farthest_apart(made.positions[target][i], position));
            turned_off = fmaxf(turned_off, get_farthest_apart(asked, normal));
            reach.min = (cog_vec3){fminf(reach.min.x, position.x), fminf(reach.min.y, position.y),
                                   fminf(reach.min.z, position.z)};
            reach.max = (cog_vec3){fmaxf(reach.max.x, position.x), fmaxf(reach.max.y, position.y),
                                   fmaxf(reach.max.z, position.z)};
            distance = fmaxf(distance, cog_vec3_length(position));
        }
        const mesh_anim_morph_target *told = &morphs->targets[target];
        CHECK(get_farthest_apart(reach.min, told->reach.min) < 1e-7f);
        CHECK(get_farthest_apart(reach.max, told->reach.max) < 1e-7f);
        CHECK_EQ_FLOAT(distance, told->distance, 1e-7f);
    }
    CHECK(farthest_off <= 0.0300001f / 32767 / 2 * 1.01f);
    CHECK(turned_off <= 2.0f / 127 / 2 * 1.01f);
    // 286 of the first, 399 of the second and one of its normals alone, all of the third, and nothing of the rest.
    CHECK_EQ_UINT(286 + 400 + 1000, record_count);
    CHECK_EQ_UINT(mesh_anim_no_block, morphs->targets[3].first_block);
    CHECK_EQ_UINT(mesh_anim_no_block, morphs->targets[4].first_block);
    CHECK_EQ_UINT(1000 * 16 + 3 * 32 * 8 + record_count * 12, packed.size);
    core_api->free((void *)packed.ptr);
    core_api->free(morphs);
}

// Two levels over copies of every other vertex from the last on, 300 of them and the first 190 of those.
static void read_levels(void) {
    enum { COPIED = 300, FEWER = 190 };
    static face made;
    make_face(&made);
    static typeof(made.vertices[0]) vertices[VERTEX_COUNT + COPIED];
    memcpy(vertices, made.vertices, sizeof made.vertices);
    uint32_t sources[COPIED];
    for (uint32_t i = 0; i < COPIED; i++) {
        sources[i] = VERTEX_COUNT - 1 - 2 * i;
        vertices[VERTEX_COUNT + i] = made.vertices[sources[i]];
    }
    // One that moves the last copy alone, and one that moves a vertex of no copy.
    memset(made.positions[3], 0, sizeof made.positions[3]);
    memset(made.positions[4], 0, sizeof made.positions[4]);
    made.positions[3][sources[COPIED - 1]].y = 0.01f;
    made.positions[4][0].y = 0.01f;
    cog_morph_target targets[TARGET_COUNT];
    mesh_anim_largest_change largest[TARGET_COUNT] = {};
    for (int i = 0; i < TARGET_COUNT; i++) {
        targets[i] = (cog_morph_target){.positions = COG_BYTES(made.positions[i])};
        largest[i].position = mesh_anim_find_largest(targets[i].positions);
    }
    mesh_anim_packed_targets shared;
    mesh_anim_morph_mesh *meshes[3] = {make_morphs(&shared, 0, VERTEX_COUNT),
                                       make_morphs(&shared, VERTEX_COUNT, COPIED),
                                       make_morphs(&shared, VERTEX_COUNT, FEWER)};
    const mesh_anim_morph_vertices both = {.layout = &face_layout, .bytes = COG_BYTES(vertices),
                                           .own_count = VERTEX_COUNT, .copied_count = COPIED, .sources = sources};
    const cog_bytes packed = mesh_anim_pack_targets(&both, targets, largest, &shared, meshes, 3);
    const uint32_t *numbers = packed.ptr;
    CHECK_EQ_UINT(VERTEX_COUNT + COPIED, shared.vertex_count);
    CHECK(memcmp(&numbers[(VERTEX_COUNT + 7) * 4], &vertices[VERTEX_COUNT + 7].position, sizeof(cog_vec3)) == 0);
    for (int level = 1; level < 3; level++)
        for (uint32_t target = 0; target < TARGET_COUNT; target++) {
            float distance = 0, farthest_off = 0;
            for (uint32_t i = 0; i < meshes[level]->vertex_count; i++) {
                cog_vec3 own, moved, normal;
                read_record(meshes[0], numbers, target, sources[i], &own, &normal);
                read_record(meshes[level], numbers, target, i, &moved, &normal);
                farthest_off = fmaxf(farthest_off, get_farthest_apart(own, moved));
                distance = fmaxf(distance, cog_vec3_length(moved));
            }
            CHECK_EQ_FLOAT(0, farthest_off, 0);
            CHECK_EQ_FLOAT(distance, meshes[level]->targets[target].distance, 1e-7f);
            const bool is_left_out = target == 4 || (target == 3 && level == 2);
            CHECK_EQ_INT(is_left_out, meshes[level]->targets[target].first_block == mesh_anim_no_block);
        }
    core_api->free((void *)packed.ptr);
    for (int i = 0; i < 3; i++) core_api->free(meshes[i]);
}

TEST_CHILD(reads_back) {
    compose();
    read_back();
}

TEST_CHILD(reads_levels) {
    compose();
    read_levels();
}

TEST(a_target_read_back_is_off_by_half_a_step_and_what_it_does_not_move_takes_no_memory) {
    CHECK_CHILD_PASSED(reads_back);
}

TEST(a_level_has_what_its_targets_do_to_the_vertices_it_copies_and_leaves_out_one_that_moves_none_of_them) {
    CHECK_CHILD_PASSED(reads_levels);
}

TEST(a_normal_of_no_length_packs_to_none_and_each_axis_to_itself) {
    CHECK_EQ_UINT(0x80008000, mesh_anim_pack_normal((cog_vec3){}));
    for (int i = 0; i < 6; i++) {
        float axis[3] = {};
        axis[i / 2] = i % 2 ? -3 : 3;
        const cog_vec3 read = unpack_normal(mesh_anim_pack_normal((cog_vec3){axis[0], axis[1], axis[2]}));
        CHECK(get_farthest_apart(cog_vec3_scale(read, 3), (cog_vec3){axis[0], axis[1], axis[2]}) < 1e-3f);
    }
}

TEST(targets_whose_blocks_alone_pass_128_mib_are_not_packed) {
    static union {
        mesh_anim_morph_mesh mesh;
        char room[sizeof(mesh_anim_morph_mesh) + COG_MORPH_MAX_TARGETS * sizeof(mesh_anim_morph_target)];
    } kept;
    kept.mesh.target_count = COG_MORPH_MAX_TARGETS;
    mesh_anim_largest_change largest[COG_MORPH_MAX_TARGETS];
    for (int i = 0; i < COG_MORPH_MAX_TARGETS; i++) largest[i] = (mesh_anim_largest_change){1, 0};
    // It tells by those alone, before it reads a vertex or a target.
    const mesh_anim_morph_vertices most = {.layout = &face_layout, .own_count = mesh_anim_most_morph_vertices};
    mesh_anim_packed_targets shared;
    CHECK_EQ_UINT(0, mesh_anim_pack_targets(&most, nullptr, largest, &shared,
                                            (mesh_anim_morph_mesh *const[]){&kept.mesh}, 1).size);
}

// ---- on a mesh

static const char loaded[] = "faces/square.mesh";

// A square from -20 to 20 facing the camera, with two targets, the second with no name.
static void load_square(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    static const cog_vec3 corners[] = {{-20, -20, 0}, {20, -20, 0}, {20, 20, 0}, {-20, 20, 0}};
    static const cog_vec3 raised[4] = {[2] = {0, 30, 0}, [3] = {0, 40, 0}};
    static const uint32_t indices[] = {0, 1, 2, 0, 2, 3};
    const cog_morph_target targets[] = {{.name = "Tall", .positions = COG_BYTES(raised), .weight = 0.25f}, {}};
    mesh_anim_api->morph_mesh_create(res, (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, COG_BYTES(corners),
                                     COG_BYTES(indices), targets, 2);
}

// Silently for one that is gone.
static bool is_ready(cog_gfx_buffer buffer) {
    cog_resource_state state;
    return core_api->resource_object(buffer.id, gfx_api->resource_type(COG_GFX_RESOURCE_BUFFER), nullptr, &state,
                                     nullptr) &&
           state == COG_RESOURCE_READY;
}

// Checks what the square carries, with its buffer in *buffer.
static void check_square(cog_mesh mesh, cog_gfx_buffer *buffer) {
    const mesh_anim_morph_mesh *morphs = mesh_anim_read_morph_mesh(mesh);
    CHECK(morphs);
    CHECK_EQ_UINT(4, morphs->vertex_count);
    CHECK_EQ_UINT(2, morphs->target_count);
    CHECK_EQ_STR("Tall", morphs->targets[0].name);
    CHECK_EQ_FLOAT(0.25f, morphs->targets[0].default_weight, 0);
    CHECK_EQ_FLOAT(40, morphs->targets[0].reach.max.y, 1e-4f);
    CHECK_EQ_STR("target/1", morphs->targets[1].name);
    CHECK_EQ_STR("HAS_MORPH_TARGETS", scene_api->mesh_get_extra(mesh)->flag);
    CHECK(is_ready(morphs->packed->buffer));
    *buffer = morphs->packed->buffer;
}

static void draw_square(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_mesh mesh = scene_api->mesh_get(loaded);
    CHECK(step_until_mesh_ready(mesh));
    cog_gfx_buffer first = {}, second = {};
    check_square(mesh, &first);
    const cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = unlit});
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()},
                (const void *const[]){&(cog_transform){{}, unturned, unscaled}, &mesh, &material}, 3);
    CHECK(settle_shader(unlit));
    PROBE({AT(0, 0), WHITE}, {AT(0, 30), BLACK});

    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(unlit) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    CHECK(settle_shader(unlit) && step_until_mesh_ready(mesh) && settle_variants());
    check_square(mesh, &second);
    CHECK(first.id != second.id);
    PROBE({AT(0, 0), WHITE}, {AT(0, 30), BLACK});

    core_api->resources_unload((const char *const[]){loaded}, 1);
    CHECK(platform_api->test_step() && platform_api->test_step());
    CHECK(!is_ready(second));
    // One more, there still as the game quits.
    CHECK(step_until_mesh_ready(scene_api->mesh_get(loaded)));
}

BODY(draw_square)

TEST_CHILD(draws_a_square) {
    test_register_builtins();
    cog_plugin_register_builtins_3d();
    test_get_apis();
    core_api->loader_register(loaded, 0, load_square, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_draw_square);
}

TEST(a_mesh_with_targets_is_drawn_has_its_targets_again_after_a_device_loss_and_takes_them_with_it) {
    struct test_child child;
    SPAWN(draws_a_square, &child);
    check_child(&child);
}
