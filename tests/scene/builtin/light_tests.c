// Lights, built from entities (api.md, scene; architecture.md, Scene, Lights): a light read back as set, and the visible
// lights of an entity without a camera, stale or of another world, and of a camera before its first update, in this
// process; then, each in a child stepping an offscreen cog_test_run, a shader reading each visible light's fields
// through cog:wgsl/scene with its defaults applied, a spot light on a turned child entity placed and aimed by its world
// transform, lights culled per camera by range and back once in range, a hidden light or a hidden parent switching it
// off, a light's layers leaving entities outside them unlit, and cast_shadows changing nothing the forward pipeline
// draws.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "test.h"

#include <math.h>
#include <stdio.h>

static const cog_vec3 one = {1, 1, 1};

// An entity of world at transform, its zero rotation and scale read as none, a node under parent where node is set,
// carrying light and camera where given, drained at once.
typedef struct made {
    bool node;
    cog_entity parent;
    cog_transform transform;
    const cog_light *light;
    const cog_camera *camera;
} made;

static cog_entity make(cog_world world, made m) {
    cog_component components[4] = {scene_api->transform_component()};
    // A transform's zero rotation and scale read as none.
    cog_quat rotation = m.transform.rotation;
    if (!rotation.x && !rotation.y && !rotation.z && !rotation.w) m.transform.rotation = cog_quat_identity();
    cog_vec3 scale = m.transform.scale;
    if (!scale.x && !scale.y && !scale.z) m.transform.scale = one;
    const void *values[4] = {&m.transform};
    uint32_t count = 1;
    cog_node links = {.parent = m.parent};
    if (m.node) components[count] = scene_api->node_component(), values[count++] = &links;
    if (m.light) components[count] = scene_api->light_component(), values[count++] = m.light;
    if (m.camera) components[count] = scene_api->camera_component(), values[count++] = m.camera;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, count, &entity);
    drain(world, buffer);
    return entity;
}

// ---- a light read back, and the visible lights of what is no camera

// Sets the last error to another call's, so a check sees the next one set it again.
static void other_error(cog_scene scene) {
    CHECK(!scene_api->raycast(scene, (cog_ray){}, 1, nullptr));
}

TEST(a_light_on_an_entity_reads_back_as_set_its_zero_fields_as_given) {
    register_scene_components();
    cog_world world = ecs_api->world_create();
    cog_light light = {.type = COG_LIGHT_SPOT, .color = {1, 0.5f, 0}, .range = 4, .layers = 6, .cast_shadows = true};
    cog_entity entity = make(world, (made){.light = &light});
    light.range = 8;
    const cog_light *got = ecs_api->entity_read(world, entity, scene_api->light_component());
    CHECK(got && got != &light);
    CHECK_EQ_INT(COG_LIGHT_SPOT, got->type);
    CHECK_EQ_FLOAT(0.5, got->color.y, 0);
    CHECK_EQ_FLOAT(4, got->range, 0);
    // Zero fields read as given: their defaults apply where shaders read them.
    CHECK_EQ_FLOAT(0, got->intensity, 0);
    CHECK_EQ_UINT(6, got->layers);
    CHECK(got->cast_shadows);
    put(world, entity, scene_api->light_component(), nullptr);
    CHECK(!ecs_api->entity_read(world, entity, scene_api->light_component()));
    ecs_api->world_destroy(world);
}

TEST(visible_lights_of_an_entity_without_a_camera_stale_or_not_are_null_and_0_and_set_the_last_error) {
    EXPECT_ERROR("scene_api->get_visible_lights: camera has no camera");
    EXPECT_ERROR("scene_api->raycast: hit is NULL");
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity entity = make(world, (made){.light = &(cog_light){}});
    scene_api->update(scene);
    uint32_t count = 7;
    CHECK(!scene_api->get_visible_lights(scene, entity, &count));
    CHECK_EQ_UINT(0, count);
    CHECK_EQ_STR("scene_api->get_visible_lights: camera has no camera", core_api->get_last_error());
    // A camera destroyed is none.
    cog_entity stale = make(world, (made){.camera = &(cog_camera){}});
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &stale, 1);
    drain(world, buffer);
    other_error(scene);
    count = 7;
    CHECK(!scene_api->get_visible_lights(scene, stale, &count));
    CHECK_EQ_UINT(0, count);
    CHECK_EQ_STR("scene_api->get_visible_lights: camera has no camera", core_api->get_last_error());
    // Camera {0} is none, silently.
    other_error(scene);
    count = 7;
    CHECK(!scene_api->get_visible_lights(scene, (cog_entity){}, &count));
    CHECK_EQ_UINT(0, count);
    CHECK_EQ_STR("scene_api->raycast: hit is NULL", core_api->get_last_error());
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(visible_lights_of_a_camera_of_another_world_are_null_and_0_and_set_the_last_error) {
    EXPECT_ERROR("scene_api->get_visible_lights: camera has no camera");
    cog_world world = ecs_api->world_create(), other_world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world), other_scene = scene_api->create(other_world);
    // Past every entity of the scene's world, so no entity of its own has the index.
    make(other_world, (made){});
    cog_entity camera = make(other_world, (made){.camera = &(cog_camera){}});
    scene_api->update(scene);
    uint32_t count = 7;
    CHECK(!scene_api->get_visible_lights(scene, camera, &count));
    CHECK_EQ_UINT(0, count);
    CHECK_EQ_STR("scene_api->get_visible_lights: camera has no camera", core_api->get_last_error());
    scene_api->destroy(scene);
    scene_api->destroy(other_scene);
    ecs_api->world_destroy(world);
    ecs_api->world_destroy(other_world);
}

