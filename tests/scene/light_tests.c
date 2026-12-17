// Lights (api.md, scene; architecture.md, Scene, Lights): copies set and read back, stale nodes, and the visible lights
// of a node without a camera, in this process; then, each in a child stepping an offscreen cog_test_run, a shader
// reading each visible light's fields through cog:wgsl/scene with its defaults applied, a spot light on a turned child
// node placed and aimed by its world transform, lights culled per camera by range and back once in range, a hidden
// node switching its light off and its children's, a light's layers leaving nodes outside them unlit, and cast_shadows
// changing nothing the forward pipeline draws.

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "test.h"

#include <math.h>
#include <stdio.h>

// ---- copies, stale nodes and handle 0

TEST(get_light_returns_a_copy_of_what_was_set_or_null) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK(!cog_legacy_node_get_light(node));
    cog_light light = {.type = COG_LIGHT_SPOT, .color = {1, 0.5f, 0}, .range = 4, .layers = 6, .cast_shadows = true};
    cog_legacy_node_set_light(node, &light);
    light.range = 8;
    const cog_light *got = cog_legacy_node_get_light(node);
    CHECK(got && got != &light);
    CHECK_EQ_INT(COG_LIGHT_SPOT, got->type);
    CHECK_EQ_FLOAT(0.5, got->color.y, 0);
    CHECK_EQ_FLOAT(4, got->range, 0);
    // Zero fields read as given: their defaults apply where shaders read them.
    CHECK_EQ_FLOAT(0, got->intensity, 0);
    CHECK_EQ_UINT(6, got->layers);
    CHECK(got->cast_shadows);
    cog_legacy_node_set_light(node, nullptr);
    CHECK(!cog_legacy_node_get_light(node));
    cog_scene_destroy(scene);
}

TEST(the_light_table_holds_a_record_only_for_nodes_with_a_light_and_stays_packed) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node nodes[3];
    for (int i = 0; i < 3; i++) {
        nodes[i] = cog_legacy_node_create(scene, (cog_legacy_node){});
        cog_legacy_node_set_light(nodes[i], &(cog_light){.range = (float)i + 1});
    }
    cog_legacy_node_destroy(nodes[0]);
    const cog_scene_table *table = cog_scene_get_table(scene, COG_SCENE_LIGHT, "test");
    CHECK_EQ_UINT(2, table->count);
    for (uint32_t i = 0; i < table->count; i++)
        CHECK_EQ_PTR(cog_scene_node_read(table->nodes[i], COG_LIGHT), cog_legacy_node_get_light(table->nodes[i]));
    CHECK_EQ_FLOAT(2, cog_legacy_node_get_light(nodes[1])->range, 0);
    CHECK_EQ_FLOAT(3, cog_legacy_node_get_light(nodes[2])->range, 0);
    cog_scene_destroy(scene);
}

TEST(a_stale_node_is_logged_by_the_light_calls_and_handle_0_is_ignored_silently) {
    EXPECT_ERROR("cog_legacy_node_set_light: node 0x");
    EXPECT_ERROR("cog_legacy_node_get_light: node 0x");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_destroy(node);
    char expected[96];
    snprintf(expected, sizeof expected, "cog_legacy_node_set_light: node 0x%016llx is stale", (unsigned long long)node.id);
    cog_legacy_node_set_light(node, &(cog_light){});
    CHECK_EQ_STR(expected, cog_get_last_error());
    snprintf(expected, sizeof expected, "cog_legacy_node_get_light: node 0x%016llx is stale", (unsigned long long)node.id);
    CHECK(!cog_legacy_node_get_light(node));
    CHECK_EQ_STR(expected, cog_get_last_error());
    // Handle 0 logs nothing, which the harness would fail, and leaves the last error as it was.
    cog_legacy_node_set_light((cog_legacy_node){}, &(cog_light){});
    cog_legacy_node_set_light((cog_legacy_node){}, nullptr);
    CHECK(!cog_legacy_node_get_light((cog_legacy_node){}));
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_scene_destroy(scene);
}

TEST(visible_lights_of_a_node_without_a_camera_are_null_and_0_and_set_the_last_error) {
    EXPECT_ERROR("cog_scene_get_visible_lights: camera_node has no camera");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_light(node, &(cog_light){});
    uint32_t count = 7;
    CHECK(!cog_scene_get_visible_lights(scene, node, &count));
    CHECK_EQ_UINT(0, count);
    CHECK_EQ_STR("cog_scene_get_visible_lights: camera_node has no camera", cog_get_last_error());
    // Handle 0 is none, silently.
    count = 7;
    CHECK(!cog_scene_get_visible_lights(scene, (cog_legacy_node){}, &count));
    CHECK_EQ_UINT(0, count);
    cog_scene_destroy(scene);
}

