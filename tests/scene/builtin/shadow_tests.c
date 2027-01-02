// Shadows that the sun casts (architecture.md, Scene, Shadows), in children stepping an offscreen cog_test_run. On
// headless, by what the inspection hook and a subscriber of the test's own saw: when a map is drawn and bound, of which
// light, of what, at which level of detail, by the camera or as a game sets, and from how far before the picture, and
// that a cog_no_shadow takes its entity out of it and out of nothing else, and the shadows' smallest size what stands
// under it; and that a map has what can darken the picture and nothing else. By pixels, a picture with shadows against
// the same with the sun hidden and with a sun that casts none: no stripes under a low sun, a thing's shadow from its
// foot on, one from far outside the picture, a wall of one side, what is blended, a layer the camera leaves out, and
// what has a cog_no_shadow; and its edge, hard, by more samples and by as many read one by one, and from a map of 16
// bits; then the shadow of a thing that fades between two levels and of a card turned to the camera.
// Then the cascades: on headless which have a map and where they end, and by pixels a shadow that goes on from one into
// the next and fades with the last. Then several suns, in the same two ways: which cast, and into which layers. And two
// cameras: on headless each one's own shadows, in the maps of both, and that one which shows nothing that reads shadows
// has none, and by pixels side by side on one target. And an orthographic camera's one map: on headless how large it is
// by what the camera shows, and by pixels, from straight above and at an angle, that its shadows stand still as the
// camera moves.

#include "cog.h"
#include "offscreen.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static cog_entity add_sun(cog_quat rotation, cog_light light) {
    const cog_transform transform = {{}, rotation, {1, 1, 1}};
    light.type = COG_LIGHT_DIRECTIONAL;
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component(),
                                               scene_api->visibility_component()},
                       (const void *const[]){&transform, &light, &(cog_visibility){true, 1}}, 3);
}

static cog_entity add_mesh(const char *mesh_id, cog_vec3 position, cog_quat rotation, cog_vec3 scale,
                           cog_material material, uint32_t layers) {
    const cog_transform transform = {position, rotation, scale};
    const cog_mesh mesh = scene_api->mesh_get(mesh_id);
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                               scene_api->material_component(), scene_api->visibility_component()},
                       (const void *const[]){&transform, &mesh, &material, &(cog_visibility){true, layers}}, 4);
}

// Has the sun's shadow in count cascades, the first of two ending at end.
static void set_cascades(uint32_t count, float end) {
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.camera.cascades = count;
    settings.camera.cascade_ends[0] = end;
    scene_api->set_shadow_settings(&settings);
}

// ---- what is drawn, and when

static cog_mat4 told_projections[4];
static uint32_t told_count;

static void keep_projection(void *, void *data) {
    if (told_count < 4) told_projections[told_count++] = ((const cog_scene_draw_data *)data)->projection;
}

static void render_told(void *, cog_gfx_texture target) {
    told_count = 0;
    draw_scene(nullptr, target);
}

// The one that is drawn into a map of the last frame's two passes, NULL where it drew none.
static const scene_inspected_pass *get_map_pass(void) {
    const scene_inspected_pass *passes = passes_drawn(2);
    return passes && !strcmp(passes[0].name, "depth") && !passes[0].camera.index ? passes : nullptr;
}

// Checks that the last frame drew the camera's picture alone, and that it read the empty map.
static void check_no_map(void) {
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(8, pass->binding_count);
    CHECK_EQ_UINT(pass->bindings[6].texture.id, pass->bindings[5].texture.id);
}

// Checks that the last frame's map was drawn of a light that shines along direction.
static void check_map_along(cog_vec3 direction) {
    const scene_inspected_pass *map = get_map_pass();
    CHECK(map);
    CHECK_EQ_FLOAT(direction.x, -map->view.m[2], 1e-5f);
    CHECK_EQ_FLOAT(direction.y, -map->view.m[6], 1e-5f);
    CHECK_EQ_FLOAT(direction.z, -map->view.m[10], 1e-5f);
}

// How many of pass's instances are entity's.
static uint32_t count_instances(const scene_inspected_pass *pass, cog_entity entity) {
    uint32_t count = 0;
    for (uint32_t d = 0; d < pass->draw_count; d++)
        for (uint32_t i = 0; i < pass->draws[d].instance_count; i++)
            count += same_entity(pass->draws[d].entities[i], entity);
    return count;
}

static void drawing_maps(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    set_cascades(1, 0);
    scene_api->set_detail_fade(0);
    const cog_quat down = cog_quat_from_euler(-1.57079633f, 0, 0), across = cog_quat_from_euler(0, -1.57079633f, 0);
    const cog_entity dim = add_sun(down, (cog_light){.intensity = 2, .cast_shadows = true}),
                     bright = add_sun(across, (cog_light){.intensity = 1, .color = {.5f, 3, 1}, .layers = 6,
                                                          .cast_shadows = true});
    add_sun(down, (cog_light){.intensity = 9});
    add_mesh("cog:meshes/cube", (cog_vec3){0, 0, -10}, cog_quat_identity(), (cog_vec3){1, 1, 1}, (cog_material){}, 1);
    // The second time for the variants that the map asks for.
    for (int i = 0; i < 2; i++) CHECK(settle_id("cog:shaders/lit") && platform_api->test_step());
    cog_camera camera = {.fov_y = 1.57079632679489661923f, .far_plane = 50};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);

    // The brighter one shares no layer with the camera yet, and then lights it by one.
    CHECK(platform_api->test_step());
    check_map_along((cog_vec3){0, -1, 0});
    camera.layers = 3;
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    CHECK(platform_api->test_step());
    check_no_map(); // since nothing is on its layers
    // 10 large, 100 pixels a metre away, so 50 pixels at 20 m. It is on a layer of the light's.
    const cog_mesh_lods lods = scene_api->mesh_lods_create(
        core_api->new_resource_id(), (cog_mesh_lod[]){{scene_api->mesh_get("cog:meshes/sphere")},
                                                      {scene_api->mesh_get("cog:meshes/cube"), 120}}, 2);
    const cog_visibility on_second = {true, 2}, on_third = {true, 4};
    const cog_transform place = {{0, 0, -20}, cog_quat_identity(), {10, 10, 10}};
    const cog_entity listed =
        make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_lods_component(),
                                            scene_api->visibility_component()},
                    (const void *const[]){&place, &lods, &on_second}, 3);
    // Far before the map's own sphere, on a layer of the light's alone.
    const cog_entity far = add_mesh("cog:meshes/cube", (cog_vec3){-3000, 0, -20}, cog_quat_identity(),
                                    (cog_vec3){200, 200, 200}, (cog_material){}, on_third.layers);
    CHECK(platform_api->test_step() && step_until_variants_ready() && platform_api->test_step());
    check_map_along((cog_vec3){1, 0, 0});
    const scene_inspected_pass *map = get_map_pass(), *picture = map + 1;
    CHECK_EQ_UINT(6, map->layers);
    CHECK_EQ_UINT(scene_api->mesh_get("cog:meshes/cube").id, find_drawn_mesh(picture, listed));
    CHECK_EQ_UINT(find_drawn_mesh(picture, listed), find_drawn_mesh(map, listed));
    CHECK_EQ_UINT(0, find_drawn_mesh(picture, far));
    CHECK(find_drawn_mesh(map, far));
    CHECK(picture->bindings[5].texture.id != picture->bindings[6].texture.id);
    // The near plane is right before it, and a subscriber reads the projection that is drawn with.
    const float depth = cog_mat4_transform_point(cog_mat4_mul(map->projection, map->view), (cog_vec3){-3100, 0, -20}).z;
    CHECK(depth > 0 && depth < .01f);
    CHECK_EQ_UINT(2, told_count);
    CHECK(!memcmp(&told_projections[1], &map->projection, sizeof map->projection));

    // Of two alike the one of the lower index casts.
    *write_light(bright) = (cog_light){.intensity = 2, .cast_shadows = true};
    CHECK(dim.index < bright.index);
    add_mesh("cog:meshes/cube", (cog_vec3){0, 0, -10}, cog_quat_identity(), (cog_vec3){1, 1, 1}, (cog_material){}, 1);
    CHECK(platform_api->test_step());
    check_map_along((cog_vec3){0, -1, 0});

    // A scaled camera's far plane is as much farther, and so its map as much wider.
    const float width = 1 / get_map_pass()->projection.m[0];
    transform_of(scene_world, scene_camera)->scale = (cog_vec3){2, 2, 2};
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(2, 1 / get_map_pass()->projection.m[0] / width, .001f);
    transform_of(scene_world, scene_camera)->scale = (cog_vec3){1, 1, 1};

    // Two cameras: each one's map is drawn right before its picture.
    const cog_transform aside = {{0, 0, -5}, cog_quat_from_euler(0, .5f, 0), {1, 1, 1}};
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                (const void *const[]){&aside, &(cog_camera){.far_plane = 20, .order = 1}}, 2);
    CHECK(platform_api->test_step());
    const scene_inspected_pass *passes = passes_drawn(4);
    CHECK(passes);
    for (uint32_t i = 0; i < 4; i++) CHECK_EQ_STR(i % 2 ? "color" : "depth", passes[i].name);
    CHECK(passes[0].projection.m[0] < passes[2].projection.m[0]);

    // One that asks casts though 256 others were there before it.
    write_light(dim)->cast_shadows = write_light(bright)->cast_shadows = false;
    for (uint32_t i = 0; i < 256; i++) add_sun(down, (cog_light){});
    const cog_entity last = add_sun(across, (cog_light){.cast_shadows = true});
    CHECK(platform_api->test_step());
    // Before anything is drawn, so that a view drawn before its shadows has the same order.
    uint32_t light_count;
    CHECK(same_entity(scene_api->get_visible_lights(scene, scene_camera, &light_count)[0], last));
    passes = passes_drawn(4);
    CHECK(passes);
    CHECK_EQ_FLOAT(1, -passes[0].view.m[2], 1e-5f);
}