TEST(a_camera_never_updated_has_no_visible_lights_yet) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity camera = make(world, (made){.camera = &(cog_camera){}});
    make(world, (made){.light = &(cog_light){}});
    uint32_t count = 7;
    CHECK(!scene_api->get_visible_lights(scene, camera, &count));
    CHECK_EQ_UINT(0, count);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

#include "offscreen.h"

// A material of a shader made from wgsl, with an instance component of size bytes, none for 0, settled.
static cog_material settled_material(const char *wgsl, uint32_t size) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
    cog_material material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
                                                                           .shader = shader,
                                                                           .instance_component = size ? sized_component(size) : 0,
                                                                       });
    if (!settle_shader(shader)) return (cog_material){};
    return material;
}

// The vertex stage the test shaders share, passing each entity's instance index on.
#define VERTEX                                                                                                         \
    "#include cog:wgsl/scene\n"                                                                                        \
    "struct Out { @builtin(position) position: vec4f, @location(0) @interpolate(flat) i: u32 }\n"                      \
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"                           \
    "    return Out(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"                             \
    "}\n"

// ---- each visible light's fields, read by a shader, with its defaults applied

// Draws one field of the light its instance component's x indexes, picked by its y, scaled into 0..1.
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
static cog_entity field_squares[6];

// Points each field square at light index.
static void show_light(uint32_t index) {
    for (int i = 0; i < 6; i++) {
        const float instance[4] = {(float)index, (float)i, 0, 0};
        put(scene_world, field_squares[i], sized_component(16), instance);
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
        field_squares[i] = square((cog_entity){}, -250 + 100 * (float)i, 0, material);
        transform_of(scene_world, field_squares[i])->scale = (cog_vec3){60, 60, 1};
    }
    // Lights 0 and 2 are zero-filled but for their type; light 1 is a spot light on a turned child entity. Nodes all,
    // so the lights share a table and keep the order they were made in.
    make(scene_world, (made){.node = true, .light = &(cog_light){.type = COG_LIGHT_POINT}});
    cog_entity parent = make(scene_world, (made){.node = true,
                                                 .transform = {{50, 20, 0},
                                                               cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, (float)(pi / 2)),
                                                               {2, 2, 2}}});
    make(scene_world, (made){.node = true,
                             .parent = parent,
                             .transform = {{0, 0, -10}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, (float)(pi / 4)), one},
                             .light = &(cog_light){
                                 .type = COG_LIGHT_SPOT,
                                 .color = {0.25f, 0.5f, 1},
                                 .intensity = 2,
                                 .range = 20,
                                 .inner_angle = 0.5f,
                                 .outer_angle = 1,
                                 .layers = 6,
                             }});
    make(scene_world, (made){.node = true, .light = &(cog_light){.type = COG_LIGHT_DIRECTIONAL}});
    // The point light at the origin, its entity not moved: white, intensity 1, range 10, 30 and 45 degrees, layers 1,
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
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_reading_fields);
}

TEST(a_shader_reads_each_visible_lights_fields_with_defaults_and_a_spot_on_a_turned_child_where_its_entity_places_it) {
    struct test_child child;
    SPAWN(reads_fields, &child);
    check_child(&child);
}

// ---- the lights each entity shares layers with, summed by a shader

// Draws, in red, the intensities of the lights sharing a layer with its entity, over 16.
static const char summing_wgsl[] =
    "#include cog:wgsl/scene\n"
    "struct Out { @builtin(position) at: vec4f, @location(0) @interpolate(flat) entity: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"
    "    return Out(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    var sum = 0.0;\n"
    "    for (var l = 0u; l < scene.light_count; l++) {\n"
    "        if (lights[l].layers & cog_layers(in.entity)) != 0u { sum += lights[l].intensity; }\n"
    "    }\n"
    "    return vec4f(sum / 16.0, 0.0, 0.0, 1.0);\n"
    "}\n";

