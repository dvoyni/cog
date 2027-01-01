// Shadows that spot lights cast (architecture.md, Scene, Shadows), in children stepping an offscreen cog_test_run. On
// headless, by what the inspection hook saw: that each light that a camera sees has a map, drawn once for all cameras,
// in an array that grows with them and leaves the sun's as it is. By pixels, a picture with shadows against the same
// with the lamp hidden and with one that casts none: no stripes under a lamp low over the ground, a thing's shadow from
// its foot on, a lamp that shines out of its shade past its bulb, and one wider than its map.

#include "cog.h"
#include "offscreen.h"
#include "run.h"
#include "scene/builtin/shadows.h"
#include "test.h"

#include <math.h>
#include <string.h>

static cog_entity add_light(cog_vec3 position, cog_quat rotation, cog_light light) {
    const cog_transform transform = {position, rotation, {1, 1, 1}};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component(),
                                               scene_api->visibility_component()},
                       (const void *const[]){&transform, &light, &(cog_visibility){true, 1}}, 3);
}

static cog_entity add_mesh(const char *mesh_id, cog_vec3 position, cog_vec3 scale) {
    const cog_transform transform = {position, cog_quat_identity(), scale};
    const cog_mesh mesh = scene_api->mesh_get(mesh_id);
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component()},
                       (const void *const[]){&transform, &mesh}, 2);
}

static cog_light *write_light(cog_entity light) {
    return ecs_api->entity_write(scene_world, light, scene_api->light_component());
}

static cog_quat look_down(void) {
    return cog_quat_from_euler(-1.57079633f, 0, 0);
}

// ---- what is drawn, and when

// Checks the names of the last frame's passes, each by its first letter: d, a map, or c, a camera's picture.
#define CHECK_PASSES(names)                                                                                            \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        const scene_inspected_pass *passes_ = passes_drawn(sizeof names - 1);                                          \
        CHECK(passes_);                                                                                                \
        for (size_t i_ = 0; i_ < sizeof names - 1; i_++) CHECK_EQ_INT(names[i_], passes_[i_].name[0]);                 \
    } while (0)

// The layers of the spot lights' maps that the last frame's pass at index reads.
static uint32_t count_layers(uint32_t index) {
    uint32_t count;
    return gfx_api->texture_get_layers(scene_inspection(&count)[index].bindings[6].texture);
}