TEST(visible_lights_of_a_camera_in_another_scene_are_null_and_0_and_set_the_last_error) {
    EXPECT_ERROR("cog_scene_get_visible_lights: camera_node is in another scene");
    cog_scene scene = cog_scene_create(cog_world_create()), other = cog_scene_create(cog_world_create());
    cog_legacy_node camera = cog_legacy_node_create(other, (cog_legacy_node){});
    cog_legacy_node_set_camera(camera, &(cog_camera){});
    uint32_t count = 7;
    CHECK(!cog_scene_get_visible_lights(scene, camera, &count));
    CHECK_EQ_UINT(0, count);
    CHECK_EQ_STR("cog_scene_get_visible_lights: camera_node is in another scene", cog_get_last_error());
    cog_scene_destroy(scene);
    cog_scene_destroy(other);
}

TEST(a_camera_never_prepared_has_no_visible_lights_yet) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node camera = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_camera(camera, &(cog_camera){});
    cog_legacy_node_set_light(cog_legacy_node_create(scene, (cog_legacy_node){}), &(cog_light){});
    uint32_t count = 7;
    CHECK(!cog_scene_get_visible_lights(scene, camera, &count));
    CHECK_EQ_UINT(0, count);
    cog_scene_destroy(scene);
}

#include "offscreen.h"

// A material of a shader made from wgsl, with a legacy instance component of size bytes, none for 0, settled.
static cog_material settled_material(const char *wgsl, uint32_t size) {
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), wgsl, nullptr, 0);
    cog_material material = cog_material_create(cog_new_resource_id(), &(cog_material_desc){
                                                                           .shader = shader,
                                                                           .instance_component = size ? cog_scene_legacy_instance_component(size) : 0,
                                                                       });
    if (!settle_shader(shader)) return (cog_material){};
    return material;
}

// The vertex stage the test shaders share, passing each node's instance index on.
#define VERTEX                                                                                                         \
    "#include cog:wgsl/scene\n"                                                                                        \
    "struct Out { @builtin(position) position: vec4f, @location(0) @interpolate(flat) i: u32 }\n"                      \
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"                           \
    "    return Out(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"                             \
    "}\n"

// ---- each visible light's fields, read by a shader, with its defaults applied

// Draws one field of the light its instance data's x indexes, picked by its y, scaled into 0..1.
static const char fields_wgsl[] =
    VERTEX "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
           "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
           "    let light = lights[u32(instances[cog_slot(in.i)].x)];\n"
           "    switch u32(instances[cog_slot(in.i)].y) {\n"
           "        case 0u { return vec4f(f32(light.kind) / 2.0, f32(light.layers) / 8.0,\n"
           "                               f32(scene.light_count) / 4.0, 1.0); }\n"
           "        case 1u { return vec4f(light.color, 1.0); }\n"
           "        case 2u { return vec4f(light.intensity / 4.0, light.range / 40.0, 0.0, 1.0); }\n"
           "        case 3u { return vec4f(light.inner_cos, light.outer_cos, 0.0, 1.0); }\n"
           "        case 4u { return vec4f(light.position / 200.0 + 0.5, 1.0); }\n"
           "        default { return vec4f(light.direction * 0.5 + 0.5, 1.0); }\n"
           "    }\n"
           "}\n";

// The field squares, one per field, 60 pixels across, from x = -250 in steps of 100.
static cog_legacy_node field_squares[6];

// Points each field square at light index.
static void show_light(uint32_t index) {
    for (int i = 0; i < 6; i++) {
        const float instance[4] = {(float)index, (float)i, 0, 0};
        cog_legacy_node_set_material_instance_data(field_squares[i], 0, COG_BYTES(instance));
    }
}

// Linear red, green and blue as the target stores them, in BGRA order, within one step of rounding.
#define LINEAR(r, g, b) {srgb_byte(b), srgb_byte(g), srgb_byte(r), 255}, 1

// pi, which C's math.h does not define.
constexpr double pi = 3.14159265358979323846;

// The field squares' points, each of x.
#define FIELD(i) AT(-250 + 100 * (i), 0)

