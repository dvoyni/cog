// The measure of detail (api.md, scene; architecture.md, Scene, Detail): in this process, a camera's by its distance,
// its zoom and its picture's height, and the one control; then, each in a child, what COG_SCENE_DRAW_HOOK's subscriber
// is told of each view on headless, a frame's views agreeing whatever is set meanwhile, and a shader's by
// cog:wgsl/scene.

#include "cog.h"
#include "offscreen.h"
#include "run.h"
#include "scene/entities.h"
#include "test.h"

#include <math.h>

constexpr float right_angle = 1.57079632679489661923f;

// An entity of world at position, scaled by scale, with camera.
static cog_entity camera_at(cog_world world, cog_vec3 position, float scale, cog_camera camera) {
    const cog_transform transform = {position, cog_quat_identity(), {scale, scale, scale}};
    return entity_in(world, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                     (const void *const[]){&transform, &camera}, 2);
}

static void restore_detail(void) {
    CHANGE_DETAIL(detail, 1);
}

// ---- a camera's, asked for

TEST(a_cameras_detail_follows_from_the_distance_the_zoom_the_pictures_height_and_the_one_control) {
    test_at_end(restore_detail);
    cog_world world = ecs_api->world_create();
    cog_scene in = scene_api->create(world);
    const cog_size size = {1920, 1080};
    // At 1080 lines and 60 degrees a metre covers 6 pixels at 156 m, whichever way it lies, and whatever the entity's
    // scale.
    for (float scale = 1; scale <= 2; scale++) {
        cog_entity scaled = camera_at(world, (cog_vec3){5, 0, 0}, scale, (cog_camera){});
        cog_scene_detail wide = scene_api->camera_get_detail(in, scaled, size);
        CHECK(!wide.is_orthographic);
        CHECK_EQ_FLOAT(5, wide.position.x, 1e-4);
        CHECK_EQ_FLOAT(6, cog_scene_detail_get_pixels(&wide, (cog_vec3){5, 0, -155.885f}), 1e-3);
        CHECK_EQ_FLOAT(3, cog_scene_detail_get_pixels(&wide, (cog_vec3){5 + 2 * 155.885f, 0, 0}), 1e-3);
        CHECK(isfinite(cog_scene_detail_get_pixels(&wide, wide.position)));
    }
    // A right angle: half the height at one metre. Half the picture's height, by the target or the viewport, halves it.
    cog_entity eye = camera_at(world, (cog_vec3){}, 1, (cog_camera){.fov_y = right_angle});
    CHECK_EQ_FLOAT(540, scene_api->camera_get_detail(in, eye, size).pixels, 1e-2);
    CHECK_EQ_FLOAT(270, scene_api->camera_get_detail(in, eye, (cog_size){1920, 540}).pixels, 1e-2);
    cog_entity upper =
        camera_at(world, (cog_vec3){}, 1, (cog_camera){.fov_y = right_angle, .viewport = {0, 0, 1, 0.5f}});
    CHECK_EQ_FLOAT(270, scene_api->camera_get_detail(in, upper, size).pixels, 1e-2);
    // Orthographic, 100 metres high, twice that under a scale of 2: one answer everywhere.
    const cog_camera flat = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 100};
    for (float scale = 1; scale <= 2; scale++) {
        cog_scene_detail detail = scene_api->camera_get_detail(in, camera_at(world, (cog_vec3){}, scale, flat), size);
        CHECK(detail.is_orthographic);
        CHECK_EQ_FLOAT(10.8 / scale, cog_scene_detail_get_pixels(&detail, (cog_vec3){0, 0, -1}), 1e-4);
        CHECK_EQ_FLOAT(10.8 / scale, cog_scene_detail_get_pixels(&detail, (cog_vec3){0, 0, -900}), 1e-4);
    }
    // The control.
    CHANGE_DETAIL(detail, 0.5f);
    CHECK_EQ_FLOAT(270, scene_api->camera_get_detail(in, eye, size).pixels, 1e-2);
    // The way it looks and its top points, whatever its entity's scale.
    cog_entity turned = camera_at(world, (cog_vec3){}, 3, (cog_camera){});
    transform_of(world, turned)->rotation = cog_quat_from_euler(0, right_angle, right_angle);
    const cog_scene_detail aside = scene_api->camera_get_detail(in, turned, size);
    const cog_vec3 direction = aside.direction, up = aside.up;
    CHECK_EQ_FLOAT(-1, direction.x, 1e-6);
    CHECK_EQ_FLOAT(0, direction.y, 1e-6);
    CHECK_EQ_FLOAT(0, direction.z, 1e-6);
    CHECK_EQ_FLOAT(0, up.x, 1e-6);
    CHECK_EQ_FLOAT(0, up.y, 1e-6);
    CHECK_EQ_FLOAT(1, up.z, 1e-6);
    // None for what is no camera.
    EXPECT_ERROR("scene_api->camera_get_detail: camera has no camera");
    cog_entity plain = entity_in(world, nullptr, nullptr, 0);
    CHECK_EQ_FLOAT(0, scene_api->camera_get_detail(in, plain, size).pixels, 0);
    CHECK_EQ_STR("scene_api->camera_get_detail: camera has no camera", core_api->get_last_error());
    scene_api->destroy(in);
    ecs_api->world_destroy(world);
}

