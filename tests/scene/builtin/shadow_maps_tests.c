// What a game sees of shadows' maps as it changes their settings (architecture.md, Scene, Shadows), in a child stepping
// an offscreen cog_test_run, by pixels: each setting changed while a sun's shadow and a lamp's are on the screen, both of
// them in every frame drawn from then on, among them those in which a browser still compiles the pipelines of a new
// bias; and the bytes of the maps, which go once no light has used them for a while and are back with one that does.

#include "cog.h"
#include "metrics.h"
#include "offscreen.h"
#include "run.h"
#include "test.h"

static cog_entity add_light(cog_vec3 position, cog_quat rotation, cog_light light) {
    const cog_transform transform = {position, rotation, {1, 1, 1}};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                       (const void *const[]){&transform, &light}, 2);
}

static void add_box(cog_vec3 position, cog_vec3 scale) {
    const cog_transform transform = {position, cog_quat_identity(), scale};
    const cog_mesh mesh = scene_api->mesh_get("cog:meshes/cube");
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component()},
                (const void *const[]){&transform, &mesh}, 2);
}

// The middle row of each frame drawn while changed is set, and what was changed last before it.
typedef struct seen_frame {
    const char *changed;
    cog_gfx_readback row;
} seen_frame;

static seen_frame seen[512];
static uint32_t seen_count;
static const char *changed;

static void render_seen(void *, cog_gfx_texture target) {
    render_scene(nullptr, target);
    if (!changed || seen_count == sizeof seen / sizeof *seen) return;
    const cog_gfx_texture_region row = {.y = target_height / 2, .size = {target_width, 1}};
    seen[seen_count++] = (seen_frame){changed, gfx_api->read_texture(target, &row)};
}

// Steps until the last change has nothing left to compile, and over the frame in which its pipelines are first drawn by.
static bool step_past_change(const char *name) {
    changed = name;
    return platform_api->test_step() && settle_answers() && platform_api->test_step() && platform_api->test_step();
}

