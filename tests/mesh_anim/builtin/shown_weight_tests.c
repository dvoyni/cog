// The weights a mesh with morph targets shows (architecture.md, Morph targets, Whose weight a mesh takes), all of them
// at once, as what draws it and what bounds it ask for them, a motion's among them; and the one warning for a name that
// no mesh has, on headless, once a character's meshes are there and drawn.

#include "mesh_anim/builtin/mesh_anim.h"
#include "mesh_anim/characters.h"
#include "scene/builtin/scene_run.h"
#include "run.h"
#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

// An entity below parent at x that draws mesh, or a group for mesh 0.
static cog_entity put_at(cog_entity parent, float x, cog_mesh mesh) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        scene_api->mesh_component()};
    return make_entity(components,
                       (const void *const[]){&(cog_transform){{x, 0, 0}, unturned, unscaled},
                                             &(cog_node){.parent = parent}, &mesh},
                       mesh.id ? 3 : 2);
}

static bool set(cog_entity entity, const char *target, float weight) {
    return mesh_anim_api->morph_set_weight(scene, entity, target, weight);
}

// ---- all of a mesh's

static uint32_t work_out_weights(cog_entity entity, cog_mesh mesh, float *weights) {
    const cog_world_head *world = ecs_api->world_head(scene_world, "test");
    mesh_anim_showing showing[COG_MOTION_MAX_PLAYING];
    const uint32_t count = mesh_anim_list_showing_above(scene, world, entity, showing);
    return mesh_anim_work_out_morph_weights(world, entity, mesh_anim_read_morph_mesh(mesh), showing, count, weights);
}

static void check_worked_out(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    enum { COUNT = 200 };
    static char names[COUNT][8];
    static cog_morph_target targets[COUNT];
    for (int i = 0; i < COUNT; i++) {
        snprintf(names[i], sizeof names[i], "%d", i * 37 % COUNT);
        targets[i] = (cog_morph_target){.name = names[i]};
    }
    targets[7].weight = 0.5f;
    targets[8].weight = 0.5f;
    const cog_mesh mesh = create_morph_mesh(core_api->new_resource_id(), targets, COUNT);
    CHECK(step_until_mesh_ready(mesh));
    const cog_entity hero = put_at((cog_entity){}, 0, (cog_mesh){}), face = put_at(hero, 0, mesh);
    float weights[COUNT];
    CHECK_EQ_UINT(2, work_out_weights(face, mesh, weights));

    CHECK(set(hero, names[8], 0));
    CHECK(set(hero, names[3], 2));
    CHECK(set(hero, names[150], 2));
    CHECK(set(hero, "none", 2));
    // Written by the game, whose name is a copy of its own.
    static char own_name[8];
    memcpy(own_name, names[150], sizeof own_name);
    const cog_morph_weights own = {{[63] = {own_name, -1}}};
    put(scene_world, face, mesh_anim_api->morph_weights_component(), &own);
    CHECK_EQ_UINT(3, work_out_weights(face, mesh, weights));
    for (int i = 0; i < COUNT; i++) {
        CHECK_EQ_FLOAT(i == 3 ? 2 : i == 7 ? 0.5f : i == 150 ? -1 : 0, weights[i], 0);
        float asked;
        CHECK(mesh_anim_api->morph_get_weight(scene, face, names[i], &asked));
        CHECK_EQ_FLOAT(weights[i], asked, 0);
    }
}

BODY(check_worked_out)

TEST_CHILD(works_weights_out) {
    compose();
    run_offscreen(body_check_worked_out);
}

TEST(a_mesh_shows_the_nearest_weight_of_each_target_or_its_own_and_tells_how_many_are_on) {
    CHECK_CHILD_PASSED(works_weights_out);
}

// ---- moved by a motion

