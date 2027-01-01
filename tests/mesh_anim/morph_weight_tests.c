// The weights a game gives morph targets by their names (architecture.md, Morph targets, Whose weight a mesh takes), on
// headless, each test in a child stepping a cog_test_run: which one a mesh takes, on a character, its clothes, a rider
// and what is held, let go and given again; the names there are; what is refused; and a save.

#include "mesh_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <stdio.h>

static cog_world world;
static cog_scene scene;

static const cog_transform unmoved = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};

static void create_scene(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
}

// A mesh of targets, READY.
static cog_mesh make_mesh(const cog_morph_target *targets, uint32_t count) {
    const cog_mesh mesh = create_morph_mesh(core_api->new_resource_id(), targets, count);
    while (mesh.id && !scene_api->mesh_get_extra(mesh) && platform_api->test_step()) {}
    return mesh;
}

// An entity below parent with mesh, or a group for mesh 0.
static cog_entity put_below(cog_entity parent, cog_mesh mesh) {
    return entity_in(world, (const cog_component[]){scene_api->node_component(), scene_api->mesh_component()},
                     (const void *const[]){&(cog_node){.parent = parent}, &mesh}, mesh.id ? 2 : 1);
}

static bool set(cog_entity entity, const char *target, float weight) {
    return mesh_anim_api->morph_set_weight(scene, entity, target, weight);
}

// NAN where none is told.
static float get(cog_entity entity, const char *target) {
    float weight;
    return mesh_anim_api->morph_get_weight(scene, entity, target, &weight) ? weight : NAN;
}

#define CHECK_NAMES(entity, ...)                                                                                       \
    do {                                                                                                               \
        const char *expected[] = {__VA_ARGS__}, *names[8] = {};                                                        \
        const uint32_t count = sizeof expected / sizeof *expected;                                                     \
        CHECK_EQ_UINT(count, mesh_anim_api->morph_get_targets(scene, entity, names, 8));                               \
        for (uint32_t name = 0; name < count; name++) CHECK_EQ_STR(expected[name], names[name]);                       \
    } while (0)

static void check_taken(void) {
    create_scene();
    const cog_mesh body_mesh = make_mesh((const cog_morph_target[]){{"Smile"}, {"Size", .weight = 0.25f}}, 2);
    const cog_mesh shirt_mesh = make_mesh((const cog_morph_target[]){{"Size", .weight = 0.5f}, {"Torn"}}, 2);
    const cog_mesh sword_mesh = make_mesh(&(cog_morph_target){"Bent"}, 1);
    const cog_skeleton skeleton = create_skeleton(&(cog_joint){"hips", nullptr, unmoved}, 1);
    const cog_entity horse = create_character(world, (cog_entity){}, unmoved, skeleton);
    put_below(horse, make_mesh((const cog_morph_target[]){{"Size"}, {"Mane"}}, 2));
    const cog_entity hero = create_character(world, horse, unmoved, skeleton);
    const cog_entity body = put_below(hero, body_mesh);

    // The mesh's own, asked of the character and of the mesh.
    CHECK_EQ_FLOAT(0.25f, get(hero, "Size"), 0);
    CHECK_EQ_FLOAT(0.25f, get(body, "Size"), 0);
    CHECK(isnan(get(hero, "Mane")));

    CHECK(set(hero, "Size", 1.92f));
    CHECK(set(horse, "Size", 3));
    CHECK_EQ_FLOAT(1.92f, get(body, "Size"), 0);
    // Put on later, and one that differs there alone.
    const cog_entity clothes = put_below(hero, (cog_mesh){});
    const cog_entity shirt = put_below(clothes, shirt_mesh), other = put_below(clothes, shirt_mesh);
    CHECK_EQ_FLOAT(1.92f, get(shirt, "Size"), 0);
    CHECK(set(shirt, "Size", -1));
    CHECK(set(clothes, "Torn", 1));
    CHECK_EQ_FLOAT(-1, get(shirt, "Size"), 0);
    CHECK_EQ_FLOAT(1, get(shirt, "Torn"), 0);
    CHECK_EQ_FLOAT(1.92f, get(other, "Size"), 0);
    // A sword in the hand, then in no one's.
    const cog_entity sword = put_below(hero, sword_mesh);
    CHECK(set(hero, "Bent", 0.75f));
    CHECK_EQ_FLOAT(0.75f, get(sword, "Bent"), 0);
    CHECK_NAMES(hero, "Smile", "Size", "Torn", "Bent");
    CHECK_NAMES(clothes, "Size", "Torn");
    CHECK_NAMES(horse, "Size", "Mane");
    CHECK_EQ_UINT(4, mesh_anim_api->morph_get_targets(scene, hero, nullptr, 0));
    const char *names[2] = {[1] = "kept"};
    CHECK_EQ_UINT(4, mesh_anim_api->morph_get_targets(scene, hero, names, 1));
    CHECK_EQ_STR("Smile", names[0]);
    CHECK_EQ_STR("kept", names[1]);
    scene_api->node_set_parent(world, sword, (cog_entity){});
    CHECK_EQ_FLOAT(0, get(sword, "Bent"), 0);

    // At 0 it is off, and let go it is the mesh's own again.
    CHECK(set(hero, "Size", 0));
    CHECK_EQ_FLOAT(0, get(body, "Size"), 0);
    CHECK(mesh_anim_api->morph_clear_weight(scene, hero, "Size"));
    CHECK_EQ_FLOAT(0.25f, get(body, "Size"), 0);
    CHECK_EQ_FLOAT(0.75f, get(hero, "Bent"), 0);
    CHECK(set(hero, "Smile", 1));
    CHECK(mesh_anim_api->morph_clear_weight(scene, hero, nullptr));
    CHECK_EQ_FLOAT(0, get(body, "Smile"), 0);
    CHECK(isnan(get(hero, "Bent")));
    CHECK(mesh_anim_api->morph_clear_weight(scene, body, "Smile"));
    CHECK_EQ_STR("", core_api->get_last_error());
}