// Changes the field given, and has each frame from then on seen.
#define CHANGE(field, ...)                                                                                             \
    do {                                                                                                               \
        settings.field = (typeof(settings.field))__VA_ARGS__;                                                          \
        scene_api->set_shadow_settings(&settings);                                                                     \
        CHECK(step_past_change(#field));                                                                               \
    } while (0)

static void cast(const cog_entity lights[3], bool is_casting) {
    for (int i = 0; i < 3; i++)
        ((cog_light *)ecs_api->entity_write(scene_world, lights[i], scene_api->light_component()))->cast_shadows =
            is_casting;
}

static double read_texture_bytes(void) {
    return find_metric("cog.gfx.texture_bytes").value;
}

static void changing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){.05f, .05f, .05f});
    // From 20 m above, 40 m by 12.
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.fov_y = .6f, .far_plane = 40});
    const cog_quat down = cog_quat_from_euler(-1.57079633f, 0, 0);
    *transform_of(scene_world, scene_camera) = (cog_transform){{0, 20, 0}, down, {1, 1, 1}};
    // A sun from the left, a lamp to the right of its box, and a smaller one aside, which has a map once two may.
    const cog_entity lights[] = {
        add_light((cog_vec3){}, cog_quat_from_euler(-.785398163f, -1.57079633f, 0),
                  (cog_light){.type = COG_LIGHT_DIRECTIONAL, .intensity = 1}),
        add_light((cog_vec3){12, 4, 0}, down,
                  (cog_light){.type = COG_LIGHT_SPOT, .intensity = 60, .range = 14, .inner_angle = .9f, .outer_angle = 1}),
        add_light((cog_vec3){-17, 2, 0}, down, (cog_light){.type = COG_LIGHT_SPOT, .range = 4, .outer_angle = .5f})};
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.most_spots = 1;
    scene_api->set_shadow_settings(&settings);
    // Ground no deeper than the row that is read needs, since a browser's software adapter draws it on the processor.
    add_box((cog_vec3){0, -1, 0}, (cog_vec3){60, 2, 2});
    add_box((cog_vec3){-10, 1, 0}, (cog_vec3){2, 2, 2});
    add_box((cog_vec3){9, .5f, 0}, (cog_vec3){1, 1, 1});
    CHECK(platform_api->test_step());
    int32_t places[2];
    for (int i = 0; i < 2; i++) {
        cog_vec2 pixel;
        CHECK(scene_api->camera_get_target_pixel(scene, scene_camera, (cog_vec3){i ? 7.9f : -8, 0, 0}, &pixel));
        places[i] = (int32_t)pixel.x;
    }
    static uint8_t lit[target_width * target_height * 4], dark[target_width * target_height * 4];
    const cog_gfx_shader shader = gfx_api->shader_get("cog:shaders/lit");
    CHECK(settle_shader(shader) && read_whole_target(lit));
    cast(lights, true);
    CHECK(platform_api->test_step() && settle_shader(shader) && read_whole_target(dark));
    int32_t most[2]; // what the red of each may be while it is in its light's shadow
    for (int i = 0; i < 2; i++) {
        const int32_t with = pixel_in(lit, places[i], target_height / 2)[0],
                      without = pixel_in(dark, places[i], target_height / 2)[0];
        CHECK(with > without + 20);
        most[i] = (with + without) / 2;
    }

    CHANGE(camera.cascades, 2);
    CHANGE(camera.distance, 300);
    CHANGE(camera.cascade_split, .5f);
    CHANGE(camera.cascade_ends[0], 19);
    CHANGE(camera.cascade_blend, .3f);
    CHANGE(camera.distance_fade, .2f);
    CHANGE(camera.caster_distance, 50);
    CHANGE(camera.suns, 2);
    CHANGE(sun_edge, {5, 1});
    CHANGE(spot_edge, {5, 1});
    CHANGE(sun_size, 1024);
    CHANGE(spot_size, 512);
    CHANGE(depth_bits, 16);
    CHANGE(most_spots, 4);
    CHANGE(spot_takeover, 2);
    CHANGE(spot_fade_time, .5f);
    CHANGE(spot_near, .02f);
    CHANGE(spot_widest_angle, 1.2f);
    CHANGE(normal_bias, 2);
    CHANGE(slope_bias, 2);
    CHANGE(constant_bias, 1);
    CHANGE(level_choice, COG_SCENE_LEVEL_SIMPLEST);
    CHANGE(smallest_size, 1);
    CHANGE(unused_time, .1f);
    CHANGE(always_redraw, true);
    cog_camera_shadows own = settings.camera;
    own.cascades = 3;
    own.cascade_ends[1] = 30;
    put(scene_world, scene_camera, scene_api->camera_shadows_component(), &own);
    CHECK(step_past_change("the camera's own"));
    const uint32_t both_count = seen_count;
    // The sun's alone, and the lamp's again at once.
    own.spot_lights = false;
    put(scene_world, scene_camera, scene_api->camera_shadows_component(), &own);
    CHECK(step_past_change("spot_lights"));
    const uint32_t without_count = seen_count;
    own.spot_lights = true;
    put(scene_world, scene_camera, scene_api->camera_shadows_component(), &own);
    CHECK(step_past_change("spot_lights again"));
    changed = nullptr;
    CHECK(seen_count < sizeof seen / sizeof *seen);
    for (uint32_t i = 0; i < seen_count; i++) {
        CHECK(probe_step_until_landed(&seen[i].row, __FILE__, __LINE__));
        const uint8_t *row = gfx_api->readback_get_data(seen[i].row).ptr;
        for (int place = 0; place < 2; place++) {
            const int32_t is = row[places[place] * 4];
            const bool is_in_shadow = place == 0 || i < both_count || i >= without_count;
            char message[128];
            snprintf(message, sizeof message, "frame %u, after %s: %s shadow is %d, not under %d", i, seen[i].changed,
                     place ? "the lamp's" : "the sun's", is, most[place]);
            CHECK(test_check(is < most[place] == is_in_shadow, __FILE__, __LINE__, message));
        }
        gfx_api->readback_close(seen[i].row);
    }

    // Three layers of the sun's and the lamps' two, of 16 bits, go as nobody casts for a tenth of a second.
    for (int i = 0; i < 8; i++) CHECK(platform_api->test_step());
    const double bytes = read_texture_bytes();
    cast(lights, false);
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(0, (float)(bytes - read_texture_bytes()), 0);
    for (int i = 0; i < 8; i++) CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(2 * (3 * 1024 * 1024 + 2 * 512 * 512), (float)(bytes - read_texture_bytes()), 0);
    cast(lights, true);
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(0, (float)(bytes - read_texture_bytes()), 0);
}

BODY(changing)

TEST_CHILD(changes_settings) {
    test_register_builtins();
    cog_shadows_register();
    cog_core_metrics_register();
    test_get_apis();
    platform_api->on_render(render_seen, nullptr);
    run_offscreen(body_changing);
}

TEST(no_frame_is_without_its_shadows_as_each_setting_changes_and_the_maps_go_once_nobody_casts) {
    struct test_child child;
    SPAWN(changes_settings, &child);
    check_child(&child);
}