BODY(drawing_maps)

TEST_CHILD(draws_maps) {
    test_register_headless();
    cog_shadows_register();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_projection, nullptr);
    test_get_apis();
    platform_api->on_render(render_told, nullptr);
    run_offscreen(body_drawing_maps);
}

TEST(the_brightest_sun_of_a_cameras_layers_casts_by_a_map_of_its_own_layers_at_the_cameras_levels_from_however_far) {
    struct test_child child;
    SPAWN(draws_maps, &child);
    check_child(&child);
}

// ---- a map for each cascade

// What the last frame's picture read of the sun's, by cog:wgsl/shadows's CogShadows.
typedef struct read_shadows {
    struct {
        cog_mat4 from_world;
        float texel, padding[3];
    } maps[80];
    uint32_t lights[256];
    float cascade_ends[4];
    uint32_t cascade_count;
    float cascade_blend;
} read_shadows;

// Checks that the last frame drew count maps and then a picture that read cascades ending at ends, and returns what it
// read.
static const read_shadows *check_cascades(uint32_t map_count, uint32_t count, const float ends[4]) {
    const scene_inspected_pass *passes = passes_drawn(map_count + 1);
    if (!passes) return nullptr;
    const read_shadows *read = passes[map_count].bindings[4].data.ptr;
    if (!test_check(read->cascade_count == count, __FILE__, __LINE__, "as many cascades")) return nullptr;
    for (int i = 0; i < 4; i++)
        if (!test_check(fabsf(read->cascade_ends[i] - ends[i]) < .01f, __FILE__, __LINE__, "the cascades' ends"))
            return nullptr;
    return read;
}

static void drawing_cascades(void) {
    redraw_every_map();
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.camera.cascade_split = .5f;
    settings.camera.distance = 400;
    settings.camera.cascade_blend = .25f;
    scene_api->set_shadow_settings(&settings);
    cog_camera camera = {.fov_y = 1, .far_plane = 1000};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    add_sun(cog_quat_from_euler(-1.57079633f, 0, 0), (cog_light){.cast_shadows = true});
    // One where the third cascade goes over into the fourth, and one in the fourth alone, though the third's map covers
    // it.
    const cog_entity near = add_mesh("cog:meshes/cube", (cog_vec3){0, 0, -175}, cog_quat_identity(),
                                     (cog_vec3){40, 40, 40}, (cog_material){}, 1),
                     far = add_mesh("cog:meshes/cube", (cog_vec3){0, 0, -230}, cog_quat_identity(),
                                    (cog_vec3){10, 10, 10}, (cog_material){}, 1);
    // What the picture shows in the sun, however near its end.
    put(scene_world,
        add_mesh("cog:meshes/cube", (cog_vec3){0, 0, -30}, cog_quat_identity(), (cog_vec3){10, 10, 10},
                 (cog_material){}, 1),
        scene_api->no_shadow_component(), &(int){0});
    // The second time for the variants that the maps ask for.
    for (int i = 0; i < 2; i++)
        CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")) && platform_api->test_step());
    const read_shadows *read = check_cascades(2, 4, (const float[]){50, 100, 200, 400});
    CHECK(read);
    CHECK_EQ_FLOAT(.25f, read->cascade_blend, 0);
    for (int i = 0; i < 2; i++) CHECK(!memcmp(&read->maps[i].from_world, &(cog_mat4){}, sizeof(cog_mat4)));
    CHECK_EQ_FLOAT(2, read->maps[3].texel / read->maps[2].texel, .01f);
    const scene_inspected_pass *passes = passes_drawn(3);
    CHECK(find_drawn_mesh(&passes[0], near) && find_drawn_mesh(&passes[1], near));
    CHECK(!find_drawn_mesh(&passes[0], far) && find_drawn_mesh(&passes[1], far));

    // A scaled camera's view has units of its own.
    transform_of(scene_world, scene_camera)->scale = (cog_vec3){.5f, .5f, .5f};
    CHECK(platform_api->test_step());
    CHECK(check_cascades(2, 4, (const float[]){100, 200, 400, 800}));
    transform_of(scene_world, scene_camera)->scale = (cog_vec3){1, 1, 1};

    // Two that end where they are given to, and the far plane nearer than both.
    settings.camera.cascades = 2;
    settings.camera.cascade_ends[0] = 170;
    scene_api->set_shadow_settings(&settings);
    CHECK(platform_api->test_step());
    CHECK(check_cascades(2, 2, (const float[]){170, 400, 400, 400}));
    camera.far_plane = 160;
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    CHECK(platform_api->test_step());
    CHECK(check_cascades(1, 1, (const float[]){160, 160, 160, 160}));

    // Back to all four, each with a layer.
    camera.far_plane = 1000;
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    settings.camera.cascades = 4;
    settings.camera.cascade_ends[0] = 0;
    scene_api->set_shadow_settings(&settings);
    CHECK(platform_api->test_step());
    CHECK(check_cascades(2, 4, (const float[]){50, 100, 200, 400}));
    CHECK_EQ_UINT(4, gfx_api->texture_get_layers(passes_drawn(3)[2].bindings[5].texture));

    settings.camera.cascades = 0;
    scene_api->set_shadow_settings(&settings);
    CHECK(platform_api->test_step());
    check_no_map();
}

BODY(drawing_cascades)

TEST_CHILD(draws_cascades) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_drawing_cascades);
}

TEST(each_cascade_in_which_something_casts_has_a_map_and_the_picture_reads_where_they_end) {
    struct test_child child;
    SPAWN(draws_cascades, &child);
    check_child(&child);
}

// ---- several suns

static void set_suns(uint32_t count, uint32_t cascades) {
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.camera.suns = count;
    settings.camera.cascades = cascades;
    scene_api->set_shadow_settings(&settings);
}

// Checks that the last frame drew count maps and then a picture, for which each of the four suns reads its maps from
// the layer at its place in layers on, 0 for the first, or has none for -1, and returns its passes.
static const scene_inspected_pass *check_suns(uint32_t count, const cog_entity suns[4], const int32_t layers[4]) {
    const scene_inspected_pass *passes = passes_drawn(count + 1);
    if (!passes) return nullptr;
    const read_shadows *read = passes[count].bindings[4].data.ptr;
    uint32_t light_count;
    const cog_entity *lights = scene_api->get_visible_lights(scene, scene_camera, &light_count);
    for (int s = 0; s < 4; s++) {
        uint32_t place = 0;
        while (place < light_count && !same_entity(lights[place], suns[s])) place++;
        const bool is_right = place < light_count && (int32_t)(read->lights[place] & 0xffff) - 1 == layers[s];
        if (!test_check(is_right, __FILE__, __LINE__, "a sun's maps")) return nullptr;
    }
    return passes;
}

static void drawing_suns(void) {
    redraw_every_map();
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    set_suns(2, 2);
    cog_camera camera = {.fov_y = 1, .far_plane = 1000};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    const cog_quat down = cog_quat_from_euler(-1.57079633f, 0, 0), across = cog_quat_from_euler(0, -1.57079633f, 0);
    const cog_entity suns[] = {add_sun(down, (cog_light){.intensity = 1, .cast_shadows = true}),
                               add_sun(down, (cog_light){.intensity = 2, .cast_shadows = true}),
                               add_sun(across, (cog_light){.intensity = 3, .cast_shadows = true}),
                               add_sun(down, (cog_light){.intensity = 4, .layers = 2, .cast_shadows = true})};
    add_sun(down, (cog_light){.intensity = 9});
    // In each cascade's map, of each sun.
    add_mesh("cog:meshes/cube", (cog_vec3){0, -3, -260}, cog_quat_identity(), (cog_vec3){4, 4, 515},
             (cog_material){}, 1);
    // The second time for the variants that the maps ask for.
    for (int i = 0; i < 2; i++)
        CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")) && platform_api->test_step());
    const scene_inspected_pass *passes = check_suns(4, suns, (const int32_t[]){-1, 2, 0, -1});
    CHECK(passes);
    CHECK_EQ_FLOAT(1, -passes[0].view.m[2], 1e-5f);
    CHECK_EQ_FLOAT(-1, -passes[2].view.m[6], 1e-5f);
    CHECK_EQ_UINT(4, gfx_api->texture_get_layers(passes[4].bindings[5].texture));

    // The first becomes as bright as the third, and goes before it by its lower index, though it is collected later,
    // being of other components.
    put(scene_world, suns[0], scene_api->no_shadow_component(), &(int){0});
    write_light(suns[0])->intensity = 3;
    CHECK(platform_api->test_step());
    CHECK(check_suns(4, suns, (const int32_t[]){0, -1, 2, -1}));

    // One that shares a layer with the camera is among the brightest, and yet has no layers where it lights nothing
    // that is shown.
    camera.layers = 3;
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    CHECK(platform_api->test_step());
    CHECK(check_suns(2, suns, (const int32_t[]){0, -1, -1, -1}));

    // All there may be, and then fewer that ask than may cast, and none.
    write_light(suns[3])->layers = 1;
    set_suns(4, 4);
    CHECK(platform_api->test_step());
    passes = check_suns(16, suns, (const int32_t[]){4, 12, 8, 0});
    CHECK(passes);
    CHECK_EQ_UINT(16, gfx_api->texture_get_layers(passes[16].bindings[5].texture));
    write_light(suns[3])->cast_shadows = write_light(suns[2])->cast_shadows = false;
    CHECK(platform_api->test_step());
    CHECK(check_suns(8, suns, (const int32_t[]){0, 4, -1, -1}));
    set_suns(0, 4);
    CHECK(platform_api->test_step());
    check_no_map();
}