static void reading_fields(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_material material = settled_material(fields_wgsl, 16);
    CHECK(material.id);
    for (int i = 0; i < 6; i++) {
        field_squares[i] = square((cog_legacy_node){}, -250 + 100 * (float)i, 0, material);
        cog_legacy_node_set_scale(field_squares[i], (cog_vec3){60, 60, 1});
    }
    // Lights 0 and 2 are zero-filled but for their type; light 1 is a spot light on a turned child node.
    cog_legacy_node_set_light(cog_legacy_node_create(scene, (cog_legacy_node){}), &(cog_light){.type = COG_LIGHT_POINT});
    cog_legacy_node parent = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_transform(parent, (cog_vec3){50, 20, 0},
                           cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, (float)(pi / 2)), (cog_vec3){2, 2, 2});
    cog_legacy_node spot = cog_legacy_node_create(scene, parent);
    cog_legacy_node_set_transform(spot, (cog_vec3){0, 0, -10}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, (float)(pi / 4)),
                           (cog_vec3){1, 1, 1});
    cog_legacy_node_set_light(spot, &(cog_light){
                                 .type = COG_LIGHT_SPOT,
                                 .color = {0.25f, 0.5f, 1},
                                 .intensity = 2,
                                 .range = 20,
                                 .inner_angle = 0.5f,
                                 .outer_angle = 1,
                                 .layers = 6,
                             });
    cog_legacy_node_set_light(cog_legacy_node_create(scene, (cog_legacy_node){}), &(cog_light){.type = COG_LIGHT_DIRECTIONAL});
    // The point light at the origin, its node not moved: white, intensity 1, range 10, 30 and 45 degrees, layers 1,
    // down -Z.
    show_light(0);
    PROBE({FIELD(0), LINEAR(0.5, 0.125, 0.75)}, {FIELD(1), LINEAR(1, 1, 1)}, {FIELD(2), LINEAR(0.25, 0.25, 0)},
          {FIELD(3), LINEAR(cos(pi / 6), cos(pi / 4), 0)}, {FIELD(4), LINEAR(0.5, 0.5, 0.5)},
          {FIELD(5), LINEAR(0.5, 0.5, 0)});
    // The spot light: at (50, 20, 0) plus the child's position, scaled by 2 and turned by the parent to (-20, 0, 0);
    // down its -Z turned by the child to (0, sin 45, -cos 45), and that by the parent to (-cos 45, sin 45, 0).
    show_light(1);
    double half = sqrt(0.5) / 2;
    PROBE({FIELD(0), LINEAR(1, 0.75, 0.75)}, {FIELD(1), LINEAR(0.25, 0.5, 1)}, {FIELD(2), LINEAR(0.5, 0.5, 0)},
          {FIELD(3), LINEAR(cos(0.5), cos(1.0), 0)}, {FIELD(4), LINEAR(30 / 200.0 + 0.5, 20 / 200.0 + 0.5, 0.5)},
          {FIELD(5), LINEAR(0.5 - half, 0.5 + half, 0.5)});
    // The directional light, a zero-filled cog_light.
    show_light(2);
    PROBE({FIELD(0), LINEAR(0, 0.125, 0.75)}, {FIELD(1), LINEAR(1, 1, 1)}, {FIELD(2), LINEAR(0.25, 0.25, 0)},
          {FIELD(3), LINEAR(cos(pi / 6), cos(pi / 4), 0)}, {FIELD(5), LINEAR(0.5, 0.5, 0)});
}

BODY(reading_fields)

TEST_CHILD(reads_fields) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_reading_fields);
}

TEST(a_shader_reads_each_visible_lights_fields_with_defaults_and_a_spot_on_a_turned_child_where_its_node_places_it) {
    struct test_child child;
    SPAWN(reads_fields, &child);
    check_child(&child);
}

// ---- the lights each node shares layers with, summed by a shader

// Draws, in red, the intensities of the lights sharing a layer with its node, over 16.
static const char summing_wgsl[] =
    "#include cog:wgsl/scene\n"
    "struct Out { @builtin(position) at: vec4f, @location(0) @interpolate(flat) node: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"
    "    return Out(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    var sum = 0.0;\n"
    "    for (var l = 0u; l < scene.light_count; l++) {\n"
    "        if (lights[l].layers & cog_layers(in.node)) != 0u { sum += lights[l].intensity; }\n"
    "    }\n"
    "    return vec4f(sum / 16.0, 0.0, 0.0, 1.0);\n"
    "}\n";