// ---- each view's, as a subscriber is told of it

static cog_scene_draw_data told[8];
static uint32_t told_count;

static void keep_told(void *, void *data) {
    if (told_count < 8) told[told_count] = *(const cog_scene_draw_data *)data;
    told_count++;
}

static cog_entity left_eye;
static cog_scene other_scene; // of a thing 141 pixels large, and one under a pixel
static bool is_setting;

// The cameras' views, the detail set to half between them and the rest, and nothing too small to be drawn; then, by
// matrices of the pass's own, a view, and the same by the left camera's detail, as a shadow's, twice; a pass whose
// detail is wrong, and another scene.
static void render_views(void *, cog_gfx_texture target) {
    told_count = 0;
    scene_api->update(scene);
    scene_api->render_forward(scene, target);
    if (is_setting) {
        CHANGE_DETAIL(detail, 0.5f);
        CHANGE_DETAIL(smallest_size, 0);
        CHECK_EQ_FLOAT(0.5, scene_api->get_detail_settings().detail, 0); // what is drawn by is another
    }
    cog_scene_pass pass = {.name = "color",
                           .view = cog_mat4_identity(),
                           .projection = cog_mat4_ortho(-100, 100, -50, 50, -1000, 1000),
                           .targets.color[0] = {.texture = target, .keep = true}};
    scene_api->draw(scene, &pass);
    pass.detail = scene_api->camera_get_detail(scene, left_eye, (cog_size){target_width, target_height});
    pass.detail.up = (cog_vec3){}; // read as the world's
    for (int i = 0; i < 2; i++) scene_api->draw(scene, &pass);
    pass.detail.pixels = -1;
    if (is_setting) scene_api->draw(scene, &pass);
    scene_api->update(other_scene);
    scene_api->render_forward(other_scene, target);
}

// Checks the frame's views, everything as large as scale has it, and how many things the other scene's shows.
static void check_views(float scale, uint32_t other_count) {
    CHECK_EQ_UINT(6, told_count);
    CHECK_EQ_FLOAT(scale, told[5].detail.pixels, 1e-4);
    CHECK_EQ_UINT(other_count, told[5].entity_count);
    for (int i = 0; i < 5; i++) {
        CHECK_EQ_FLOAT(-1, told[i].detail.direction.z, 1e-6);
        CHECK_EQ_FLOAT(1, told[i].detail.up.y, 1e-6);
    }
    // The scene's own camera, a unit a pixel, then each half of the split screen, the right one's height half the
    // target's and its zoom its own.
    CHECK(told[0].detail.is_orthographic);
    CHECK_EQ_FLOAT(scale, told[0].detail.pixels, 1e-4);
    CHECK(!told[1].detail.is_orthographic);
    CHECK_EQ_FLOAT(100 * scale, told[1].detail.pixels, 1e-2);
    CHECK_EQ_FLOAT(7, told[1].detail.position.x, 1e-4);
    CHECK_EQ_FLOAT(-7, told[1].view.m[12], 1e-4);
    CHECK_EQ_FLOAT(1, told[1].projection.m[5], 1e-4);
    CHECK_EQ_FLOAT(50 * sqrt(3) * scale, told[2].detail.pixels, 1e-2);
    // The pass's own, 100 metres on 200 pixels, and another view's in its place.
    CHECK(told[3].detail.is_orthographic);
    CHECK_EQ_FLOAT(2 * scale, told[3].detail.pixels, 1e-4);
    CHECK(!told[4].detail.is_orthographic);
    CHECK_EQ_FLOAT(told[1].detail.pixels, told[4].detail.pixels, 0);
    CHECK_EQ_FLOAT(7, told[4].detail.position.x, 1e-4);
    CHECK_EQ_FLOAT(told[3].projection.m[5], told[4].projection.m[5], 0);
    // Each says whose it is.
    CHECK(same_entity(scene_camera, told[0].detail.camera) && same_entity(left_eye, told[1].detail.camera));
    CHECK(!told[3].detail.camera.index && same_entity(left_eye, told[4].detail.camera));
}