static void check_moved(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    enum { COUNT = 200 };
    static char names[COUNT][8];
    static cog_morph_target targets[COUNT];
    static cog_motion_track tracks[COUNT];
    static const float now[] = {0};
    static float values[COUNT];
    for (int i = 0; i < COUNT; i++) {
        snprintf(names[i], sizeof names[i], "%d", i * 37 % COUNT);
        targets[i] = (cog_morph_target){.name = names[i], .weight = 0.5f};
        values[i] = (float)i;
        tracks[COUNT - 1 - i] = (cog_motion_track){.kind = COG_MOTION_TRACK_MORPH, .key_count = 1, .times = now,
                                                   .values = &values[i], .target = names[i]};
    }
    const cog_mesh mesh = create_morph_mesh(core_api->new_resource_id(), targets, COUNT);
    CHECK(step_until_mesh_ready(mesh));
    const cog_transform unmoved = {{}, unturned, unscaled};
    const cog_skeleton skeleton = create_skeleton(&(cog_joint){"hips", nullptr, unmoved}, 1);
    const cog_entity hero = create_character(scene_world, (cog_entity){}, unmoved, skeleton);
    const cog_entity face = put_at(hero, 0, mesh);
    // All but the first two, one of which the game gives a weight, as it does another.
    const cog_motion motion = mesh_anim_api->motion_create(core_api->new_resource_id(),
                                                           &(cog_motion_desc){skeleton, tracks, COUNT - 2});
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, motion, COG_MOTION_HOLD, 0));
    CHECK(set(hero, names[1], 0));
    CHECK(set(face, names[150], -1));
    float weights[COUNT];
    CHECK_EQ_UINT(COUNT - 1, work_out_weights(face, mesh, weights));
    for (int i = 0; i < COUNT; i++)
        CHECK_EQ_FLOAT(i == 0 ? 0.5f : i == 1 ? 0 : i == 150 ? -1 : (float)i, weights[i], 0);
}

BODY(check_moved)

TEST_CHILD(works_motions_out) {
    compose();
    run_offscreen(body_check_moved);
}

TEST(a_mesh_shows_what_a_motion_gives_each_target_that_the_game_does_not) {
    CHECK_CHILD_PASSED(works_motions_out);
}

// ---- a name that no mesh has

static void load_shape(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    create_morph_mesh(res, &(cog_morph_target){"Torn"}, 1);
}

#define CHECK_WARNED(count, ...)                                                                                       \
    do {                                                                                                               \
        for (int frame = 0; frame < 2; frame++) CHECK(platform_api->test_step());                                      \
        CHECK_EQ_UINT(count, warning_count);                                                                           \
        char expected[160];                                                                                            \
        snprintf(expected, sizeof expected, "mesh_anim: entity %u has a weight for the morph target \"%s\", which no " \
                                            "mesh at it or below has", __VA_ARGS__);                                   \
        CHECK_EQ_STR(expected, logged);                                                                                \
    } while (0)

static void check_warned(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    platform_api->on_render(draw_scene, nullptr);
    core_api->loader_register("*.shape", COG_LOADER_READ_FILE, load_shape, nullptr);
    mount_held();
    const cog_mesh face = create_morph_mesh(core_api->new_resource_id(), &(cog_morph_target){"Smile"}, 1);
    const cog_mesh shirt = scene_api->mesh_get("held/shirt.shape");
    // One out of view, and one whose shirt still loads.
    const cog_entity away = put_at((cog_entity){}, 5000, face);
    const cog_entity hero = put_at((cog_entity){}, 0, face), worn = put_at(hero, 0, shirt);
    CHECK(set(away, "Smlie", 1));
    CHECK(set(hero, "Smile", 1));
    CHECK(set(hero, "Torn", 1));
    CHECK(set(hero, "Tron", 1));
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")));
    for (int frame = 0; frame < 3; frame++) CHECK(platform_api->test_step());
    CHECK_EQ_STR("", logged);

    CHECK(release_read());
    CHECK(step_until_mesh_ready(shirt));
    CHECK_WARNED(1, hero.index, "Tron");
    // Let go and given again it is known, and a new one is looked for.
    CHECK(mesh_anim_api->morph_clear_weight(scene, hero, "Tron"));
    CHECK(set(hero, "Tron", 1));
    CHECK(set(worn, "Smile", 1));
    CHECK_WARNED(2, worn.index, "Smile");
    CHECK(set(worn, "Smlie", 1));
    CHECK_WARNED(3, worn.index, "Smlie");
    move_to(scene_world, away, (cog_vec3){});
    CHECK_WARNED(4, away.index, "Smlie");
}

BODY(check_warned)

TEST_CHILD(warns_of_names) {
    compose();
    core_api->on_log(count_warnings, nullptr);
    run_offscreen(body_check_warned);
}

TEST(a_name_no_mesh_of_a_character_has_is_warned_of_once_when_they_are_all_there_and_drawn) {
    CHECK_CHILD_PASSED(warns_of_names);
}
