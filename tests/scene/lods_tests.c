// Lists of levels of detail (api.md, scene; architecture.md, Scene, Levels of detail), through the api: a list refused
// and counted, in this process; then, each in a child with a headless device, the first mesh that an update gives an
// entity with a list, by which its bounds and a ray go; a mesh of the game's beside a list, warned of once; a list taken
// off; a list made late and destroyed; and a prefab's file and a world's save that name a list. The same of a list of
// materials, where it is another.

#include "test.h"
#include "text_files.h"
#include "entities.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <string.h>

// A triangle as wide and as high as size, at z 0.
static cog_mesh make_triangle(float size) {
    const float positions[] = {0, 0, 0, size, 0, 0, 0, size, 0};
    return scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                  COG_BYTES(positions), (cog_bytes){});
}

static cog_mesh_lods make_lods(const cog_mesh_lod *lods, uint32_t count) {
    return scene_api->mesh_lods_create(core_api->new_resource_id(), lods, count);
}

// A list of first, then of simpler under 50 pixels.
static cog_mesh_lods make_pair(cog_mesh first, cog_mesh simpler) {
    return make_lods((cog_mesh_lod[]){{first}, {simpler, .pixels = 50}}, 2);
}

static void check_refused(const char *error, const cog_mesh_lod *lods, uint32_t count) {
    EXPECT_ERROR(error);
    CHECK_EQ_UINT(0, make_lods(lods, count).id);
}

TEST(a_list_of_one_to_8_levels_is_made_and_counted_and_any_other_is_0_and_sets_the_last_error) {
    const cog_mesh mesh = make_triangle(1);
    cog_mesh_lod lods[9];
    for (int i = 0; i < 9; i++) lods[i] = (cog_mesh_lod){.mesh = mesh, .pixels = (float)(100 - i)};
    lods[0].pixels = NAN; // not read
    lods[3].mesh = (cog_mesh){};
    cog_mesh_lods one = make_lods(lods, 1), most = make_lods(lods, COG_MESH_MAX_LODS);
    CHECK_EQ_UINT(1, scene_api->mesh_lods_get_count(one));
    CHECK_EQ_UINT(8, scene_api->mesh_lods_get_count(most));
    CHECK_EQ_UINT(0, scene_api->mesh_lods_get_count((cog_mesh_lods){}));

    check_refused("scene_api->mesh_lods_create: count is 0, not 1 to 8 levels", lods, 0);
    check_refused("scene_api->mesh_lods_create: count is 9, not 1 to 8 levels", lods, 9);
    check_refused("scene_api->mesh_lods_create: lods is NULL", nullptr, 2);
    check_refused("scene_api->mesh_lods_create: the first level's mesh is 0", (cog_mesh_lod[]){{}, {mesh}}, 2);
    check_refused("scene_api->mesh_lods_create: level 1's pixels is -1, not a finite number of 0 or more",
                  (cog_mesh_lod[]){{mesh}, {mesh, .pixels = -1}}, 2);
    check_refused("scene_api->mesh_lods_create: level 1's pixels is inf, not a finite number of 0 or more",
                  (cog_mesh_lod[]){{mesh}, {mesh, .pixels = INFINITY}}, 2);

    scene_api->mesh_lods_destroy(one);
    scene_api->mesh_lods_destroy(most);
    EXPECT_ERROR("scene_api->mesh_lods_get_count: resource 0x");
    CHECK_EQ_UINT(0, scene_api->mesh_lods_get_count(one));
    scene_api->mesh_destroy(mesh);
}

static cog_material_lods make_materials(const cog_material *materials, uint32_t count) {
    return scene_api->material_lods_create(core_api->new_resource_id(), materials, count);
}

TEST(a_list_of_one_to_8_materials_is_made_and_counted_and_any_other_is_0_and_sets_the_last_error) {
    const cog_material materials[9] = {}; // each the default
    cog_material_lods most = make_materials(materials, COG_MESH_MAX_LODS);
    CHECK_EQ_UINT(8, scene_api->material_lods_get_count(most));
    CHECK_EQ_UINT(0, scene_api->material_lods_get_count((cog_material_lods){}));
    EXPECT_ERROR("scene_api->material_lods_create: count is 0, not 1 to 8 levels");
    CHECK_EQ_UINT(0, make_materials(materials, 0).id);
    EXPECT_ERROR("scene_api->material_lods_create: count is 9, not 1 to 8 levels");
    CHECK_EQ_UINT(0, make_materials(materials, 9).id);
    EXPECT_ERROR("scene_api->material_lods_create: materials is NULL");
    CHECK_EQ_UINT(0, make_materials(nullptr, 2).id);
    // A list of materials is none of meshes.
    EXPECT_ERROR("scene_api->mesh_lods_get_count: resource 0x");
    CHECK_EQ_UINT(0, scene_api->mesh_lods_get_count((cog_mesh_lods){most.id}));
    scene_api->material_lods_destroy(most);
    EXPECT_ERROR("scene_api->material_lods_get_count: resource 0x");
    CHECK_EQ_UINT(0, scene_api->material_lods_get_count(most));
}