BODY(drawing_suns)

TEST_CHILD(draws_suns) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_drawing_suns);
}

TEST(as_many_suns_as_are_set_cast_the_brightest_first_each_into_layers_of_its_own) {
    struct test_child child;
    SPAWN(draws_suns, &child);
    check_child(&child);
}

// ---- what can darken the picture, and nothing else

static cog_vec4 told_planes[2][16]; // the picture's, then the map's, once told_view_count is 0
static uint32_t told_plane_counts[2], told_view_count;

static void keep_planes(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    CHECK(draw->plane_count <= 16);
    if (told_view_count == 2) return;
    memcpy(told_planes[told_view_count], draw->planes, draw->plane_count * sizeof *draw->planes);
    told_plane_counts[told_view_count++] = draw->plane_count;
}

static bool is_within_told(int view, cog_vec3 place) {
    for (uint32_t i = 0; i < told_plane_counts[view]; i++) {
        const cog_vec4 plane = told_planes[view][i];
        if (plane.x * place.x + plane.y * place.y + plane.z * place.z + plane.w < 0) return false;
    }
    return true;
}

static void sweeping(void) {
    redraw_every_map();
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    set_cascades(1, 0);
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.fov_y = 1, .far_plane = 100});
    // It shines toward +x, 10 degrees down, so 2 km off its light is 353 m above where it meets the picture.
    add_sun(cog_quat_from_euler(-cog_deg_to_rad(10), -1.57079633f, 0), (cog_light){.cast_shadows = true});
    const cog_quat unturned = cog_quat_identity();
    const cog_vec3 above = {-2000, 353, -50}, below = {0, -15, -5};
    const cog_entity tower = add_mesh("cog:meshes/cube", (cog_vec3){above.x, 0, above.z}, unturned,
                                      (cog_vec3){2, 800, 2}, (cog_material){}, 1),
                     low = add_mesh("cog:meshes/cube", below, unturned, (cog_vec3){2, 2, 2}, (cog_material){}, 1);
    // What the picture shows, or it has no map.
    put(scene_world,
        add_mesh("cog:meshes/cube", (cog_vec3){0, 0, -50}, unturned, (cog_vec3){2, 2, 2}, (cog_material){}, 1),
        scene_api->no_shadow_component(), &(int){0});
    for (int i = 0; i < 2; i++)
        CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")) && platform_api->test_step());
    told_view_count = 0;
    CHECK(platform_api->test_step());
    const scene_inspected_pass *map = get_map_pass();
    CHECK(map);
    CHECK(find_drawn_mesh(map, tower));
    CHECK(!find_drawn_mesh(map, low));
    CHECK_EQ_UINT(2, told_view_count);
    CHECK_EQ_UINT(6, told_plane_counts[0]);
    CHECK(is_within_told(0, (cog_vec3){0, 0, -50}) && !is_within_told(0, above));
    CHECK(is_within_told(1, above) && !is_within_told(1, below));

    // By texels of some 4 m the picture is read from as far as 20 m beside it.
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.sun_size = 64;
    scene_api->set_shadow_settings(&settings);
    told_view_count = 0;
    CHECK(platform_api->test_step());
    map = get_map_pass();
    CHECK(map && find_drawn_mesh(map, low));

    // A camera scaled to the side shows as much more there.
    settings.sun_size = 2048;
    scene_api->set_shadow_settings(&settings);
    const cog_entity beside = add_mesh("cog:meshes/cube", (cog_vec3){110, 0, -50}, unturned, (cog_vec3){2, 2, 2},
                                       (cog_material){}, 1);
    for (int wide = 0; wide < 2; wide++) {
        if (wide) transform_of(scene_world, scene_camera)->scale.x = 3;
        CHECK(platform_api->test_step());
        map = get_map_pass();
        CHECK(map && !find_drawn_mesh(map, beside) == !wide);
        CHECK(!find_drawn_mesh(map + 1, beside) == !wide);
    }
}

BODY(sweeping)

TEST_CHILD(sweeps) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_planes, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_sweeping);
}

TEST(a_map_has_what_can_darken_the_picture_from_however_far_and_a_subscriber_the_planes_it_is_culled_by) {
    struct test_child child;
    SPAWN(sweeps, &child);
    check_child(&child);
}

// ---- what casts none

static cog_entity unmeshed; // which the subscriber has drawn as a sphere, in every view that tells of it
static bool is_told_in_map;
static cog_gfx_texture own_depth;

static void draw_unmeshed(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    const bool is_map = fabsf(draw->view.m[0]) < .5f; // the sun's view looks along x, the others along z
    for (uint32_t i = 0; i < draw->entity_count; i++) {
        if (!same_entity(draw->entities[i], unmeshed)) continue;
        is_told_in_map |= is_map;
        CHECK(scene_api->drawing_add(
            draw->scene,
            &(cog_scene_drawing){.entity = i, .mesh = scene_api->mesh_get("cog:meshes/sphere"), .count = 1}));
    }
}

// The scene, then a pass named "depth" of the game's own, which shows all before the camera.
static void render_with_own_depth(void *, cog_gfx_texture target) {
    draw_scene(nullptr, target);
    scene_api->draw(scene, &(cog_scene_pass){.name = "depth",
                                             .view = cog_mat4_identity(),
                                             .projection = cog_mat4_ortho(-30, 30, -30, 30, 0, 50),
                                             .targets.depth = {.texture = own_depth, .clear = {1}}});
}

static void leaving_out(void) {
    redraw_every_map();
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    set_cascades(1, 0);
    own_depth = gfx_api->texture_create(core_api->new_resource_id(),
                                        &(cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D,
                                                                .format = COG_GFX_FORMAT_DEPTH32F,
                                                                .size = {64, 64},
                                                                .render_target = true});
    put(scene_world, scene_camera, scene_api->camera_component(),
        &(cog_camera){.fov_y = 1.57079632679489661923f, .far_plane = 50});
    add_sun(cog_quat_from_euler(0, -1.57079633f, 0), (cog_light){.cast_shadows = true});
    const cog_component no_shadow = scene_api->no_shadow_component(), transform = scene_api->transform_component(),
                        node = scene_api->node_component(), mesh = scene_api->mesh_component();
    const cog_mesh cube = scene_api->mesh_get("cog:meshes/cube");
    const cog_vec3 whole = {1, 1, 1};
    // Nearer to the sun than what casts, and with a child that casts, which moves it back.
    const cog_entity parent = make_entity(
        (const cog_component[]){transform, node, mesh, no_shadow},
        (const void *const[]){&(cog_transform){{-20, 0, -25}, cog_quat_identity(), whole}, &(cog_node){}, &cube,
                              nullptr}, 4);
    const cog_entity child = make_entity(
        (const cog_component[]){transform, node, mesh},
        (const void *const[]){&(cog_transform){{20, 0, 0}, cog_quat_identity(), whole}, &(cog_node){.parent = parent},
                              &cube}, 3);
    unmeshed = make_entity(
        (const cog_component[]){transform, scene_api->local_bounds_component(), no_shadow},
        (const void *const[]){&(cog_transform){{-10, 0, -25}, cog_quat_identity(), whole},
                              &(cog_local_bounds){{{-1, -1, -1}, {1, 1, 1}}}, nullptr}, 3);
    // 100 pixels a metre away, so of 115 pixels at 15 m, the nearest of it: it fades from the sphere into the cube.
    const cog_mesh sphere = scene_api->mesh_get("cog:meshes/sphere");
    const cog_mesh_lods lods =
        scene_api->mesh_lods_create(core_api->new_resource_id(), (cog_mesh_lod[]){{sphere}, {cube, 120}}, 2);
    const cog_entity fading = make_entity(
        (const cog_component[]){transform, scene_api->mesh_lods_component(), no_shadow},
        (const void *const[]){&(cog_transform){{0, 0, -20}, cog_quat_identity(), {10, 10, 10}}, &lods, nullptr}, 3);
    // The second time for the variants that the map and the fade ask for.
    for (int i = 0; i < 2; i++)
        CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")) && platform_api->test_step());
    const scene_inspected_pass *passes = passes_drawn(3);
    CHECK(passes);
    CHECK_EQ_STR("depth", passes[0].name);
    CHECK(!is_told_in_map);
    CHECK_EQ_UINT(1, passes[0].draw_count);
    CHECK_EQ_UINT(1, passes[0].draws[0].instance_count);
    CHECK_EQ_UINT(cube.id, find_drawn_mesh(&passes[0], child));
    // The near plane is right before the child.
    const float depth = cog_mat4_transform_point(cog_mat4_mul(passes[0].projection, passes[0].view),
                                                 (cog_vec3){-.5f, 0, -25}).z;
    CHECK(depth > 0 && depth < .01f);
    for (int i = 1; i < 3; i++) {
        CHECK(find_drawn_mesh(&passes[i], child) && find_drawn_mesh(&passes[i], parent));
        CHECK_EQ_UINT(sphere.id, find_drawn_mesh(&passes[i], unmeshed));
        CHECK(find_drawn_mesh(&passes[i], fading));
    }
    CHECK_EQ_UINT(2, count_instances(&passes[1], fading));

    destroy_entity(scene_world, child);
    CHECK(platform_api->test_step());
    CHECK(passes_drawn(2)); // no map, with nothing that casts
}