TEST_CHILD(takes_weights) {
    compose();
    run_stepping(0, check_taken);
}

TEST(a_mesh_takes_the_nearest_weight_as_far_as_its_character_until_it_is_let_go) {
    CHECK_CHILD_PASSED(takes_weights);
}

// ---- what is refused, and a name kept

static void check_refused(const char *expected, bool is_done) {
    CHECK(!is_done);
    CHECK_EQ_STR(expected, core_api->get_last_error());
}

TEST_CHILD(refuses_weights) {
    compose();
    create_scene();
    const cog_entity hero = put_below((cog_entity){}, (cog_mesh){});
#define SET "mesh_anim_api->morph_set_weight: "
    check_refused(SET "target is NULL", set(hero, nullptr, 1));
    check_refused(SET "the weight of \"Smile\" is not a finite number", set(hero, "Smile", INFINITY));
    CHECK(!ecs_api->entity_read(world, hero, mesh_anim_api->morph_weights_component()));
    char name[8];
    for (int i = 0; i < COG_MORPH_MAX_WEIGHTS; i++) {
        snprintf(name, sizeof name, "%d", i);
        CHECK(set(hero, name, (float)i));
    }
    check_refused(SET "entity 1 has weights for 64 targets already, the most there may be, and none for \"Smile\"",
                  set(hero, "Smile", 1));
    CHECK_EQ_FLOAT(5, get(hero, "5"), 0);
    // One of them again takes no other place, and one let go leaves its own.
    CHECK(set(hero, "63", -2));
    CHECK(mesh_anim_api->morph_clear_weight(scene, hero, "5"));
    CHECK(set(hero, "Smile", 1));
    CHECK_EQ_FLOAT(-2, get(hero, "63"), 0);
    CHECK_EQ_FLOAT(1, get(hero, "Smile"), 0);
#undef SET
}

TEST(sixty_four_names_have_a_weight_on_one_entity_and_one_that_is_refused_changes_nothing) {
    CHECK_CHILD_PASSED(refuses_weights);
}

// ---- in a save

TEST_CHILD(saves_weights) {
    compose();
    create_scene();
    const cog_skeleton skeleton = create_skeleton(&(cog_joint){"hips", nullptr, unmoved}, 1);
    const cog_entity hero = create_character(world, (cog_entity){}, unmoved, skeleton);
    CHECK(set(hero, "Smile", 1.5f));
    CHECK(set(hero, "Size", -0.5f));
    const cog_world saved = world;
    create_scene();
    const cog_entity loaded = copy_by_save(world, saved);
    CHECK_EQ_FLOAT(1.5f, get(loaded, "Smile"), 0);
    CHECK_EQ_FLOAT(-0.5f, get(loaded, "Size"), 0);
}

TEST(a_save_keeps_the_weights_a_game_gave) {
    CHECK_CHILD_PASSED(saves_weights);
}