// ---- what an update gives

static cog_scene scene;
static cog_world world;

static void make_scene(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
}

static void destroy_scene(void) {
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

// An entity of world at x with lods, and with mesh where it is given.
static cog_entity make_listed(float x, cog_mesh_lods lods, cog_mesh mesh) {
    const cog_transform transform = {{x, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}};
    return entity_in(world, (const cog_component[]){scene_api->transform_component(), scene_api->mesh_lods_component(),
                                                    scene_api->mesh_component()},
                     (const void *const[]){&transform, &lods, &mesh}, mesh.id ? 3 : 2);
}

static void set_lods(cog_entity entity, const cog_mesh_lods *lods) {
    put(world, entity, scene_api->mesh_lods_component(), lods);
}

// How wide entity's bounds are, below 0 for none.
static float get_width(cog_entity entity) {
    const cog_bounds *bounds = ecs_api->entity_read(world, entity, scene_api->bounds_component());
    return bounds ? bounds->box.max.x - bounds->box.min.x : -1;
}

// Checks that entity has mesh, width wide, by its list.
static void check_given(cog_entity entity, cog_mesh mesh, float width) {
    CHECK_EQ_UINT(mesh.id, mesh_of(world, entity).id);
    CHECK(is_mesh_derived(world, entity));
    CHECK_EQ_FLOAT(width, get_width(entity), 1e-5f);
}

static void check_first_mesh(void) {
    make_scene();
    const cog_mesh full = make_triangle(4), simpler = make_triangle(2);
    CHECK(platform_api->test_step()); // the meshes are ready
    const cog_mesh loading = make_triangle(6);
    cog_entity listed = make_listed(0, make_pair(full, simpler), (cog_mesh){});
    cog_entity waiting = make_listed(20, make_pair(loading, simpler), (cog_mesh){}); // the same table's
    cog_entity own = entity_in(world, (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component()},
                               (const void *const[]){&(cog_transform){{40, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}, &simpler}, 2);
    scene_api->update(scene);
    check_given(listed, full, 4);
    CHECK_EQ_UINT(loading.id, mesh_of(world, waiting).id);
    CHECK_EQ_FLOAT(-1, get_width(waiting), 0); // none until its mesh is ready
    CHECK(!is_mesh_derived(world, own));
    CHECK_EQ_FLOAT(2, get_width(own), 0);

    // Within the full mesh alone.
    cog_scene_hit hit;
    CHECK(scene_api->raycast(scene, (cog_ray){{3, 3, 5}, {0, 0, -1}}, UINT32_MAX, &hit));
    CHECK(same_entity(listed, hit.entity));

    CHECK(platform_api->test_step());
    scene_api->update(scene);
    check_given(waiting, loading, 6);

    // Another list, in place.
    set_lods(listed, (cog_mesh_lods[]){make_pair(simpler, full)});
    scene_api->update(scene);
    check_given(listed, simpler, 2);
    destroy_scene();
}

static void check_both(void) {
    make_scene();
    const cog_mesh full = make_triangle(4), other = make_triangle(3), third = make_triangle(2);
    CHECK(platform_api->test_step());
    const cog_mesh_lods lods = make_pair(full, third), others = make_pair(other, third);
    cog_entity both = make_listed(0, lods, other);
    scene_api->update(scene); // warns
    check_given(both, full, 4);

    // Set again beside the list, which wins again, silently.
    put(world, both, scene_api->mesh_component(), &third);
    scene_api->update(scene);
    check_given(both, full, 4);

    // A list in the place of another is no mesh of the game's, nor is the quad a sprite had.
    cog_entity listed = make_listed(10, lods, (cog_mesh){});
    cog_entity sprite = make_listed(20, (cog_mesh_lods){}, (cog_mesh){});
    put(world, sprite, scene_api->sprite_component(), &(cog_sprite){.sprite = gfx_api->sprite_get("cog:sprites/white")});
    scene_api->update(scene);
    CHECK(mesh_of(world, sprite).id);
    set_lods(listed, &others);
    set_lods(sprite, &others);
    scene_api->update(scene);
    check_given(listed, other, 3);
    check_given(sprite, other, 3);
    destroy_scene();
}

static void check_taken_off(void) {
    make_scene();
    const cog_mesh full = make_triangle(4), other = make_triangle(3);
    CHECK(platform_api->test_step());
    const cog_mesh_lods lods = make_pair(full, other);
    cog_entity entities[3];
    for (int i = 0; i < 3; i++) entities[i] = make_listed((float)i * 10, lods, (cog_mesh){});
    scene_api->update(scene);

    // Its list removed, the first keeps the full mesh, and the others are set one, the second that very one.
    const cog_mesh set[3] = {full, full, other};
    for (int i = 0; i < 3; i++) {
        set_lods(entities[i], nullptr);
        if (i) put(world, entities[i], scene_api->mesh_component(), &set[i]);
    }
    for (int update = 0; update < 2; update++) {
        scene_api->update(scene);
        for (int i = 0; i < 3; i++) {
            CHECK_EQ_UINT(set[i].id, mesh_of(world, entities[i]).id);
            CHECK(!is_mesh_derived(world, entities[i]));
            CHECK_EQ_FLOAT(i == 2 ? 3 : 4, get_width(entities[i]), 0);
        }
    }
    destroy_scene();
}

// Until its list is made an entity has no mesh, and none once it is destroyed.
static void check_late_list(void) {
    make_scene();
    const cog_mesh full = make_triangle(4);
    CHECK(platform_api->test_step());
    const cog_resource res = core_api->new_resource_id(); // nothing is made into it yet
    cog_entity listed = make_listed(0, (cog_mesh_lods){res.id}, (cog_mesh){});
    scene_api->update(scene);
    CHECK_EQ_UINT(0, mesh_of(world, listed).id);
    cog_mesh_lods lods = scene_api->mesh_lods_create(res, &(cog_mesh_lod){full}, 1);
    scene_api->update(scene);
    check_given(listed, full, 4);
    scene_api->mesh_lods_destroy(lods);
    scene_api->update(scene); // logs
    CHECK_EQ_UINT(0, mesh_of(world, listed).id);
    CHECK_EQ_FLOAT(-1, get_width(listed), 0);
    destroy_scene();
}

// Checks that entity has material, derived or not.
static void check_material(cog_entity entity, cog_material material, bool is_derived) {
    CHECK_EQ_UINT(material.id, material_of(world, entity).id);
    CHECK(is_material_derived(world, entity) == is_derived);
}

static void put_materials(cog_entity entity, const cog_material_lods *materials) {
    put(world, entity, scene_api->material_lods_component(), materials);
}

static void check_materials(void) {
    make_scene();
    const cog_mesh full = make_triangle(4);
    CHECK(platform_api->test_step());
    const cog_material bark = make_unlit_into(core_api->new_resource_id()),
                       picture = make_unlit_into(core_api->new_resource_id()), none = {};
    const cog_material_lods barks = make_materials((cog_material[]){bark, picture}, 2),
                            pictures = make_materials(&picture, 1), defaults = make_materials(&none, 1);

    // Beside a list of meshes, beside a mesh, and on a sprite, in the place of what scene gave that.
    cog_entity listed = make_listed(0, make_pair(full, full), (cog_mesh){});
    cog_entity meshed = make_listed(10, (cog_mesh_lods){}, full);
    cog_entity sprite = make_listed(20, (cog_mesh_lods){}, (cog_mesh){});
    put(world, sprite, scene_api->sprite_component(),
        &(cog_sprite){.sprite = gfx_api->sprite_get("cog:sprites/white")});
    put_materials(listed, &barks);
    put_materials(meshed, &barks);
    scene_api->update(scene);
    CHECK(material_of(world, sprite).id);
    put_materials(sprite, &barks);
    scene_api->update(scene);
    check_given(listed, full, 4);
    check_material(listed, bark, true);
    check_material(meshed, bark, true);
    check_material(sprite, bark, true);

    // Another list, one whose first is the default, and one of the game's own beside a list, which is warned of.
    put_materials(listed, &pictures);
    put_materials(sprite, &defaults);
    put(world, meshed, scene_api->material_component(), &picture);
    scene_api->update(scene);
    check_material(listed, picture, true);
    check_material(sprite, none, true);
    check_material(meshed, bark, true);

    // The list taken off, the material stays as the entity's own; destroyed, its entity has none.
    put_materials(meshed, nullptr);
    scene_api->material_lods_destroy(pictures);
    scene_api->update(scene); // logs
    check_material(meshed, bark, false);
    CHECK(!ecs_api->entity_read(world, listed, scene_api->material_component()));
    check_given(listed, full, 4);
    destroy_scene();
}

// ---- a list with an id

static cog_mesh loaded_first; // of the list the loader makes

static void load_lods(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    scene_api->mesh_lods_create(res, &(cog_mesh_lod){loaded_first}, 1);
}

static void load_materials(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    scene_api->material_lods_create(res, &(cog_material){}, 1);
}

static const char *get_text(const char *path) {
    return strcmp(path, "tree.prefab.json") == 0
               ? "[{\"entity\": 1, \"cog_node\": {}, \"cog_transform\": {}, \"cog_mesh_lods\": {\"id\": \"tree.lods\"}, "
                 "\"cog_material_lods\": {\"id\": \"tree.barks\"}}]"
               : nullptr;
}

static void step_until_loaded(const char *id) {
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
}

static void check_named(void) {
    core_api->loader_register("*.lods", 0, load_lods, nullptr);
    core_api->loader_register("*.barks", 0, load_materials, nullptr);
    make_scene();
    const cog_mesh full = make_triangle(4);
    loaded_first = full;
    cog_prefab prefab = ecs_api->prefab_get("tree.prefab.json");
    step_until_loaded("tree.prefab.json");
    step_until_loaded("tree.lods");
    step_until_loaded("tree.barks");
    cog_entity tree;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = 1, .roots = &tree}));
    drain(world, buffer);
    scene_api->update(scene);
    check_given(tree, full, 4);
    check_material(tree, (cog_material){}, true);

    cog_json_writer out = {};
    cog_world_write_json(&out, nullptr, world, &(cog_world_writing){.entities = &tree, .entity_count = 1});
    CHECK(out.ptr && strstr(out.ptr, "\"cog_mesh_lods\":{\"id\":\"tree.lods\"}") && !strstr(out.ptr, "\"cog_mesh\""));
    CHECK(strstr(out.ptr, "\"cog_material_lods\":{\"id\":\"tree.barks\"}") && !strstr(out.ptr, "\"cog_material\""));
    core_api->free(out.ptr);
    destroy_scene();
}