BODY(leaving_out)

TEST_CHILD(leaves_out_of_maps) {
    test_register_headless();
    cog_shadows_register();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, draw_unmeshed, nullptr);
    test_get_apis();
    platform_api->on_render(render_with_own_depth, nullptr);
    run_offscreen(body_leaving_out);
}

TEST(what_has_a_cog_no_shadow_is_in_no_map_nor_told_to_a_subscriber_but_in_every_other_pass_and_its_children_cast) {
    struct test_child child;
    SPAWN(leaves_out_of_maps, &child);
    check_child(&child);
}

// ---- by which level, and how small

// One of a side, with its middle far before the camera, under which a metre is 100 pixels large at a metre.
static cog_entity add_before_camera(float side, float far, cog_component shape_component, const void *shape) {
    const cog_transform place = {{0, 0, -far}, cog_quat_identity(), {side, side, side}};
    return make_entity((const cog_component[]){scene_api->transform_component(), shape_component},
                       (const void *const[]){&place, shape}, 2);
}

static const scene_inspected_pass *step_with_casters(cog_scene_level_choice choice, float smallest_size) {
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.level_choice = choice;
    settings.smallest_size = smallest_size;
    scene_api->set_shadow_settings(&settings);
    return platform_api->test_step() ? get_map_pass() : nullptr;
}

static void choosing_casters(void) {
    redraw_every_map();
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    set_cascades(1, 0);
    put(scene_world, scene_camera, scene_api->camera_component(),
        &(cog_camera){.fov_y = 1.57079632679489661923f, .far_plane = 50});
    add_sun(cog_quat_from_euler(0, -1.57079633f, 0), (cog_light){.cast_shadows = true});
    const cog_component mesh = scene_api->mesh_component(), listed = scene_api->mesh_lods_component();
    const cog_mesh cube = scene_api->mesh_get("cog:meshes/cube"), sphere = scene_api->mesh_get("cog:meshes/sphere");
    const cog_mesh_lods lods =
        scene_api->mesh_lods_create(core_api->new_resource_id(), (cog_mesh_lod[]){{sphere}, {cube, 120}}, 2);
    // Of 346 pixels; of 115, which fades; of 49 by the box it is culled by, though its mesh is a tenth of that; of 35,
    // which is drawn however small; and of half a pixel, which is not drawn.
    const cog_entity near = add_before_camera(10, 10, listed, &lods), fading = add_before_camera(1, 2, listed, &lods),
                     boxed = add_before_camera(.1f, 4, mesh, &cube), small = add_before_camera(1, 5.5f, mesh, &cube),
                     unseen = add_before_camera(.01f, 3, mesh, &cube);
    put(scene_world, boxed, scene_api->local_bounds_component(), &(cog_local_bounds){{{-5, -5, -5}, {5, 5, 5}}});
    put(scene_world, small, scene_api->smallest_size_component(), &(cog_smallest_size){0});
    // One with no mesh, as land is, has no size to go by.
    const cog_local_bounds bounds = {{{-1, -1, -1}, {1, 1, 1}}};
    unmeshed = add_before_camera(.1f, 4, scene_api->local_bounds_component(), &bounds);
    // The second time for the variants that the map and the fade ask for.
    for (int i = 0; i < 2; i++)
        CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")) && platform_api->test_step());

    const scene_inspected_pass *map = step_with_casters(COG_SCENE_LEVEL_FADING, 0);
    CHECK(map);
    CHECK_EQ_UINT(2, count_instances(&map[0], fading));
    CHECK_EQ_UINT(sphere.id, find_drawn_mesh(&map[0], near));
    CHECK(count_instances(&map[0], boxed) && count_instances(&map[0], small));
    CHECK(!count_instances(&map[0], unseen) && !count_instances(&map[1], unseen));
    map = step_with_casters(COG_SCENE_LEVEL_SWITCHING, 0);
    CHECK(map);
    CHECK_EQ_UINT(1, count_instances(&map[0], fading));
    CHECK_EQ_UINT(cube.id, find_drawn_mesh(&map[0], fading));
    CHECK_EQ_UINT(sphere.id, find_drawn_mesh(&map[0], near));
    map = step_with_casters(COG_SCENE_LEVEL_SIMPLEST, 40);
    CHECK(map);
    CHECK_EQ_UINT(cube.id, find_drawn_mesh(&map[0], near));
    CHECK_EQ_UINT(1, count_instances(&map[0], fading));
    CHECK(count_instances(&map[0], boxed) && !count_instances(&map[0], small) && !count_instances(&map[0], unseen));
    map = step_with_casters(COG_SCENE_LEVEL_FADING, 120);
    CHECK(map);
    CHECK(count_instances(&map[0], near) && !count_instances(&map[0], fading) && !count_instances(&map[0], boxed));
    CHECK(count_instances(&map[0], unmeshed));
    // The picture has them all, as it did.
    CHECK_EQ_UINT(2, count_instances(&map[1], fading));
    CHECK_EQ_UINT(sphere.id, find_drawn_mesh(&map[1], near));
    CHECK(count_instances(&map[1], boxed) && count_instances(&map[1], small));
}

BODY(choosing_casters)

TEST_CHILD(chooses_casters) {
    test_register_headless();
    cog_shadows_register();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, draw_unmeshed, nullptr);
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_choosing_casters);
}

TEST(a_map_has_the_cameras_levels_or_one_alone_or_the_simplest_and_nothing_under_the_shadows_smallest_size) {
    struct test_child child;
    SPAWN(chooses_casters, &child);
    check_child(&child);
}

// ---- by pixels

typedef uint8_t picture[target_width * target_height * 4];

static picture shown, hidden, uncast; // with shadows, with the sun that casts hidden, and with its casting none

static cog_entity low_sun;

static bool settle_lit(void) {
    return settle_shader(gfx_api->shader_get("cog:shaders/lit"));
}

// Reads the picture in all three.
static bool read_pictures(void) {
    write_light(low_sun)->cast_shadows = false;
    if (!settle_lit() || !read_whole_target(uncast)) return false;
    cog_visibility *visibility = ecs_api->entity_write(scene_world, low_sun, scene_api->visibility_component());
    visibility->visible = false;
    if (!read_whole_target(hidden)) return false;
    visibility = ecs_api->entity_write(scene_world, low_sun, scene_api->visibility_component());
    visibility->visible = true;
    write_light(low_sun)->cast_shadows = true;
    return platform_api->test_step() && settle_lit() && read_whole_target(shown);
}

static void turn_sun(float degrees_up) {
    // It shines toward +x.
    transform_of(scene_world, low_sun)->rotation =
        cog_quat_from_euler(-cog_deg_to_rad(degrees_up), -1.57079633f, 0);
}

static cog_material make_lit(cog_gfx_blend blend) {
    return scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/lit"), .cull = COG_GFX_CULL_BACK, .blend = blend,
                             .vars = (cog_material_var[]){{"roughness", (float[]){1}, 1},
                                                          {"base_color", (float[]){1, 1, 1, .5f}, 4}},
                             .var_count = 2});
}

// Checks that the place at position in camera's part of the picture is in a sun's shadow, and so as it is in dark, the
// picture without that sun, or lit, as with one that casts none.
static void check_shadow_by(cog_entity camera, const picture dark, cog_vec3 position, bool is_shadowed) {
    cog_vec2 pixel;
    CHECK(scene_api->camera_get_target_pixel(scene, camera, position, &pixel));
    const int32_t x = (int32_t)pixel.x, y = (int32_t)pixel.y;
    const uint8_t *without = pixel_in(dark, x, y), *with = pixel_in(uncast, x, y), *is = pixel_in(shown, x, y);
    CHECK(with[0] > without[0] + 20);
    char message[96];
    snprintf(message, sizeof message, "at %g, %g, %g: %u, where it is %u in shadow and %u lit", (double)position.x,
             (double)position.y, (double)position.z, is[0], without[0], with[0]);
    CHECK(test_check(probe_near(is, is_shadowed ? without : with, 2), __FILE__, __LINE__, message));
}

static void check_shadow(cog_vec3 position, bool is_shadowed) {
    check_shadow_by(scene_camera, hidden, position, is_shadowed);
}

// Checks that from one place in shadow to another to the right of it that is lit, the light comes back evenly, by
// steps of at most step, of some 70, over at least least and at most most pixels.
static void check_edge(cog_vec3 from, cog_vec3 to, int32_t step, int32_t least, int32_t most) {
    cog_vec2 start, end;
    CHECK(scene_api->camera_get_target_pixel(scene, scene_camera, from, &start) &&
          scene_api->camera_get_target_pixel(scene, scene_camera, to, &end));
    const int32_t y = (int32_t)start.y;
    int32_t between = 0;
    for (int32_t x = (int32_t)start.x; x < (int32_t)end.x; x++) {
        const int32_t is = pixel_in(shown, x, y)[0], next = pixel_in(shown, x + 1, y)[0];
        CHECK(next >= is && next <= is + step);
        between += next > is;
    }
    char message[64];
    snprintf(message, sizeof message, "an edge %d pixels wide, not %d to %d", between, least, most);
    CHECK(test_check(between >= least && between <= most, __FILE__, __LINE__, message));
}

// Reads the picture with the sun's edge of samples a side, spacing texels apart.
static bool read_with_edge(uint32_t samples, float spacing) {
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.sun_edge = (cog_shadow_edge){samples, spacing};
    scene_api->set_shadow_settings(&settings);
    return read_whole_target(shown);
}