static void drawing_maps(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255}); // seen by an orthographic camera of 640 by 200 m
    scene_inspect(true);
    put(scene_world, scene_camera, scene_api->camera_component(),
        &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .far_plane = 100});
    const cog_light asking = {.type = COG_LIGHT_SPOT, .range = 10, .outer_angle = 1, .cast_shadows = true};
    const cog_entity left = add_light((cog_vec3){-200, 5, -50}, look_down(), asking);
    add_mesh("cog:meshes/cube", (cog_vec3){-200, -4, -50}, (cog_vec3){8, 8, 8});
    // The second time for the variants that the map asks for.
    for (int i = 0; i < 2; i++)
        CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")) && platform_api->test_step());
    CHECK_PASSES("dc");
    const scene_inspected_pass *passes = passes_drawn(2);
    const cog_gfx_texture empty = passes[1].bindings[5].texture; // with no sun that casts
    CHECK(passes[1].bindings[6].texture.id != empty.id);
    CHECK_EQ_UINT(1, count_layers(1));
    // Nothing nearer than a hundredth of its range is in it, nor farther than all of it.
    const cog_mat4 clip_from_world = cog_mat4_mul(passes[0].projection, passes[0].view);
    CHECK_EQ_FLOAT(0, cog_mat4_transform_point(clip_from_world, (cog_vec3){-200, 4.9f, -50}).z, 1e-5f);
    CHECK_EQ_FLOAT(10, cog_mat4_transform_point(clip_from_world, (cog_vec3){-200, -5, -50}).z, 1e-4f); // times w

    // One that holds nothing, one that lights none of the camera's layers, one out of the picture and one that does not
    // ask draw none.
    const cog_entity right = add_light((cog_vec3){200, 5, -50}, look_down(), asking);
    cog_light other = asking;
    other.layers = 2;
    add_light((cog_vec3){-200, 5, -50}, look_down(), other);
    add_light((cog_vec3){500, 5, -50}, look_down(), asking);
    add_mesh("cog:meshes/cube", (cog_vec3){500, -4, -50}, (cog_vec3){8, 8, 8});
    other = asking;
    other.cast_shadows = false;
    add_light((cog_vec3){-200, 5, -50}, look_down(), other);
    CHECK_PASSES("dc");
    CHECK_EQ_UINT(1, count_layers(1));

    // A second camera, which sees the right one too, draws that alone, once the array has room for both.
    add_mesh("cog:meshes/cube", (cog_vec3){200, -4, -50}, (cog_vec3){8, 8, 8});
    put(scene_world, scene_camera, scene_api->camera_component(),
        &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .far_plane = 100, .viewport = {0, 0, .5f, 1}});
    transform_of(scene_world, scene_camera)->position = (cog_vec3){-200, 0, 0};
    const cog_transform middle = {{}, cog_quat_identity(), {1, 1, 1}};
    const cog_entity whole = make_entity(
        (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&middle, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .far_plane = 100,
                                                     .order = 1}}, 2);
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.camera.cascades = 1;
    settings.spot_size = 256;
    settings.spot_edge = (cog_shadow_edge){5, 2};
    scene_api->set_shadow_settings(&settings);
    CHECK_PASSES("dcddc"); // the first one's map again, since the array it was in had one layer
    CHECK_EQ_UINT(2, count_layers(4));
    CHECK_PASSES("dcdc");
    passes = passes_drawn(4);
    CHECK_EQ_UINT(passes[1].bindings[6].texture.id, passes[3].bindings[6].texture.id);
    cog_size size;
    uint32_t samples;
    CHECK(gfx_api->texture_ready(passes[3].bindings[6].texture, 0, nullptr, &size, &samples));
    CHECK_EQ_INT(256, size.w);
    const gpu_shadows *values = passes[3].bindings[4].data.ptr; // the last camera's
    CHECK_EQ_FLOAT(5, values->spot_edge[0], 0);
    CHECK_EQ_FLOAT(2, values->spot_edge[1], 0);
    uint32_t count;
    const cog_entity *visible = scene_api->get_visible_lights(scene, whole, &count);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t map = values->lights[i] & 0xffff;
        CHECK_EQ_UINT(same_entity(visible[i], left) ? 17 : same_entity(visible[i], right) ? 18 : 0, map);
    }

    // A sun beside them has its own, and the array does not shrink.
    write_light(left)->cast_shadows = false;
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.far_plane = 300});
    add_light((cog_vec3){}, look_down(), (cog_light){.type = COG_LIGHT_DIRECTIONAL, .cast_shadows = true});
    const cog_gfx_texture maps = passes[3].bindings[6].texture;
    CHECK_PASSES("dcddc"); // the sun's for each, and the right one's for the second camera alone
    passes = passes_drawn(5);
    CHECK(passes[1].bindings[5].texture.id != empty.id);
    CHECK_EQ_UINT(empty.id, passes[1].bindings[6].texture.id);
    CHECK_EQ_UINT(maps.id, passes[4].bindings[6].texture.id);

    // They go with the scene, though no lamp casts any more.
    write_light(right)->cast_shadows = false;
    CHECK_PASSES("dcdc");
    scene_api->destroy(scene);
    CHECK_EQ_UINT(0, gfx_api->texture_get_layers(maps)); // which logs that it is stale
    scene = (cog_scene){};
}

BODY(drawing_maps)

TEST_CHILD(draws_spot_maps) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_drawing_maps);
}

TEST(each_spot_light_that_is_seen_has_a_map_drawn_once_for_all_cameras_in_an_array_that_grows_beside_the_suns) {
    struct test_child child;
    SPAWN(draws_spot_maps, &child);
    CHECK_EQ_INT(0, child.exit_code);
    static const char stale[] = "ERROR: gfx_api->texture_get_layers: resource 0x";
    const char *output = after_version(&child);
    CHECK(!strncmp(output, stale, sizeof stale - 1));
    CHECK(!strstr(output + 1, "ERROR: ") && !strstr(output, "shadow_spot_tests.c") && !strstr(output, "scene_run.h"));
}

