// The simpler levels of detail of a mesh with morph targets made in code, cog_morph_mesh_lods_make (architecture.md,
// Scene, Levels of detail, and Morph targets), in a child: by pixels, a small ball that a target makes fat is as fat at
// its simpler level as its full mesh is, beside a target that the level has nothing of; what is made by settings of the
// game's; and what is refused.

#include "mesh_anim/characters.h"
#include "mesh_anim/builtin/moving.h"
#include "scene/builtin/offscreen.h"
#include "run.h"
#include "test.h"

#include "cog.h"

#include <math.h>

// The last vertex is in no triangle, and so in no simpler level, whichever of the others those keep.
enum { SEGMENTS = 32, RINGS = 24, BALL_COUNT = (SEGMENTS + 1) * (RINGS + 1), VERTEX_COUNT = BALL_COUNT + 1 };

static struct ball {
    cog_vec3 positions[VERTEX_COUNT], fatter[VERTEX_COUNT], mole[VERTEX_COUNT];
    uint32_t indices[RINGS * SEGMENTS * 6];
} ball;

// A ball of radius 1, with a target that makes it twice as large and one that moves the last vertex alone.
static void make_ball(void) {
    constexpr float pi = 3.14159265f;
    for (uint32_t i = 0; i < BALL_COUNT; i++) {
        const float turn = (float)(i % (SEGMENTS + 1) % SEGMENTS) * (2 * pi / SEGMENTS);
        const float down = (float)(i / (SEGMENTS + 1)) * (pi / RINGS);
        ball.positions[i] = ball.fatter[i] = (cog_vec3){sinf(down) * cosf(turn), cosf(down), sinf(down) * sinf(turn)};
    }
    ball.mole[BALL_COUNT].x = 0.1f;
    for (uint32_t i = 0; i < RINGS * SEGMENTS; i++) {
        const uint32_t a = i / SEGMENTS * (SEGMENTS + 1) + i % SEGMENTS, b = a + SEGMENTS + 1;
        const uint32_t square[6] = {a, a + 1, b + 1, a, b + 1, b};
        memcpy(&ball.indices[i * 6], square, sizeof square);
    }
}

static const cog_mesh_layout layout = {{COG_GFX_VERTEX_FLOAT32X3}};

static cog_mesh shown; // by the last view, the list's

static void keep_shown(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    for (uint32_t i = 0; i < draw->entity_count; i++)
        if (cog_record_value(cog_world_record(ecs_api->world_head(scene_world, "test"), draw->entities[i]),
                             scene_api->mesh_lods_component()))
            shown = draw->meshes[i];
}

// How many pixels are lit in the half of target left of its middle, or right of it.
static uint32_t count_lit(const uint8_t *target, bool is_right) {
    uint32_t count = 0;
    for (int32_t y = 0; y < target_height; y++)
        for (int32_t x = 0; x < target_width / 2; x++)
            count += pixel_in(target, x + (is_right ? target_width / 2 : 0), y)[1] > 0;
    return count;
}

static void check_levels(void) {
    core_api->on_log(count_warnings, nullptr);
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    make_ball();
    const cog_morph_target targets[] = {{"Fat", .positions = COG_BYTES(ball.fatter)},
                                        {"Mole", .positions = COG_BYTES(ball.mole)}};
    const cog_mesh_lods lods = cog_morph_mesh_lods_make(core_api->new_resource_id(), layout, COG_BYTES(ball.positions),
                                                        COG_BYTES(ball.indices), targets, 2, nullptr);
    CHECK(scene_api->mesh_lods_get_count(lods) >= 4);
    const cog_mesh full = mesh_anim_api->morph_mesh_create(core_api->new_resource_id(), layout,
                                                           COG_BYTES(ball.positions), COG_BYTES(ball.indices),
                                                           targets, 2);
    // 69 pixels large, past the fade to the level for 100.
    const cog_transform left = {{-100, 0, 0}, unturned, {20, 20, 20}}, right = {{100, 0, 0}, unturned, {20, 20, 20}};
    const cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = unlit});
    const cog_entity far = make_entity((const cog_component[]){scene_api->transform_component(),
                                                               scene_api->mesh_lods_component(),
                                                               scene_api->material_component()},
                                       (const void *const[]){&left, &lods, &material}, 3),
                     near = put_shape(right, full, material);
    CHECK(step_until_dispatch_ready() && step_until_mesh_ready(full) && settle_shader(unlit));
    static uint8_t target[target_width * target_height * 4];
    for (int is_fat = 0; is_fat < 2; is_fat++) {
        for (int i = 0; i < 2; i++) {
            CHECK(mesh_anim_api->morph_set_weight(scene, i ? far : near, "Fat", (float)is_fat));
            CHECK(mesh_anim_api->morph_set_weight(scene, i ? far : near, "Mole", 1));
        }
        CHECK(read_whole_target(target));
        const float area = (is_fat ? 4 : 1) * 3.14159265f * 20 * 20;
        CHECK_EQ_FLOAT(area, (float)count_lit(target, true), area * 0.03f);
        CHECK_EQ_FLOAT(area, (float)count_lit(target, false), area * 0.05f);
    }
    const mesh_anim_morph_mesh *level = mesh_anim_read_morph_mesh(shown);
    CHECK(level);
    CHECK(level->vertex_count < VERTEX_COUNT / 2);
    CHECK_EQ_STR("Mole", level->targets[1].name);
    CHECK_EQ_UINT(mesh_anim_no_block, level->targets[1].first_block);
    CHECK_EQ_UINT(0, warning_count);

    scene_api->mesh_lods_destroy(lods);
    core_api->on_log(keep_log, nullptr);
    const cog_morph_target damaged = {"Fat", .positions = {ball.fatter, sizeof ball.fatter - 12}};
    CHECK_EQ_UINT(0, cog_morph_mesh_lods_make(core_api->new_resource_id(), layout, COG_BYTES(ball.positions),
                                              COG_BYTES(ball.indices), &damaged, 1, nullptr).id);
    CHECK(strstr(core_api->get_last_error(), "target \"Fat\": positions.size"));

    cog_mesh_lods_settings settings = {.errors = {0.01f, 0.05f}, .error_count = 2, .most_triangles_kept = 1};
    const cog_mesh_lods fewer = cog_morph_mesh_lods_make(core_api->new_resource_id(), layout,
                                                         COG_BYTES(ball.positions), COG_BYTES(ball.indices), targets, 2,
                                                         &settings);
    CHECK_EQ_UINT(3, scene_api->mesh_lods_get_count(fewer));
    settings.errors[1] = 0.01f;
    CHECK_EQ_UINT(0, cog_morph_mesh_lods_make(core_api->new_resource_id(), layout, COG_BYTES(ball.positions),
                                              COG_BYTES(ball.indices), targets, 2, &settings).id);
    CHECK_EQ_STR("cog_morph_mesh_lods_make: settings->errors[1] is 0.01, not above 0.01, the one before it",
                 core_api->get_last_error());
}

BODY(check_levels)

TEST_CHILD(shows_levels) {
    compose_moving();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_shown, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_check_levels);
}

TEST(a_target_that_makes_a_ball_fat_does_so_at_its_simpler_level_too) {
    struct test_child child;
    SPAWN(shows_levels, &child);
    check_child(&child);
}