static void casting(void) {
    redraw_every_map();
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){.05f, .05f, .05f});
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.fov_y = .35f, .far_plane = 40});
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{0, 6, 8}, cog_quat_from_euler(-.35f, 0, 0), {1, 1, 1}};
    // Another that asks, and being the dimmer lights without a shadow.
    add_sun(cog_quat_from_euler(-1.3f, 0, 0), (cog_light){.intensity = .3f, .cast_shadows = true, .layers = 7});
    low_sun = add_sun(cog_quat_identity(), (cog_light){.intensity = 3, .layers = 3});
    const cog_quat unturned = cog_quat_identity();
    const cog_material solid = make_lit(COG_GFX_BLEND_NONE), blended = make_lit(COG_GFX_BLEND_ALPHA);
    add_mesh("cog:meshes/cube", (cog_vec3){0, -1, 0}, unturned, (cog_vec3){400, 2, 400}, solid, 1);

    // Ground alone, which casts too: no pixel of it is darker.
    turn_sun(8);
    CHECK(read_pictures());
    CHECK(has_same_pixels(shown, uncast, 1));
    // Nor by a map of 16 bits over 1500 m, for a thing whose shadow crosses the view above the ground.
    const cog_entity crossing =
        add_mesh("cog:meshes/cube", (cog_vec3){-1500, 215.3f, 3.3f}, unturned, (cog_vec3){1, 1, 1}, solid, 1);
    put(scene_world, crossing, scene_api->smallest_size_component(), &(cog_smallest_size){0});
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.depth_bits = 16;
    scene_api->set_shadow_settings(&settings);
    scene_inspect(true);
    CHECK(platform_api->test_step() && settle_lit() && read_whole_target(shown));
    CHECK(has_same_pixels(shown, uncast, 1));
    uint32_t pass_count;
    bool is_in_map = false;
    const scene_inspected_pass *passes = scene_inspection(&pass_count);
    for (uint32_t i = 0; i < pass_count; i++)
        is_in_map |= !strcmp(passes[i].name, "depth") && find_drawn_mesh(&passes[i], crossing);
    CHECK(is_in_map);
    scene_inspect(false);
    settings.depth_bits = 32;
    scene_api->set_shadow_settings(&settings);

    // By 20 degrees a shadow is 2.75 times as long as its thing is high.
    turn_sun(20);
    const cog_quat toward_x = cog_quat_from_euler(0, 1.57079633f, 0), up = cog_quat_from_euler(-1.57079633f, 0, 0);
    const cog_vec3 two = {2, 2, 2};
    add_mesh("cog:meshes/cube", (cog_vec3){-2, 1, -6}, unturned, two, solid, 1);
    add_mesh("cog:meshes/quad", (cog_vec3){1, .1f, -6}, up, (cog_vec3){1, 1, 1}, blended, 1);
    // One whose back the sun shines on.
    add_mesh("cog:meshes/quad", (cog_vec3){-3, 1, -10}, toward_x, two, solid, 1);
    // One that the light shows and the camera does not.
    add_mesh("cog:meshes/cube", (cog_vec3){-3, 1, -14}, unturned, two, solid, 2);
    add_mesh("cog:meshes/cube", (cog_vec3){-3, 1, -18}, unturned, two, blended, 1);
    // One that casts none, and one that lies in a shadow.
    const cog_component no_shadow = scene_api->no_shadow_component();
    put(scene_world, add_mesh("cog:meshes/cube", (cog_vec3){3, 1, -18}, unturned, two, solid, 1), no_shadow, &(int){0});
    put(scene_world, add_mesh("cog:meshes/quad", (cog_vec3){1, .1f, -14}, up, (cog_vec3){1, 1, 1}, solid, 1), no_shadow,
        &(int){0});
    // One 1500 m to the left of the picture, whose top's shadow would reach 1500 m past it.
    add_mesh("cog:meshes/cube", (cog_vec3){-1500, 550, -22.5f}, unturned, (cog_vec3){2, 1100, 2}, solid, 1);
    CHECK(read_pictures());
    check_shadow((cog_vec3){-.9f, 0, -6}, true); // at its foot
    check_shadow((cog_vec3){4.2f, 0, -6}, true);
    check_shadow((cog_vec3){4.8f, 0, -6}, false);
    check_shadow((cog_vec3){-4, 0, -6}, false);
    check_shadow((cog_vec3){2, 0, -7.3f}, false);
    check_shadow((cog_vec3){1, .1f, -6}, true); // what is blended, and what shows through it
    check_shadow((cog_vec3){-.5f, 0, -10}, true);
    check_shadow((cog_vec3){1, 0, -10}, true);
    check_shadow((cog_vec3){0, 0, -14}, true);
    check_shadow((cog_vec3){1, .1f, -14}, true);
    check_shadow((cog_vec3){0, 0, -18}, false);
    check_shadow((cog_vec3){4.8f, 0, -18}, false);
    check_shadow((cog_vec3){-5, 0, -22.5f}, true);
    check_shadow((cog_vec3){5, 0, -22.5f}, true);

    // Across the map's rows, and with the sun behind the camera and the large texels of one map for all, across its
    // columns.
    const cog_vec3 shadowed = {3.8f, 0, -6}, lit = {5.2f, 0, -6};
    check_edge(shadowed, lit, 16, 6, 12);

    // By other samples than the 3 by 3 that are gathered: as good as those, more of them, and one.
    static picture before;
    memcpy(before, shown, sizeof before);
    CHECK(read_with_edge(3, 1.0001f));
    CHECK(has_same_pixels(shown, before, 2));
    CHECK(read_with_edge(5, 1.5f));
    check_edge(shadowed, lit, 12, 16, 30);
    CHECK(read_with_edge(1, 1));
    check_edge(shadowed, lit, 99, 1, 4);

    // In 16 bits, and back.
    settings.sun_edge = (cog_shadow_edge){3, 1};
    settings.depth_bits = 16;
    scene_api->set_shadow_settings(&settings);
    CHECK(platform_api->test_step() && settle_lit() && read_whole_target(shown));
    // By their coarser steps, here of 2 cm, a texel or two at an edge may fall on its other side, each a ninth of the
    // sun's 76.
    CHECK(has_same_pixels(shown, before, 18));
    settings.depth_bits = 32;
    scene_api->set_shadow_settings(&settings);

    // They are back after a device loss.
    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(gfx_api->shader_get("cog:shaders/lit")) == COG_RESOURCE_READY)
        CHECK(platform_api->test_step());
    CHECK(settle_lit() && read_whole_target(shown));
    CHECK(has_same_pixels(shown, before, 1));

    transform_of(scene_world, low_sun)->rotation = cog_quat_from_euler(-.35f, 0, 0);
    set_cascades(1, 0);
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.fov_y = .35f, .far_plane = 200});
    CHECK(read_whole_target(shown));
    check_edge((cog_vec3){-2.5f, 0, -16}, (cog_vec3){-1.5f, 0, -16}, 16, 6, 99);
}

BODY(casting)

TEST_CHILD(casts) {
    test_register_builtins();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_casting);
}

TEST(the_suns_shadow_reaches_a_things_foot_with_no_stripes_from_outside_the_picture_and_through_no_wall) {
    struct test_child child;
    SPAWN(casts, &child);
    check_child(&child);
}

// A cube 1 wide and long, and height high from half of 1 below its middle up, its normals upright.
static cog_mesh make_box(float height) {
    static const uint32_t indices[] = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4,
                                       2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
    struct {
        cog_vec3 position, normal;
    } vertices[8];
    for (int i = 0; i < 8; i++)
        vertices[i] = (typeof(vertices[0])){
            {i & 1 ? .5f : -.5f, i & 2 ? height - .5f : -.5f, i & 4 ? .5f : -.5f}, {0, 1, 0}};
    return scene_api->mesh_create(core_api->new_resource_id(),
                                  (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3}},
                                  COG_BYTES(vertices), COG_BYTES(indices));
}

// Checks that on the ground from least to most, a row of the picture after another, the sun's light is half there: as
// bright on average as half of it in a target that holds sRGB, and nowhere all dark or all lit.
static void check_half_shadowed(cog_vec3 least, cog_vec3 most) {
    float sum = 0;
    uint32_t count = 0;
    for (float z = least.z; z < most.z; z += .1f)
        for (float x = least.x; x < most.x; x += .02f) {
            cog_vec2 pixel;
            CHECK(scene_api->camera_get_target_pixel(scene, scene_camera, (cog_vec3){x, 0, z}, &pixel));
            const int32_t right = (int32_t)pixel.x, down = (int32_t)pixel.y, is = pixel_in(shown, right, down)[0];
            CHECK(is > pixel_in(hidden, right, down)[0] + 10 && is < pixel_in(uncast, right, down)[0] - 10);
            sum += (float)is;
            count++;
        }
    CHECK_EQ_FLOAT(127.5f, sum / (float)count, 6);
}

static cog_material make_card_material(const char *feature) {
    return scene_api->material_create(core_api->new_resource_id(),
                                      &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/lit"),
                                                           .features = &feature,
                                                           .feature_count = feature ? 1 : 0});
}