// The red a sum of intensities draws, in BGRA order, within one step of rounding.
#define SUM(sum) {0, 0, srgb_byte((sum) / 16.0), 255}, 1

// ---- culled per camera by range, back once in range; directional lights always listed; cast_shadows ignored

// Whether entity is among the count entities of list.
static bool listed(cog_entity entity, const cog_entity *list, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (list[i].index == entity.index && list[i].generation == entity.generation) return true;
    return false;
}

// Checks camera's visible lights are the entities given, in any order.
#define LISTS(camera, ...)                                                                                             \
    do {                                                                                                               \
        const cog_entity expected_[] = {__VA_ARGS__};                                                                  \
        uint32_t count_ = 99;                                                                                          \
        const cog_entity *visible_ = scene_api->get_visible_lights(scene, camera, &count_);                             \
        CHECK_EQ_UINT(sizeof expected_ / sizeof expected_[0], count_);                                                 \
        for (uint32_t i_ = 0; i_ < count_; i_++) CHECK(listed(expected_[i_], visible_, count_));                      \
    } while (0)

// A light of type, intensity and layers 3 at position.
static cog_entity light_at(cog_light_type type, float intensity, cog_vec3 position) {
    return make(scene_world,
                (made){.transform = {position}, .light = &(cog_light){.type = type, .intensity = intensity, .layers = 3}});
}

// Moves entity to position.
static void move(cog_entity entity, cog_vec3 position) {
    ((cog_transform *)ecs_api->entity_write(scene_world, entity, scene_api->transform_component()))->position = position;
}

// The scene over a world of its own.
static void make_bare_scene(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
}

static void culling(void) {
    // Camera ahead looks down -Z and draws layer 1; camera behind, turned to look down +Z, draws layer 2 over it.
    make_bare_scene();
    cog_entity ahead = make(scene_world, (made){.camera = &(cog_camera){.clear_color = {0, 0, 0, 255}}});
    cog_entity behind = make(
        scene_world,
        (made){.transform = {{}, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, (float)pi), one},
               .camera = &(cog_camera){.layers = 2, .order = 1, .keep_color = true}});
    cog_material material = settled_material(summing_wgsl, 0);
    CHECK(material.id);
    // A square 100 ahead of each, each on its camera's left: ahead's at its screen's left, behind's at its right.
    cog_entity seen_ahead = square((cog_entity){}, -80, 0, material);
    *transform_of(scene_world, seen_ahead) = (cog_transform){{-80, 0, -100}, cog_quat_identity(), {40, 40, 1}};
    cog_entity seen_behind = square((cog_entity){}, -80, 0, material);
    *transform_of(scene_world, seen_behind) = (cog_transform){{-80, 0, 100}, cog_quat_identity(), {40, 40, 1}};
    put(scene_world, seen_behind, scene_api->visibility_component(), &(cog_visibility){true, 2});
    // A point light ahead, one behind, a directional light, and a spot light far to the side, its range of 10 short
    // of either view.
    cog_entity point_ahead = light_at(COG_LIGHT_POINT, 1, (cog_vec3){0, 0, -50});
    cog_entity point_behind = light_at(COG_LIGHT_POINT, 2, (cog_vec3){0, 0, 50});
    cog_entity directional = light_at(COG_LIGHT_DIRECTIONAL, 4, (cog_vec3){1000, 1000, 1000});
    cog_entity spot = light_at(COG_LIGHT_SPOT, 8, (cog_vec3){1000, 0, -50});
    PROBE({182, 100, SUM(1 + 4)}, {458, 100, SUM(2 + 4)});
    LISTS(ahead, point_ahead, directional);
    LISTS(behind, point_behind, directional);
    // Moved into range of the camera ahead, the spot light is back the next frame, there only.
    move(spot, (cog_vec3){0, 0, -50});
    PROBE({182, 100, SUM(1 + 4 + 8)}, {458, 100, SUM(2 + 4)});
    LISTS(ahead, point_ahead, directional, spot);
    LISTS(behind, point_behind, directional);
    // Just out of range: its range ends 0.5 short of the left edge of the view ahead at its depth.
    double edge = 50 * tan(pi / 6) * target_width / target_height;
    move(spot, (cog_vec3){(float)-(edge + 10.5 / cos(atan(edge / 50))), 0, -50});
    PROBE({182, 100, SUM(1 + 4)});
    LISTS(ahead, point_ahead, directional);
    move(spot, (cog_vec3){(float)-(edge + 9.5 / cos(atan(edge / 50))), 0, -50});
    PROBE({182, 100, SUM(1 + 4 + 8)});
    LISTS(ahead, point_ahead, directional, spot);
    // Every light asking for shadows: the forward pipeline draws and lists the same.
    for (const cog_entity *light = (const cog_entity[]){point_ahead, point_behind, directional, spot, {}}; light->index;
         light++)
        ((cog_light *)ecs_api->entity_write(scene_world, *light, scene_api->light_component()))->cast_shadows = true;
    PROBE({182, 100, SUM(1 + 4 + 8)}, {458, 100, SUM(2 + 4)});
    LISTS(ahead, point_ahead, directional, spot);
    LISTS(behind, point_behind, directional);
    // A light removed is listed by no camera from the next frame.
    put(scene_world, point_ahead, scene_api->light_component(), nullptr);
    PROBE({182, 100, SUM(4 + 8)}, {458, 100, SUM(2 + 4)});
    LISTS(ahead, directional, spot);
}