// The red a sum of intensities draws, in BGRA order, within one step of rounding.
#define SUM(sum) {0, 0, srgb_byte((sum) / 16.0), 255}, 1

// ---- culled per camera by range, back once in range; directional lights always listed; cast_shadows ignored

// Whether node is among the count nodes of list.
static bool listed(cog_legacy_node node, const cog_legacy_node *list, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (list[i].id == node.id) return true;
    return false;
}

// Checks camera's visible lights are the nodes given, in any order.
#define LISTS(camera, ...)                                                                                             \
    do {                                                                                                               \
        const cog_legacy_node expected_[] = {__VA_ARGS__};                                                                    \
        uint32_t count_ = 99;                                                                                          \
        const cog_legacy_node *visible_ = cog_scene_get_visible_lights(scene, camera, &count_);                               \
        CHECK_EQ_UINT(sizeof expected_ / sizeof expected_[0], count_);                                                 \
        for (uint32_t i_ = 0; i_ < count_; i_++) CHECK(listed(expected_[i_], visible_, count_));                      \
    } while (0)

// A light of type, intensity and layers 3 at position.
static cog_legacy_node light_at(cog_light_type type, float intensity, cog_vec3 position) {
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_position(node, position);
    cog_legacy_node_set_light(node, &(cog_light){.type = type, .intensity = intensity, .layers = 3});
    return node;
}

static void culling(void) {
    // Camera ahead looks down -Z and draws layer 1; camera behind, turned to look down +Z, draws layer 2 over it.
    scene = cog_scene_create(cog_world_create());
    cog_legacy_node ahead = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_camera(ahead, &(cog_camera){.clear_color = {0, 0, 0, 255}});
    cog_legacy_node behind = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_rotation(behind, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, (float)pi));
    cog_legacy_node_set_camera(behind, &(cog_camera){.layers = 2, .order = 1, .keep_color = true});
    cog_material material = settled_material(summing_wgsl, 0);
    CHECK(material.id);
    // A square 100 ahead of each, each on its camera's left: ahead's at its screen's left, behind's at its right.
    cog_legacy_node seen_ahead = square((cog_legacy_node){}, -80, 0, material);
    cog_legacy_node_set_transform(seen_ahead, (cog_vec3){-80, 0, -100}, cog_quat_identity(), (cog_vec3){40, 40, 1});
    cog_legacy_node seen_behind = square((cog_legacy_node){}, -80, 0, material);
    cog_legacy_node_set_transform(seen_behind, (cog_vec3){-80, 0, 100}, cog_quat_identity(), (cog_vec3){40, 40, 1});
    cog_legacy_node_set_layers(seen_behind, 2);
    // A point light ahead, one behind, a directional light, and a spot light far to the side, its range of 10 short
    // of either view.
    cog_legacy_node point_ahead = light_at(COG_LIGHT_POINT, 1, (cog_vec3){0, 0, -50});
    cog_legacy_node point_behind = light_at(COG_LIGHT_POINT, 2, (cog_vec3){0, 0, 50});
    cog_legacy_node directional = light_at(COG_LIGHT_DIRECTIONAL, 4, (cog_vec3){1000, 1000, 1000});
    cog_legacy_node spot = light_at(COG_LIGHT_SPOT, 8, (cog_vec3){1000, 0, -50});
    PROBE({182, 100, SUM(1 + 4)}, {458, 100, SUM(2 + 4)});
    LISTS(ahead, point_ahead, directional);
    LISTS(behind, point_behind, directional);
    // Moved into range of the camera ahead, the spot light is back the next frame, there only.
    cog_legacy_node_set_position(spot, (cog_vec3){0, 0, -50});
    PROBE({182, 100, SUM(1 + 4 + 8)}, {458, 100, SUM(2 + 4)});
    LISTS(ahead, point_ahead, directional, spot);
    LISTS(behind, point_behind, directional);
    // Just out of range: its range ends 0.5 short of the left edge of the view ahead at its depth.
    double edge = 50 * tan(pi / 6) * target_width / target_height;
    cog_legacy_node_set_position(spot, (cog_vec3){(float)-(edge + 10.5 / cos(atan(edge / 50))), 0, -50});
    PROBE({182, 100, SUM(1 + 4)});
    LISTS(ahead, point_ahead, directional);
    cog_legacy_node_set_position(spot, (cog_vec3){(float)-(edge + 9.5 / cos(atan(edge / 50))), 0, -50});
    PROBE({182, 100, SUM(1 + 4 + 8)});
    LISTS(ahead, point_ahead, directional, spot);
    // Every light asking for shadows: the forward pipeline draws and lists the same.
    for (const cog_legacy_node *n = (const cog_legacy_node[]){point_ahead, point_behind, directional, spot, {}}; n->id; n++) {
        cog_light light = *cog_legacy_node_get_light(*n);
        light.cast_shadows = true;
        cog_legacy_node_set_light(*n, &light);
    }
    PROBE({182, 100, SUM(1 + 4 + 8)}, {458, 100, SUM(2 + 4)});
    LISTS(ahead, point_ahead, directional, spot);
    LISTS(behind, point_behind, directional);
    // A light removed is listed by no camera from the next frame.
    cog_legacy_node_set_light(point_ahead, nullptr);
    PROBE({182, 100, SUM(4 + 8)}, {458, 100, SUM(2 + 4)});
    LISTS(ahead, directional, spot);
}