static void fitting(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){.05f, .05f, .05f});
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.fov_y = .35f, .far_plane = 40});
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{0, 6, 8}, cog_quat_from_euler(-.35f, 0, 0), {1, 1, 1}};
    low_sun = add_sun(cog_quat_identity(), (cog_light){.intensity = 3, .layers = 3});
    turn_sun(20);
    const cog_material solid = make_lit(COG_GFX_BLEND_NONE);
    const cog_quat unturned = cog_quat_identity();
    const cog_vec3 two = {2, 2, 2};
    add_mesh("cog:meshes/cube", (cog_vec3){0, -1, 0}, unturned, (cog_vec3){400, 2, 400}, solid, 1);
    // The camera leaves both things out, so that their shadows alone are seen: one half way from a box into one a tenth
    // lower, and a card.
    constexpr float size = 143.6f;
    const cog_mesh_lods lods = scene_api->mesh_lods_create(
        core_api->new_resource_id(), (cog_mesh_lod[]){{make_box(1)}, {make_box(.9f), size / .9f}}, 2);
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_lods_component(),
                                        scene_api->material_component(), scene_api->visibility_component()},
                (const void *const[]){&(cog_transform){{-2, 1, -6}, unturned, two}, &lods, &solid,
                                      &(cog_visibility){true, 2}}, 4);
    const cog_vec3 card_place = {-8, 1, -12};
    const cog_entity card = add_mesh("cog:meshes/quad", card_place, cog_quat_from_euler(0, 1.3f, 0), two,
                                     make_card_material("FACE_CAMERA"), 2);
    CHECK(read_pictures());
    // Dark all over where both levels cast, and then partly so to where neither does, neither dark again nor lit there.
    for (float x = -2.9f; x < 3.6f; x += .05f) check_shadow((cog_vec3){x, 0, -6}, true);
    check_half_shadowed((cog_vec3){4, 0, -6.8f}, (cog_vec3){4.3f, 0, -5.2f});
    for (float x = 4.7f; x < 6; x += .05f) check_shadow((cog_vec3){x, 0, -6}, false);

    // Against one turned by hand, and one as it was.
    static picture turned;
    memcpy(turned, shown, sizeof turned);
    const cog_material plain = make_card_material(nullptr);
    put(scene_world, card, scene_api->material_component(), &plain);
    CHECK(settle_lit() && read_whole_target(shown));
    CHECK(count_other_pixels(shown, turned, 2) > 1000);
    transform_of(scene_world, card)->rotation = cog_quat_from_euler(0, atan2f(-card_place.x, 8 - card_place.z), 0);
    CHECK(read_whole_target(shown));
    CHECK(count_other_pixels(shown, turned, 2) < 40);
}

BODY(fitting)

TEST_CHILD(fits) {
    test_register_builtins();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_fitting);
}

TEST(a_shadow_has_no_hole_where_its_thing_fades_between_two_levels_and_is_a_cards_as_the_camera_has_it_turned) {
    struct test_child child;
    SPAWN(fits, &child);
    check_child(&child);
}

// The place on the ground at x that is distance before casting's camera, along its view.
static cog_vec3 get_ground(float x, float distance) {
    return (cog_vec3){x, 0, 8 - (distance - 6 * sinf(.35f)) / cosf(.35f)};
}

// Checks that at position in the picture from least to most of what the sun adds is left, where half of its light is some
// .6 of that, as the picture's colours are stored.
static void check_light(cog_vec3 position, float least, float most) {
    cog_vec2 pixel;
    CHECK(scene_api->camera_get_target_pixel(scene, scene_camera, position, &pixel));
    const int32_t x = (int32_t)pixel.x, y = (int32_t)pixel.y;
    const float without = pixel_in(hidden, x, y)[0], with = pixel_in(uncast, x, y)[0], is = pixel_in(shown, x, y)[0];
    const float left = (is - without) / (with - without);
    char message[64];
    snprintf(message, sizeof message, "%g of the light, not %g to %g", (double)left, (double)least, (double)most);
    CHECK(test_check(left >= least && left <= most, __FILE__, __LINE__, message));
}

static void crossing_cascades(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){.05f, .05f, .05f});
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.fov_y = .35f, .far_plane = 40});
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{0, 6, 8}, cog_quat_from_euler(-.35f, 0, 0), {1, 1, 1}};
    low_sun = add_sun(cog_quat_identity(), (cog_light){.intensity = 3});
    turn_sun(20);
    const cog_material solid = make_lit(COG_GFX_BLEND_NONE);
    put(scene_world,
        add_mesh("cog:meshes/cube", (cog_vec3){0, -1, 0}, cog_quat_identity(), (cog_vec3){400, 2, 400}, solid, 1),
        scene_api->no_shadow_component(), &(int){0});
    // Its shadow goes from -3 to 2.5 m, all along what is seen.
    const cog_entity wall = add_mesh("cog:meshes/cube", (cog_vec3){-3.5f, 1, 0}, cog_quat_identity(),
                                     (cog_vec3){1, 2, 200}, solid, 1);
    set_cascades(2, 20);
    for (int blend = 0; blend < 2; blend++) {
        cog_shadow_settings settings = scene_api->get_shadow_settings();
        settings.camera.cascade_blend = blend ? .5f : 0;
        scene_api->set_shadow_settings(&settings);
        CHECK(read_pictures());
        for (float distance = 16; distance < 26; distance += .125f) {
            check_shadow(get_ground(0, distance), true);
            check_shadow(get_ground(3.5f, distance), false);
        }
    }

    // The last cascade, 10 m long, fades out over half of that.
    set_cascades(2, 15);
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.camera.distance = 25;
    settings.camera.distance_fade = .5f;
    scene_api->set_shadow_settings(&settings);
    CHECK(read_pictures());
    check_shadow(get_ground(0, 19.5f), true);
    check_shadow(get_ground(0, 25.5f), false);
    check_light(get_ground(0, 22.5f), .5f, .7f);

    // With nothing that casts any more in the first, it is lit, whatever its map held.
    destroy_entity(scene_world, wall);
    add_mesh("cog:meshes/cube", (cog_vec3){0, 1, -25}, cog_quat_identity(), (cog_vec3){2, 2, 2}, solid, 1);
    set_cascades(2, 15);
    CHECK(read_pictures());
    for (float distance = 12; distance < 14.9f; distance += .125f) check_shadow(get_ground(0, distance), false);

    // With the sun before the camera, a wall behind all that is seen, too far toward it to cast into the first, which
    // goes over into the other from 10 to 20 m.
    transform_of(scene_world, low_sun)->rotation = cog_quat_from_euler(-cog_deg_to_rad(20), 3.14159265f, 0);
    add_mesh("cog:meshes/cube", (cog_vec3){0, 10, -38}, cog_quat_identity(), (cog_vec3){10, 20, 1}, solid, 1);
    set_cascades(2, 20);
    settings = scene_api->get_shadow_settings();
    settings.camera.distance = 40;
    settings.camera.cascade_blend = .5f;
    settings.camera.caster_distance = 10;
    scene_api->set_shadow_settings(&settings);
    CHECK(read_pictures());
    check_light(get_ground(0, 12.5f), .75f, .9f);
    check_light(get_ground(0, 17.5f), .25f, .45f);
    check_shadow(get_ground(0, 20.5f), true);
}

BODY(crossing_cascades)

TEST_CHILD(crosses_cascades) {
    test_register_builtins();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_crossing_cascades);
}

TEST(a_shadow_goes_on_across_the_border_of_two_cascades_and_fades_over_the_end_of_the_last) {
    struct test_child child;
    SPAWN(crosses_cascades, &child);
    check_child(&child);
}

// ---- several cameras

// Another camera, where the scene's stands.
static cog_entity add_camera(cog_camera camera) {
    const cog_transform transform = *transform_of(scene_world, scene_camera);
    camera.order = 1;
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                       (const void *const[]){&transform, &camera}, 2);
}

// Steps, and gives the pass of camera's picture, and in *map_count how many maps were drawn right before it: NULL where
// it drew none.
static const scene_inspected_pass *step_to_picture(cog_entity camera, uint32_t *map_count) {
    *map_count = 0;
    if (!platform_api->test_step()) return nullptr;
    uint32_t count;
    const scene_inspected_pass *passes = scene_inspection(&count);
    for (uint32_t i = 0; i < count; i++) {
        if (same_entity(passes[i].camera, camera)) return &passes[i];
        *map_count = strcmp(passes[i].name, "depth") ? 0 : *map_count + 1;
    }
    return nullptr;
}

// Checks the cascades that the last picture of the frame, which picture is, read.
static void check_read_cascades(const scene_inspected_pass *picture, uint32_t count, const float ends[4]) {
    CHECK(picture);
    const read_shadows *read = picture->bindings[4].data.ptr;
    CHECK_EQ_UINT(count, read->cascade_count);
    for (int i = 0; i < 4; i++) CHECK_EQ_FLOAT(ends[i], read->cascade_ends[i], .01f);
}