BODY(culling)

TEST_CHILD(light_culls) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_culling);
}

TEST(each_camera_sees_the_lights_whose_range_reaches_its_view_and_every_directional_light_whatever_shadows_they_ask) {
    struct test_child child;
    SPAWN(light_culls, &child);
    check_child(&child);
}

// ---- hiding a light's entity, or a node above it, switches the light off until it is shown again

// Shows or hides entity.
static void show(cog_entity entity, bool visible) {
    put(scene_world, entity, scene_api->visibility_component(), &(cog_visibility){.visible = visible, .layers = 1});
}

static void hiding(void) {
    make_bare_scene();
    cog_entity camera = make(scene_world, (made){.camera = &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC,
                                                                          .clear_color = {0, 0, 255, 255}}});
    cog_material material = settled_material(summing_wgsl, 0);
    CHECK(material.id);
    square((cog_entity){}, 0, 0, material);
    // A point light reaching the square, and a directional light under a parent of its own.
    cog_entity point = make(scene_world, (made){.light = &(cog_light){.type = COG_LIGHT_POINT, .range = 1000}});
    cog_entity parent = make(scene_world, (made){.node = true});
    cog_entity directional =
        make(scene_world,
             (made){.node = true, .parent = parent, .light = &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .intensity = 2}});
    PROBE({AT(0, 0), SUM(1 + 2)});
    LISTS(camera, point, directional);
    show(point, false);
    PROBE({AT(0, 0), SUM(2)});
    LISTS(camera, directional);
    // Hiding the parent switches its child's light off.
    show(parent, false);
    PROBE({AT(0, 0), SUM(0)});
    uint32_t count = 99;
    CHECK(!scene_api->get_visible_lights(scene, camera, &count));
    CHECK_EQ_UINT(0, count);
    // Shown again, both are back the next frame.
    show(point, true);
    show(parent, true);
    PROBE({AT(0, 0), SUM(1 + 2)});
    LISTS(camera, point, directional);
}

BODY(hiding)

TEST_CHILD(hides) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_hiding);
}

TEST(a_light_on_a_hidden_entity_or_under_a_hidden_parent_gives_no_light_and_is_not_listed_until_shown_again) {
    struct test_child child;
    SPAWN(hides, &child);
    check_child(&child);
}

// ---- a light's layers: an entity outside them is unlit by it

static void layering(void) {
    make_bare_scene();
    make(scene_world, (made){.camera = &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC,
                                                     .layers = 7,
                                                     .clear_color = {0, 0, 255, 255}}});
    cog_material material = settled_material(summing_wgsl, 0);
    CHECK(material.id);
    // A point light in layer 1 reaching every entity, and a directional light in layer 2.
    make(scene_world, (made){.light = &(cog_light){.type = COG_LIGHT_POINT, .range = 1000}});
    make(scene_world, (made){.light = &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .intensity = 2, .layers = 2}});
    for (uint32_t layers = 1; layers <= 4; layers++)
        put(scene_world, square((cog_entity){}, -240 + 120 * (float)layers, 0, material), scene_api->visibility_component(),
            &(cog_visibility){true, layers});
    PROBE({AT(-120, 0), SUM(1)}, {AT(0, 0), SUM(2)}, {AT(120, 0), SUM(3)}, {AT(240, 0), SUM(0)});
}

BODY(layering)

TEST_CHILD(light_layers) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_layering);
}

TEST(a_shader_comparing_entity_and_light_layers_leaves_an_entity_outside_a_lights_layers_unlit_by_it) {
    struct test_child child;
    SPAWN(light_layers, &child);
    check_child(&child);
}