BODY(culling)

TEST_CHILD(light_culls) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_culling);
}

TEST(each_camera_sees_the_lights_whose_range_reaches_its_view_and_every_directional_light_whatever_shadows_they_ask) {
    struct test_child child;
    SPAWN(light_culls, &child);
    check_child(&child);
}

// ---- hiding a light's node, or a node above it, switches the light off until it is shown again

static void hiding(void) {
    scene = cog_scene_create(cog_world_create());
    cog_legacy_node camera = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_camera(camera, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 255, 255}});
    cog_material material = settled_material(summing_wgsl, 0);
    CHECK(material.id);
    square((cog_legacy_node){}, 0, 0, material);
    // A point light reaching the square, and a directional light under a parent of its own.
    cog_legacy_node point = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_light(point, &(cog_light){.type = COG_LIGHT_POINT, .range = 1000});
    cog_legacy_node parent = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node directional = cog_legacy_node_create(scene, parent);
    cog_legacy_node_set_light(directional, &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .intensity = 2});
    PROBE({AT(0, 0), SUM(1 + 2)});
    LISTS(camera, point, directional);
    cog_legacy_node_set_visible(point, false);
    PROBE({AT(0, 0), SUM(2)});
    LISTS(camera, directional);
    cog_legacy_node_set_visible(parent, false);
    PROBE({AT(0, 0), SUM(0)});
    uint32_t count = 99;
    CHECK(!cog_scene_get_visible_lights(scene, camera, &count));
    CHECK_EQ_UINT(0, count);
    // Shown again, both are back the next frame.
    cog_legacy_node_set_visible(point, true);
    cog_legacy_node_set_visible(parent, true);
    PROBE({AT(0, 0), SUM(1 + 2)});
    LISTS(camera, point, directional);
}

BODY(hiding)

TEST_CHILD(hides) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_hiding);
}

TEST(a_light_on_a_hidden_node_or_under_one_gives_no_light_and_is_not_listed_until_shown_again) {
    struct test_child child;
    SPAWN(hides, &child);
    check_child(&child);
}

// ---- a light's layers: a node outside them is unlit by it

static void layering(void) {
    scene = cog_scene_create(cog_world_create());
    cog_legacy_node camera = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_camera(camera, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .layers = 7,
                                              .clear_color = {0, 0, 255, 255}});
    cog_material material = settled_material(summing_wgsl, 0);
    CHECK(material.id);
    // A point light in layer 1 reaching every node, and a directional light in layer 2.
    cog_legacy_node_set_light(cog_legacy_node_create(scene, (cog_legacy_node){}), &(cog_light){.type = COG_LIGHT_POINT, .range = 1000});
    cog_legacy_node_set_light(cog_legacy_node_create(scene, (cog_legacy_node){}),
                       &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .intensity = 2, .layers = 2});
    for (uint32_t layers = 1; layers <= 4; layers++)
        cog_legacy_node_set_layers(square((cog_legacy_node){}, -240 + 120 * (float)layers, 0, material), layers);
    PROBE({AT(-120, 0), SUM(1)}, {AT(0, 0), SUM(2)}, {AT(120, 0), SUM(3)}, {AT(240, 0), SUM(0)});
}

BODY(layering)

TEST_CHILD(light_layers) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_layering);
}

TEST(a_shader_comparing_node_and_light_layers_leaves_a_node_outside_a_lights_layers_unlit_by_it) {
    struct test_child child;
    SPAWN(light_layers, &child);
    check_child(&child);
}