static void sharing_maps(void) {
    redraw_every_map();
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.camera.cascades = 1;
    settings.camera.distance = 100;
    scene_api->set_shadow_settings(&settings);
    cog_camera camera = {.fov_y = 1, .far_plane = 1000, .layers = 1};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    const cog_quat down = cog_quat_from_euler(-1.57079633f, 0, 0);
    const cog_entity sun = add_sun(down, (cog_light){.cast_shadows = true, .layers = 5});
    add_mesh("cog:meshes/cube", (cog_vec3){0, 0, -10}, cog_quat_identity(), (cog_vec3){1, 1, 1}, (cog_material){}, 1);
    // In each of four cascades.
    add_mesh("cog:meshes/cube", (cog_vec3){0, -3, -190}, cog_quat_identity(), (cog_vec3){1, 1, 360},
             (cog_material){}, 1);
    const cog_entity other = add_camera(camera);
    const cog_component own = scene_api->camera_shadows_component();
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")));

    // More cascades than there are count as 4, and the maps of both hold as many, and stay.
    put(scene_world, other, own,
        &(cog_camera_shadows){.cascades = 9, .distance = 400, .cascade_split = .5f, .suns = 1});
    uint32_t map_count;
    CHECK(step_to_picture(other, &map_count));
    const uint64_t uploads = scene_group_0_uploads();
    const scene_inspected_pass *picture = step_to_picture(scene_camera, &map_count);
    CHECK(picture);
    CHECK_EQ_UINT(1, map_count);
    const uint64_t maps = picture->bindings[5].texture.id;
    picture = step_to_picture(other, &map_count);
    check_read_cascades(picture, 4, (const float[]){50, 100, 200, 400});
    CHECK_EQ_UINT(4, map_count);
    CHECK_EQ_UINT(maps, picture->bindings[5].texture.id);
    CHECK(maps != picture->bindings[6].texture.id);
    // Each camera's view is laid out once, though it is asked what it shows before its maps are drawn.
    uint32_t pass_count;
    scene_inspection(&pass_count);
    CHECK_EQ_UINT(2 * pass_count, scene_group_0_uploads() - uploads);

    // An end that does not rise leaves its cascade out.
    put(scene_world, other, own, &(cog_camera_shadows){4, 400, .5f, {100, 50, 200}, 0, 0, 0, 1});
    check_read_cascades(step_to_picture(other, &map_count), 3, (const float[]){100, 200, 400, 400});

    // All zeros are none, by the empty map, and no other variant is asked for.
    put(scene_world, other, own, &(cog_camera_shadows){});
    picture = step_to_picture(other, &map_count);
    CHECK(picture && picture->draw_count);
    CHECK_EQ_UINT(0, map_count);
    CHECK_EQ_UINT(picture->bindings[6].texture.id, picture->bindings[5].texture.id);
    CHECK(!scene_variants_pending());
    put(scene_world, other, own, nullptr);
    check_read_cascades(step_to_picture(other, &map_count), 1, (const float[]){100, 100, 100, 100});

    // They are as many as were last asked for once the others have gone unused for a while.
    CHECK_EQ_UINT(4, gfx_api->texture_get_layers(passes_drawn(4)[3].bindings[5].texture));
    settings.unused_time = 0;
    scene_api->set_shadow_settings(&settings);
    CHECK(platform_api->test_step());
    picture = step_to_picture(other, &map_count);
    CHECK(picture);
    CHECK_EQ_UINT(1, map_count);
    CHECK_EQ_UINT(1, gfx_api->texture_get_layers(picture->bindings[5].texture));

    // It sees one thing that the sun does not light, one that it does and that reads no shadows, and behind it stands
    // one that it lights and that does.
    camera.layers = 6;
    camera.order = 1;
    put(scene_world, other, scene_api->camera_component(), &camera);
    const cog_vec3 whole = {1, 1, 1};
    const cog_entity unlit_by_sun =
        add_mesh("cog:meshes/cube", (cog_vec3){0, 0, -10}, cog_quat_identity(), whole, (cog_material){}, 2);
    const cog_material unlit = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
    const cog_entity reading_none = add_mesh("cog:meshes/cube", (cog_vec3){2, 0, -10}, cog_quat_identity(), whole, unlit, 4);
    add_mesh("cog:meshes/cube", (cog_vec3){0, 0, 10}, cog_quat_identity(), whole, (cog_material){}, 4);
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/unlit")));
    picture = step_to_picture(other, &map_count);
    CHECK(picture && find_drawn_mesh(picture, unlit_by_sun) && find_drawn_mesh(picture, reading_none));
    CHECK_EQ_UINT(0, map_count);
    put(scene_world, unlit_by_sun, scene_api->visibility_component(), &(cog_visibility){true, 6});
    CHECK(step_to_picture(other, &map_count));
    CHECK_EQ_UINT(1, map_count);

    // And so with a lamp, which lights what its range reaches, and which all zeros leave out too.
    write_light(sun)->cast_shadows = false;
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&(cog_transform){{0, 5, -10}, down, whole},
                                      &(cog_light){.type = COG_LIGHT_SPOT, .range = 10, .outer_angle = 1, .layers = 4,
                                                   .cast_shadows = true}}, 2);
    CHECK(step_to_picture(other, &map_count));
    CHECK_EQ_UINT(1, map_count);
    put(scene_world, other, own, &(cog_camera_shadows){});
    CHECK(step_to_picture(other, &map_count));
    CHECK_EQ_UINT(0, map_count);
    put(scene_world, other, own, nullptr);
    transform_of(scene_world, unlit_by_sun)->position = (cog_vec3){0, 0, -25};
    picture = step_to_picture(other, &map_count);
    CHECK(picture && find_drawn_mesh(picture, unlit_by_sun));
    CHECK_EQ_UINT(0, map_count);
}

BODY(sharing_maps)

TEST_CHILD(shares_maps) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_sharing_maps);
}

TEST(cameras_take_the_same_maps_by_shadows_of_their_own_and_one_that_shows_nothing_to_darken_takes_none) {
    struct test_child child;
    SPAWN(shares_maps, &child);
    check_child(&child);
}

static void splitting_the_screen(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){.05f, .05f, .05f});
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{0, 6, 8}, cog_quat_from_euler(-.35f, 0, 0), {1, 1, 1}};
    cog_camera camera = {.fov_y = .35f, .far_plane = 40, .viewport = {0, 0, .5f, 1}};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    camera.viewport.x = .5f;
    const cog_entity other = add_camera(camera);
    low_sun = add_sun(cog_quat_identity(), (cog_light){.intensity = 3});
    turn_sun(20);
    const cog_material solid = make_lit(COG_GFX_BLEND_NONE);
    add_mesh("cog:meshes/cube", (cog_vec3){0, -1, 0}, cog_quat_identity(), (cog_vec3){400, 2, 400}, solid, 1);
    // Its shadow goes from -3 to 2.5 m, all along what is seen.
    add_mesh("cog:meshes/cube", (cog_vec3){-3.5f, 1, 0}, cog_quat_identity(), (cog_vec3){1, 2, 200}, solid, 1);
    const cog_component own = scene_api->camera_shadows_component();
    const cog_vec3 near = get_ground(0, 16), far = get_ground(0, 24);

    put(scene_world, other, own, &(cog_camera_shadows){});
    CHECK(read_pictures());
    check_shadow(near, true);
    check_shadow(far, true);
    check_shadow_by(other, hidden, near, false);
    check_shadow_by(other, hidden, far, false);

    put(scene_world, other, own, &(cog_camera_shadows){.cascades = 1, .distance = 20, .suns = 1});
    CHECK(read_pictures());
    check_shadow(near, true);
    check_shadow(far, true);
    check_shadow_by(other, hidden, near, true);
    check_shadow_by(other, hidden, far, false);
}

BODY(splitting_the_screen)

TEST_CHILD(splits_the_screen) {
    test_register_builtins();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_splitting_the_screen);
}

TEST(two_cameras_on_one_target_have_each_its_own_shadows_or_none) {
    struct test_child child;
    SPAWN(splits_the_screen, &child);
    check_child(&child);
}

static picture without_left, without_right; // the one of two suns hidden that shines from there, and no shadows

static void show_sun(cog_entity sun, bool is_visible) {
    cog_visibility *visibility = ecs_api->entity_write(scene_world, sun, scene_api->visibility_component());
    visibility->visible = is_visible;
}

// Reads the picture of both suns, from the left and from the right, with shadows and without, and without each.
static bool read_two_suns(cog_entity left, cog_entity right) {
    write_light(left)->cast_shadows = write_light(right)->cast_shadows = false;
    if (!settle_lit() || !read_whole_target(uncast)) return false;
    show_sun(left, false);
    if (!read_whole_target(without_left)) return false;
    show_sun(left, true);
    show_sun(right, false);
    if (!read_whole_target(without_right)) return false;
    show_sun(right, true);
    write_light(left)->cast_shadows = write_light(right)->cast_shadows = true;
    return platform_api->test_step() && settle_lit() && read_whole_target(shown);
}

// Checks that of a box in the middle the light from the left casts a shadow to the right, or none, and so the other.
static void check_two_shadows(bool is_left_casting, bool is_right_casting) {
    check_shadow_by(scene_camera, without_left, (cog_vec3){3, 0, -6}, is_left_casting);
    check_shadow_by(scene_camera, without_right, (cog_vec3){-3, 0, -6}, is_right_casting);
}

static void casting_by_two_suns(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){.05f, .05f, .05f});
    cog_camera camera = {.fov_y = .35f, .far_plane = 40, .layers = 3};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    const cog_transform place = {{0, 6, 8}, cog_quat_from_euler(-.35f, 0, 0), {1, 1, 1}};
    *transform_of(scene_world, scene_camera) = place;
    const cog_quat toward_right = cog_quat_from_euler(-.35f, -1.57079633f, 0),
                   toward_left = cog_quat_from_euler(-.35f, 1.57079633f, 0);
    const cog_entity left = add_sun(toward_right, (cog_light){.intensity = 1.5f}),
                     right = add_sun(toward_left, (cog_light){.intensity = 1, .layers = 2});
    const cog_material solid = make_lit(COG_GFX_BLEND_NONE);
    add_mesh("cog:meshes/cube", (cog_vec3){0, -1, 0}, cog_quat_identity(), (cog_vec3){400, 2, 400}, solid, 3);
    add_mesh("cog:meshes/cube", (cog_vec3){0, 1, -6}, cog_quat_identity(), (cog_vec3){2, 2, 2}, solid, 3);
    CHECK(read_two_suns(left, right));
    check_two_shadows(true, false);
    write_light(right)->intensity = 2;
    CHECK(read_two_suns(left, right));
    check_two_shadows(false, true);

    // With one of them on no layer of the camera's, and another camera after it, in a corner, for which both cast: the
    // array grows for that one once the first has drawn.
    camera.layers = 1;
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                (const void *const[]){&place, &(cog_camera){.fov_y = .35f, .far_plane = 40, .layers = 3, .order = 1,
                                                            .viewport = {.9f, .9f, .1f, .1f}}}, 2);
    set_suns(2, 4);
    CHECK(read_whole_target(shown));
    check_two_shadows(true, false);
    camera.layers = 3;
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    CHECK(read_whole_target(shown));
    check_two_shadows(true, true);
}