// ---- by pixels

typedef uint8_t picture[target_width * target_height * 4];

static picture shown, hidden, uncast; // with shadows, with the lamp hidden, and with its casting none

static cog_entity lamp;

static void show_lamp(bool is_visible) {
    ((cog_visibility *)ecs_api->entity_write(scene_world, lamp, scene_api->visibility_component()))->visible = is_visible;
}

// Reads the picture in all three, with the lamp at position, turned by rotation, as light is.
static bool read_pictures(cog_vec3 position, cog_quat rotation, cog_light light) {
    light.type = COG_LIGHT_SPOT;
    *write_light(lamp) = light;
    *transform_of(scene_world, lamp) = (cog_transform){position, rotation, {1, 1, 1}};
    const cog_gfx_shader lit = gfx_api->shader_get("cog:shaders/lit");
    if (!settle_shader(lit) || !read_whole_target(uncast)) return false;
    show_lamp(false);
    if (!read_whole_target(hidden)) return false;
    show_lamp(true);
    write_light(lamp)->cast_shadows = true;
    return platform_api->test_step() && settle_shader(lit) && read_whole_target(shown);
}

// Checks that the place at position is in the lamp's shadow, and so as it is without the lamp, or lit, as with one that
// casts none.
static void check_shadow(cog_vec3 position, bool is_shadowed) {
    cog_vec2 pixel;
    CHECK(scene_api->camera_get_target_pixel(scene, scene_camera, position, &pixel));
    const int32_t x = (int32_t)pixel.x, y = (int32_t)pixel.y;
    const uint8_t *without = pixel_in(hidden, x, y), *with = pixel_in(uncast, x, y), *is = pixel_in(shown, x, y);
    char message[96];
    snprintf(message, sizeof message, "at %g, %g, %g: %u, where it is %u in shadow and %u lit", (double)position.x,
             (double)position.y, (double)position.z, is[0], without[0], with[0]);
    CHECK(test_check(with[0] > without[0] + 8 && probe_near(is, is_shadowed ? without : with, 2), __FILE__, __LINE__,
                     message));
}