static void telling_of_views(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    left_eye = camera_at(scene_world, (cog_vec3){7, 0, 0}, 1,
                         (cog_camera){.fov_y = right_angle, .viewport = {0, 0, 0.5f, 1}, .order = 1});
    camera_at(scene_world, (cog_vec3){}, 1, (cog_camera){.viewport = {0.5f, 0, 0.5f, 0.5f}, .order = 2});
    const cog_world world = ecs_api->world_create();
    other_scene = scene_api->create(world);
    camera_at(world, (cog_vec3){}, 1, (cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC});
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    for (int i = 0; i < 2; i++) {
        const float side = i ? .5f : 100;
        entity_in(world, (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component()},
                  (const void *const[]){&(cog_transform){{}, cog_quat_identity(), {side, side, side}}, &quad}, 2);
    }
    platform_api->on_render(render_views, nullptr);
    do CHECK(platform_api->test_step());
    while (!told[5].entity_count);
    // What is set inside a frame counts from the next, in every scene.
    is_setting = true;
    CHECK(platform_api->test_step());
    check_views(1, 1);
    CHECK_EQ_STR("scene_api->draw: pass->detail.pixels is -1, not a number of 0 or more", core_api->get_last_error());
    CHECK(platform_api->test_step());
    check_views(0.5f, 2);
}

BODY(telling_of_views)

TEST_CHILD(tells_of_each_views_detail) {
    test_register_headless();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_told, nullptr);
    test_get_apis();
    run_offscreen(body_telling_of_views);
}

TEST(each_view_has_its_own_detail_or_the_one_its_pass_gives_and_the_control_scales_them_all_from_the_next_frame) {
    struct test_child child;
    SPAWN(tells_of_each_views_detail, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // Nothing logged but what was refused.
    for (char *line = strtok(after_version(&child), "\n"); line; line = strtok(nullptr, "\n"))
        CHECK(strstr(line, "ERROR: scene_api->draw: pass->detail.pixels"));
}

// ---- a shader's

// Draws how many pixels a metre covers 100 metres ahead of the origin in red, and 400 in green, of 4 each.
static const char pixels_wgsl[] =
    "#include cog:wgsl/scene\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> @builtin(position) vec4f {\n"
    "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0);\n"
    "}\n"
    "@fragment fn fs_color() -> @location(0) vec4f {\n"
    "    return vec4f(cog_detail_pixels(vec3f(0.0, 0.0, -100.0)) / 4.0,\n"
    "                 cog_detail_pixels(vec3f(0.0, 0.0, -400.0)) / 4.0, 0.0, 1.0);\n"
    "}\n";

static void shading_by_detail(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), pixels_wgsl, nullptr, 0);
    cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    transform_of(scene_world, square((cog_entity){}, 0, 0, material))->position.z = -50;
    CHECK(settle_shader(shader));
    // A unit a pixel, everywhere.
    PROBE({AT(0, 0), {0, srgb_byte(0.25), srgb_byte(0.25), 255}, 1});
    // 200 pixels and a right angle: one at 100 metres, a quarter at 400, and twice that at a detail of 2.
    *(cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()) =
        (cog_camera){.fov_y = right_angle};
    PROBE({AT(0, 0), {0, srgb_byte(0.0625), srgb_byte(0.25), 255}, 1});
    CHANGE_DETAIL(detail, 2);
    PROBE({AT(0, 0), {0, srgb_byte(0.125), srgb_byte(0.5), 255}, 1});
}

BODY(shading_by_detail)

TEST_CHILD(shades_by_detail) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_shading_by_detail);
}

TEST(a_shader_reads_how_many_pixels_a_metre_covers_at_a_place) {
    struct test_child child;
    SPAWN(shades_by_detail, &child);
    check_child(&child);
}