static int run_body(void *checks) {
    mount_text_files(get_text);
    ((void (*)(void))checks)();
    return 0;
}

static void run(void (*checks)(void)) {
    test_register_headless();
    cog_prefab_loader_register();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, (void *)checks));
}

TEST_CHILD(gives_the_first_mesh) {
    run(check_first_mesh);
}

TEST(an_entity_with_a_list_is_given_its_first_mesh_by_which_its_bounds_and_a_ray_go) {
    struct test_child child;
    SPAWN(gives_the_first_mesh, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(gives_an_entity_both) {
    run(check_both);
}

TEST(a_mesh_of_the_games_beside_a_list_is_warned_of_once_and_replaced) {
    struct test_child child;
    SPAWN(gives_an_entity_both, &child);
    const char *warning = strstr(child.output, "has a cog_mesh of its own beside its cog_mesh_lods");
    CHECK(warning && !strstr(warning + 1, "WARN"));
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(takes_lists_off) {
    run(check_taken_off);
}

TEST(a_list_taken_off_leaves_the_mesh_the_entity_has_or_is_set_as_its_own) {
    struct test_child child;
    SPAWN(takes_lists_off, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(makes_a_list_late) {
    run(check_late_list);
}

TEST(an_entity_has_no_mesh_until_its_list_is_made_and_none_once_it_is_destroyed) {
    struct test_child child;
    SPAWN(makes_a_list_late, &child);
    CHECK(strstr(child.output, "scene_api->update: resource 0x") && strstr(child.output, "is stale"));
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(gives_the_first_material) {
    run(check_materials);
}

TEST(an_entity_with_a_list_of_materials_has_its_first_in_the_place_of_any_other) {
    struct test_child child;
    SPAWN(gives_the_first_material, &child);
    const char *warning = strstr(child.output, "has a cog_material of its own beside its cog_material_lods");
    CHECK(warning && !strstr(warning + 1, "WARN"));
    CHECK(strstr(child.output, "scene_api->update: resource 0x") && strstr(child.output, "is stale"));
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(loads_a_list_by_its_id) {
    run(check_named);
}

TEST(a_prefabs_file_and_a_save_name_a_list_by_its_id) {
    struct test_child child;
    SPAWN(loads_a_list_by_its_id, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