static void casting(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){.05f, .05f, .05f});
    // From 20 m above, 40 m by 12.
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.fov_y = .6f, .far_plane = 40});
    *transform_of(scene_world, scene_camera) = (cog_transform){{0, 20, 0}, look_down(), {1, 1, 1}};
    lamp = add_light((cog_vec3){}, look_down(), (cog_light){});
    add_mesh("cog:meshes/cube", (cog_vec3){0, -1, 0}, (cog_vec3){60, 2, 60});

    // Low over bare ground, which casts too: no pixel of it is darker, near the lamp or far off.
    CHECK(read_pictures((cog_vec3){-16, 1.5f, 0}, cog_quat_from_euler(-.06f, -1.57079633f, 0),
                        (cog_light){.intensity = 300, .range = 60, .outer_angle = .7f}));
    CHECK(has_same_pixels(shown, uncast, 1));
    // Nor right under it, whichever way the ground's depth is rounded at a height.
    for (float height = 3.1f; height < 7; height += .7f) {
        CHECK(read_pictures((cog_vec3){0, height, 0}, look_down(),
                            (cog_light){.intensity = 60, .range = 14, .outer_angle = 1}));
        CHECK(has_same_pixels(shown, uncast, 1));
    }

    // A box whose right edge is 1.5 m from the axis and 1 m high, under a lamp at 4 m, and so a shadow to 2 m.
    const cog_vec3 whole = {1, 1, 1};
    add_mesh("cog:meshes/cube", (cog_vec3){-11, .5f, 0}, whole);
    const cog_light lit = {.intensity = 60, .range = 14, .outer_angle = 1};
    CHECK(read_pictures((cog_vec3){-12, 4, 0}, look_down(), lit));
    check_shadow((cog_vec3){-10.4f, 0, 0}, true); // at its foot
    check_shadow((cog_vec3){-10.1f, 0, 0}, true);
    check_shadow((cog_vec3){-9.8f, 0, 0}, false);
    check_shadow((cog_vec3){-12.5f, 0, 0}, false);
    // Of its top, which faces the lamp squarely, every pixel.
    for (float x = -11.4f; x < -10.6f; x += .1f) check_shadow((cog_vec3){x, 1, .2f}, false);

    // A bulb round the lamp, within a hundredth of its range, and its shade, open below, which lets light out to 5 m.
    add_mesh("cog:meshes/sphere", (cog_vec3){0, 4, 0}, (cog_vec3){.15f, .15f, .15f});
    for (int i = 0; i < 4; i++) {
        const float side = i % 2 ? .5f : -.5f;
        add_mesh("cog:meshes/cube", i < 2 ? (cog_vec3){side, 4, 0} : (cog_vec3){0, 4, side},
                 i < 2 ? (cog_vec3){.02f, .8f, 1} : (cog_vec3){1, .8f, .02f});
    }
    CHECK(read_pictures((cog_vec3){0, 4, 0}, look_down(),
                        (cog_light){.intensity = 200, .range = 10, .inner_angle = 1, .outer_angle = 1.2f}));
    check_shadow((cog_vec3){2, 0, 0}, false);
    check_shadow((cog_vec3){4.5f, 0, 0}, false);
    check_shadow((cog_vec3){5.6f, 0, 0}, true);

    // One of 69 degrees to each side with a map of 45, and so of 2 m round its axis, and a box as high and as near as
    // the first, whose shadow goes on to 2.9 m.
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.spot_widest_angle = .785398163f;
    scene_api->set_shadow_settings(&settings);
    add_mesh("cog:meshes/cube", (cog_vec3){11.05f, .5f, 0}, whole);
    const cog_light wide = {.intensity = 40, .range = 10, .inner_angle = 1, .outer_angle = 1.2f};
    CHECK(read_pictures((cog_vec3){12, 2, 0}, look_down(), wide));
    check_shadow((cog_vec3){10.3f, 0, 0}, true);
    check_shadow((cog_vec3){9.6f, 0, 0}, false);
    check_shadow((cog_vec3){10.1f, 0, .85f}, false); // within the square round it
    settings.spot_widest_angle = 1.3f;
    scene_api->set_shadow_settings(&settings);
    CHECK(read_whole_target(shown));
    check_shadow((cog_vec3){9.6f, 0, 0}, true);
    check_shadow((cog_vec3){10.1f, 0, .85f}, true);

    // Two at once, each by its own map, and the same after a device loss.
    static picture before;
    memcpy(before, shown, sizeof before);
    cog_light other = lit;
    other.type = COG_LIGHT_SPOT;
    other.cast_shadows = true;
    add_light((cog_vec3){-12, 4, 0}, look_down(), other);
    CHECK(read_pictures((cog_vec3){12, 2, 0}, look_down(), wide));
    check_shadow((cog_vec3){9.6f, 0, 0}, true);
    cog_vec2 dark, bright; // the other's
    CHECK(scene_api->camera_get_target_pixel(scene, scene_camera, (cog_vec3){-10.1f, 0, 0}, &dark) &&
          scene_api->camera_get_target_pixel(scene, scene_camera, (cog_vec3){-9.8f, 0, 0}, &bright));
    CHECK(probe_near(pixel_in(shown, (int32_t)dark.x, (int32_t)dark.y),
                     pixel_in(before, (int32_t)dark.x, (int32_t)dark.y), 2));
    CHECK(pixel_in(shown, (int32_t)bright.x, (int32_t)bright.y)[0] >
          pixel_in(before, (int32_t)bright.x, (int32_t)bright.y)[0] + 8);
    memcpy(before, shown, sizeof before);
    platform_api->test_lose_device();
    const cog_gfx_shader shader = gfx_api->shader_get("cog:shaders/lit");
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    CHECK(settle_shader(shader) && read_whole_target(shown));
    CHECK(has_same_pixels(shown, before, 1));
}

BODY(casting)

TEST_CHILD(casts_from_lamps) {
    test_register_builtins();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_casting);
}

TEST(a_lamps_shadow_reaches_a_things_foot_with_no_stripes_out_of_its_shade_and_as_far_as_its_map) {
    struct test_child child;
    SPAWN(casts_from_lamps, &child);
    check_child(&child);
}