BODY(casting_by_two_suns)

TEST_CHILD(casts_by_two_suns) {
    test_register_builtins();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_casting_by_two_suns);
}

TEST(of_two_suns_the_brighter_casts_until_the_other_is_and_both_where_two_may) {
    struct test_child child;
    SPAWN(casts_by_two_suns, &child);
    check_child(&child);
}

// ---- an orthographic camera's one map

static cog_entity add_box(cog_vec3 position, cog_vec3 scale, cog_material material, uint32_t layers) {
    return add_mesh("cog:meshes/cube", position, cog_quat_identity(), scale, material, layers);
}

// Checks that the next frame draws one map, which holds a sphere of radius metres, and that the picture's shadows end
// nowhere.
static void check_one_map(float radius) {
    CHECK(platform_api->test_step());
    const scene_inspected_pass *map = get_map_pass();
    CHECK(map);
    const read_shadows *read = map[1].bindings[4].data.ptr;
    CHECK_EQ_UINT(1, read->cascade_count);
    for (int i = 0; i < 4; i++) CHECK(read->cascade_ends[i] > 1e9f);
    // The edge of 3 by 3 takes 5 texels on each side.
    CHECK_EQ_FLOAT(radius, read->maps[0].texel * (2048 - 10) / 2, .01f);
}

static void set_shown(cog_entity entity, bool is_shown, uint32_t layers) {
    put(scene_world, entity, scene_api->visibility_component(), &(cog_visibility){is_shown, layers});
}

static void sizing_one_map(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    // From 500 m up, a picture of 64 by 20 m, half of whose diagonal is 33.5. The next size is 40, and then 48.
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 20, .layers = 3};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{0, 500, 0}, cog_quat_from_euler(-1.57079633f, 0, 0), {1, 1, 1}};
    add_sun(cog_quat_from_euler(-1, 0, 0), (cog_light){.cast_shadows = true, .layers = 5});
    const cog_entity ground = add_box((cog_vec3){0, -1, 0}, (cog_vec3){3000, 2, 3000}, (cog_material){}, 1);
    const cog_material unlit = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
    add_box((cog_vec3){}, (cog_vec3){4000, 4000, 4000}, unlit, 1); // a sky
    CHECK(settle_id("cog:shaders/lit") && settle_id("cog:shaders/unlit") && platform_api->test_step() &&
          step_until_variants_ready());
    check_one_map(40);
    // At an angle the ground goes on for kilometres, but not in the picture.
    transform_of(scene_world, scene_camera)->rotation = cog_quat_from_euler(-.78539816f, .5f, 0);
    check_one_map(40);
    transform_of(scene_world, scene_camera)->rotation = cog_quat_from_euler(-1.57079633f, 0, 0);

    // A tower 60 m high counts in the picture, where the camera shows it and the light lights it, and as much of it as
    // the planes leave.
    const cog_entity tower = add_box((cog_vec3){0, 30, 0}, (cog_vec3){4, 60, 4}, (cog_material){}, 1);
    check_one_map(48);
    transform_of(scene_world, tower)->position.x = 40;
    check_one_map(40);
    transform_of(scene_world, tower)->position.x = 0;
    set_shown(tower, true, 2);
    check_one_map(40);
    set_shown(tower, true, 4);
    check_one_map(40);
    set_shown(tower, true, 1);
    camera.far_plane = 470;
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    check_one_map(40);
    camera.far_plane = 0;
    camera.near_plane = 480;
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    check_one_map(40);
    camera.near_plane = 0;
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    // From a corner, 600 m off, it is no deeper than it is: it makes the 23 m of the ground 57.
    const cog_transform above = *transform_of(scene_world, scene_camera);
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{300, 424.3f, 300}, cog_quat_from_euler(-.78539816f, .78539816f, 0), {1, 1, 1}};
    check_one_map(48);
    *transform_of(scene_world, scene_camera) = above;
    set_shown(tower, false, 1);

    // A scaled camera shows as much more.
    transform_of(scene_world, scene_camera)->scale = (cog_vec3){2, 2, 2};
    check_one_map(80);
    transform_of(scene_world, scene_camera)->scale = (cog_vec3){2, 2, 1};
    check_one_map(80);
    transform_of(scene_world, scene_camera)->scale = (cog_vec3){1, 1, 1};

    // The distance says nothing, but for none at all.
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.camera.distance = 1;
    scene_api->set_shadow_settings(&settings);
    check_one_map(40);
    settings.camera.distance = 0;
    scene_api->set_shadow_settings(&settings);
    CHECK(platform_api->test_step());
    check_no_map();
    settings.camera.distance = 500;
    scene_api->set_shadow_settings(&settings);

    // It takes one layer, and where a perspective camera after it takes four, they share those from the next frame on.
    const cog_transform low = {{0, 2, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_entity other =
        make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                    (const void *const[]){&low, &(cog_camera){.order = 1}}, 2);
    for (int frame = 0; frame < 2; frame++) {
        CHECK(platform_api->test_step());
        uint32_t count;
        const scene_inspected_pass *passes = scene_inspection(&count);
        CHECK(count == 7 && !strcmp(passes[1].name, "color"));
        const cog_gfx_texture first = passes[1].bindings[5].texture, second = passes[6].bindings[5].texture;
        CHECK_EQ_UINT(4, gfx_api->texture_get_layers(second));
        CHECK_EQ_INT(frame, first.id == second.id);
    }
    destroy_entity(scene_world, other);

    // With nothing that could show a shadow there is no map, though the sky would cast.
    set_shown(ground, false, 1);
    CHECK(platform_api->test_step());
    check_no_map();
}

BODY(sizing_one_map)

TEST_CHILD(sizes_one_map) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_sizing_one_map);
}

TEST(an_orthographic_camera_has_one_map_as_large_by_coarse_steps_as_what_it_shows_that_reads_shadows) {
    struct test_child child;
    SPAWN(sizes_one_map, &child);
    check_child(&child);
}

// Checks that pixels are before's, each a place further left, within tolerance.
static void check_moved_left(const picture before, const picture pixels, int tolerance) {
    for (int32_t y = 0; y < target_height; y++)
        for (int32_t x = 1; x < target_width; x++) {
            const int32_t was = before[(y * target_width + x) * 4], is = pixels[(y * target_width + x - 1) * 4];
            char message[64];
            snprintf(message, sizeof message, "at %d, %d: %d, which was %d", x - 1, y, is, was);
            if (abs(is - was) > tolerance) CHECK(test_check(false, __FILE__, __LINE__, message));
        }
}

static void looking_from_above(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){.05f, .05f, .05f});
    // A pixel is 10 cm, and a texel 3.9.
    put(scene_world, scene_camera, scene_api->camera_component(),
        &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 20});
    low_sun = add_sun(cog_quat_identity(), (cog_light){.intensity = 3});
    turn_sun(45);
    const cog_material solid = make_lit(COG_GFX_BLEND_NONE);
    add_box((cog_vec3){0, -1, 0}, (cog_vec3){400, 2, 400}, solid, 1);
    add_box((cog_vec3){0, 1, 0}, (cog_vec3){2, 2, 4}, solid, 1);
    // One whose shadow has slanted edges, and one that casts from outside the picture.
    add_mesh("cog:meshes/cube", (cog_vec3){10, 1, 0}, cog_quat_from_euler(0, .4f, 0), (cog_vec3){2, 2, 4}, solid, 1);
    add_box((cog_vec3){-45, 15, 0}, (cog_vec3){4, 30, 4}, solid, 1);
    for (int angle = 0; angle < 2; angle++) {
        *transform_of(scene_world, scene_camera) =
            (cog_transform){angle ? (cog_vec3){.03f, 200.03f, 200} : (cog_vec3){.03f, 200, .03f},
                            cog_quat_from_euler(angle ? -.78539816f : -1.57079633f, 0, 0), {1, 1, 1}};
        CHECK(read_pictures());
        check_shadow((cog_vec3){1.15f, 0, 0}, true); // at its foot
        check_shadow((cog_vec3){2.8f, 0, 0}, true);
        check_shadow((cog_vec3){3.2f, 0, 0}, false);
        check_shadow((cog_vec3){2, 0, 2.3f}, false);
        check_shadow((cog_vec3){-15, 0, 0}, true);
        check_shadow((cog_vec3){-12.5f, 0, 0}, false);
        check_shadow((cog_vec3){30, 0, 7}, false);
        check_edge((cog_vec3){2.5f, 0, 0}, (cog_vec3){3.5f, 0, 0}, 99, 1, 3);

        // Moved by a pixel, two and a half texels, it has the same picture, a pixel aside.
        static picture before;
        for (int i = 0; i < 3; i++) {
            memcpy(before, shown, sizeof before);
            transform_of(scene_world, scene_camera)->position.x += .1f;
            CHECK(read_whole_target(shown));
            check_moved_left(before, shown, 3);
        }
    }
}

BODY(looking_from_above)

TEST_CHILD(looks_from_above) {
    test_register_builtins();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_looking_from_above);
}

TEST(seen_from_above_by_an_orthographic_camera_shadows_are_sharp_and_stand_still_as_it_moves) {
    struct test_child child;
    SPAWN(looks_from_above, &child);
    check_child(&child);
}
