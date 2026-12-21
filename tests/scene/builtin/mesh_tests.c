// Meshes of any layout (api.md, scene and Resources; architecture.md, Scene, Meshes, and Resources): creates and
// updates refused, stale handles and handle 0, in this process; then, each in a child stepping an offscreen
// cog_test_run, mixed formats at skipped locations and all 16 locations drawn through a test material outputting each
// attribute, 16-bit and 32-bit indices drawing the triangles an unindexed mesh draws, bounds from positions in float,
// half-float and normalized formats, updates from the update and from a background job, a managed mesh whose updates
// wait for its loader's data while it loads and reloads, and the built-in meshes' bounds, faces and attributes, read
// back at probe pixels.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const cog_mesh_layout position_only = {{COG_GFX_VERTEX_FLOAT32X3}};

static const float triangle[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};

// ---- refused, with no device

TEST(a_mesh_of_vertices_that_are_not_whole_strides_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->mesh_create: vertices.size is no whole number of vertices");
    cog_bytes short_one = {triangle, sizeof triangle - 4};
    CHECK_EQ_UINT(0, scene_api->mesh_create(core_api->new_resource_id(), position_only, short_one, (cog_bytes){}).id);
    CHECK_EQ_STR("scene_api->mesh_create: vertices.size is no whole number of vertices", core_api->get_last_error());
}

TEST(an_update_of_vertices_not_whole_strides_or_indices_not_in_threes_or_past_the_last_vertex_sets_the_last_error) {
    EXPECT_ERROR("scene_api->mesh_update: vertices.size is no whole number of vertices");
    EXPECT_ERROR("scene_api->mesh_update: indices are no whole number of triangles");
    EXPECT_ERROR("scene_api->mesh_update: indices[1] is 3, past the 3 vertices");
    EXPECT_ERROR("scene_api->mesh_update: vertices is empty");
    cog_mesh mesh = scene_api->mesh_create(core_api->new_resource_id(), position_only, COG_BYTES(triangle), (cog_bytes){});
    CHECK(mesh.id != 0);
    scene_api->mesh_update(mesh, (cog_bytes){triangle, sizeof triangle - 4}, (cog_bytes){});
    CHECK_EQ_STR("scene_api->mesh_update: vertices.size is no whole number of vertices", core_api->get_last_error());
    const uint32_t two[] = {0, 1}, past[] = {0, 3, 1};
    scene_api->mesh_update(mesh, COG_BYTES(triangle), COG_BYTES(two));
    CHECK_EQ_STR("scene_api->mesh_update: indices are no whole number of triangles", core_api->get_last_error());
    scene_api->mesh_update(mesh, COG_BYTES(triangle), COG_BYTES(past));
    CHECK_EQ_STR("scene_api->mesh_update: indices[1] is 3, past the 3 vertices", core_api->get_last_error());
    scene_api->mesh_update(mesh, (cog_bytes){}, (cog_bytes){});
    CHECK_EQ_STR("scene_api->mesh_update: vertices is empty", core_api->get_last_error());
    scene_api->mesh_destroy(mesh);
}

TEST(a_stale_mesh_in_update_or_get_bounds_changes_nothing_and_is_logged_and_0_is_ignored_silently) {
    EXPECT_ERROR("scene_api->mesh_update: resource 0x");
    EXPECT_ERROR("scene_api->mesh_get_bounds: resource 0x");
    cog_mesh stale = scene_api->mesh_create(core_api->new_resource_id(), position_only, COG_BYTES(triangle), (cog_bytes){});
    scene_api->mesh_destroy(stale);
    scene_api->mesh_update(stale, COG_BYTES(triangle), (cog_bytes){});
    CHECK(strstr(core_api->get_last_error(), "scene_api->mesh_update: resource 0x") && strstr(core_api->get_last_error(), " is stale"));
    cog_box bounds = scene_api->mesh_get_bounds(stale);
    CHECK_EQ_FLOAT(0, bounds.min.x, 0);
    CHECK_EQ_FLOAT(0, bounds.max.x, 0);
    // Handle 0: nothing, and nothing logged.
    char last[256];
    snprintf(last, sizeof last, "%s", core_api->get_last_error());
    scene_api->mesh_update((cog_mesh){}, COG_BYTES(triangle), (cog_bytes){});
    bounds = scene_api->mesh_get_bounds((cog_mesh){});
    CHECK_EQ_FLOAT(0, bounds.max.y, 0);
    CHECK_EQ_STR(last, core_api->get_last_error());
}

TEST(the_built_in_meshes_are_there_with_nothing_loaded) {
    static const char *const ids[] = {"cog:meshes/quad", "cog:meshes/plane", "cog:meshes/cube", "cog:meshes/sphere"};
    for (int i = 0; i < 4; i++) {
        CHECK(scene_api->mesh_get(ids[i]).id != 0);
        CHECK_EQ_UINT(scene_api->mesh_get(ids[i]).id, core_api->resource_id(ids[i]).id);
    }
}

// ---- drawn offscreen, read back at probe pixels

#include "offscreen.h"

// An entity picks which attribute a test material outputs by its instance component: a u32.
static cog_entity pick(cog_mesh mesh, cog_material material, float x, float y, float size, uint32_t which) {
    const cog_transform transform = {{x, y, 0}, cog_quat_identity(), {size, size, size}};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                               scene_api->material_component(), sized_component(4)},
                       (const void *const[]){&transform, &mesh, &material, &which}, 4);
}

// A material of a test shader's source, reading a u32 instance component, settled.
static cog_material settled_material(const char *source) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), source, nullptr, 0);
    cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader,
                                                                        .instance_component = sized_component(4)});
    settle_shader(shader);
    return material;
}

// Steps until mesh is ready to draw: false if the engine quits first.
static bool step_until_ready(cog_mesh mesh) {
    while (!scene_mesh_ready(mesh, "test"))
        if (!platform_api->test_step()) return false;
    return true;
}

// The bytes a BGRA sRGB target holds for a linear colour: sRGB-encoded R, G and B, and alpha as it is, each within
// tolerance.
static probe_point colour_at(int32_t x, int32_t y, cog_vec4 c, uint8_t tolerance) {
    return (probe_point){x, y, {srgb_byte(c.z), srgb_byte(c.y), srgb_byte(c.x), (uint8_t)lround(c.w * 255)}, tolerance};
}

static void check_box(cog_box box, cog_vec3 min, cog_vec3 max, float within) {
    CHECK_EQ_FLOAT(min.x, box.min.x, within);
    CHECK_EQ_FLOAT(min.y, box.min.y, within);
    CHECK_EQ_FLOAT(min.z, box.min.z, within);
    CHECK_EQ_FLOAT(max.x, box.max.x, within);
    CHECK_EQ_FLOAT(max.y, box.max.y, within);
    CHECK_EQ_FLOAT(max.z, box.max.z, within);
}

// The square of side 1 in the XY plane, centred, as two triangles' corners: the order each mesh below lays it out.
static const float square_x[] = {-0.5f, 0.5f, 0.5f, -0.5f, 0.5f, -0.5f};
static const float square_y[] = {-0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f};

// ---- mixed formats at skipped locations

// FLOAT32X3, SNORM16X4, FLOAT32X2 and, past location 3, UNORM8X4 at location 4.
typedef struct mixed_vertex {
    float position[3];
    int16_t normal[4];
    float uv[2];
    uint8_t color[4];
} mixed_vertex;

static_assert(sizeof(mixed_vertex) == 32);

static const cog_mesh_layout mixed_layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_SNORM16X4,
                                              COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_NONE, COG_GFX_VERTEX_UNORM8X4}};

static const char mixed_wgsl[] =
    "#include cog:wgsl/scene\n"
    "struct Pick { which: u32 }\n"
    "@group(0) @binding(2) var<storage> instances: array<Pick>;\n"
    "struct In {\n"
    "    @location(0) position: vec3f,\n"
    "    @location(1) normal: vec4f,\n"
    "    @location(2) uv: vec2f,\n"
    "    @location(4) color: vec4f,\n"
    "}\n"
    "struct Out { @builtin(position) at: vec4f, @location(0) @interpolate(flat) c: vec4f }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, v: In) -> Out {\n"
    "    var c = v.color;\n"
    "    if instances[cog_slot(i)].which == 1u { c = v.normal * 0.5 + 0.5; }\n"
    "    if instances[cog_slot(i)].which == 2u { c = vec4f(v.uv, 0.0, 1.0); }\n"
    "    let at = scene.projection * scene.view * cog_world(i) * vec4f(v.position, 1.0);\n"
    "    return Out(at, c);\n"
    "}\n"
    "@fragment fn fs_color(o: Out) -> @location(0) vec4f { return o.c; }\n";

static void drawing_mixed_formats(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    mixed_vertex vertices[6];
    for (int i = 0; i < 6; i++)
        vertices[i] = (mixed_vertex){{square_x[i], square_y[i], 0}, {-32767, 0, 16384, 32767}, {0.25f, 0.75f},
                                     {51, 102, 153, 204}};
    cog_mesh mesh = scene_api->mesh_create(core_api->new_resource_id(), mixed_layout, COG_BYTES(vertices), (cog_bytes){});
    cog_material material = settled_material(mixed_wgsl);
    pick(mesh, material, -200, 0, 100, 0);
    pick(mesh, material, 0, 0, 100, 1);
    pick(mesh, material, 200, 0, 100, 2);
    CHECK(step_until_ready(mesh));
    PROBE(colour_at(AT(-200, 0), (cog_vec4){0.2f, 0.4f, 0.6f, 0.8f}, 1),
          colour_at(AT(0, 0), (cog_vec4){0, 0.5f, 16384 / 32767.0f * 0.5f + 0.5f, 1}, 1),
          colour_at(AT(200, 0), (cog_vec4){0.25f, 0.75f, 0, 1}, 1), {AT(100, 0), BLACK});
}

BODY(drawing_mixed_formats)

TEST_CHILD(draws_mixed_formats) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_mixed_formats);
}

TEST(a_mesh_of_mixed_formats_skipping_a_location_draws_each_attributes_values) {
    struct test_child child;
    SPAWN(draws_mixed_formats, &child);
    check_child(&child);
}

// ---- all 16 locations

// Each location's format, and its offset as the layout implies it: each attribute aligned to its size up to 4 bytes.
static const cog_mesh_layout every_location = {{
    COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_SNORM8X4,  COG_GFX_VERTEX_UNORM8X2,  COG_GFX_VERTEX_FLOAT16X2,
    COG_GFX_VERTEX_SNORM8X2,  COG_GFX_VERTEX_UNORM16X4, COG_GFX_VERTEX_UINT8X2,   COG_GFX_VERTEX_SNORM16X2,
    COG_GFX_VERTEX_SINT8X4,   COG_GFX_VERTEX_UINT16X2,  COG_GFX_VERTEX_FLOAT32,   COG_GFX_VERTEX_SINT16X4,
    COG_GFX_VERTEX_UINT32X2,  COG_GFX_VERTEX_UNORM10_10_10_2, COG_GFX_VERTEX_FLOAT16X4, COG_GFX_VERTEX_SINT32,
}};
static const uint32_t every_offset[16] = {0, 12, 16, 20, 24, 28, 36, 40, 44, 48, 52, 56, 64, 72, 76, 84};
constexpr uint32_t every_stride = 88;

// Each location's bytes but the position's, and the colour the shader makes of them.
static const int8_t snorm8x4[] = {-127, 0, 64, 127};
static const uint8_t unorm8x2[] = {51, 204};
static const uint16_t float16x2[] = {0x3400, 0x3a00}; // 0.25, 0.75
static const int8_t snorm8x2[] = {-64, 32};
static const uint16_t unorm16x4[] = {0, 13107, 32768, 65535};
static const uint8_t uint8x2[] = {51, 153};
static const int16_t snorm16x2[] = {-16384, 8192};
static const int8_t sint8x4[] = {-128, -1, 50, 127};
static const uint16_t uint16x2[] = {13107, 52428};
static const float float32 = 0.3f;
static const int16_t sint16x4[] = {-32768, -19661, 0, 32767};
static const uint32_t uint32x2[] = {100, 900};
static const uint32_t packed = 205u | 512u << 10 | 818u << 20 | 2u << 30;
static const uint16_t float16x4[] = {0x3000, 0x3800, 0x3b00, 0x3c00}; // 0.125, 0.5, 0.875, 1
static const int32_t sint32 = -500;

static const struct {
    const void *bytes;
    size_t size;
} every_value[16] = {
    {},
    {snorm8x4, sizeof snorm8x4},   {unorm8x2, sizeof unorm8x2},   {float16x2, sizeof float16x2},
    {snorm8x2, sizeof snorm8x2},   {unorm16x4, sizeof unorm16x4}, {uint8x2, sizeof uint8x2},
    {snorm16x2, sizeof snorm16x2}, {sint8x4, sizeof sint8x4},     {uint16x2, sizeof uint16x2},
    {&float32, sizeof float32},    {sint16x4, sizeof sint16x4},   {uint32x2, sizeof uint32x2},
    {&packed, sizeof packed},      {float16x4, sizeof float16x4}, {&sint32, sizeof sint32},
};

static cog_vec4 every_colour(uint32_t location) {
    switch (location) {
    case 1: return (cog_vec4){0, 0.5f, 64 / 127.0f * 0.5f + 0.5f, 1};
    case 2: return (cog_vec4){0.2f, 0.8f, 0, 1};
    case 3: return (cog_vec4){0.25f, 0.75f, 0, 1};
    case 4: return (cog_vec4){-64 / 127.0f * 0.5f + 0.5f, 32 / 127.0f * 0.5f + 0.5f, 0, 1};
    case 5: return (cog_vec4){0, 0.2f, 32768 / 65535.0f, 1};
    case 6: return (cog_vec4){0.2f, 0.6f, 0, 1};
    case 7: return (cog_vec4){-16384 / 32767.0f * 0.5f + 0.5f, 8192 / 32767.0f * 0.5f + 0.5f, 0, 1};
    case 8: return (cog_vec4){0, 127 / 255.0f, 178 / 255.0f, 1};
    case 9: return (cog_vec4){0.2f, 0.8f, 0, 1};
    case 10: return (cog_vec4){0.3f, 0, 0, 1};
    case 11: return (cog_vec4){0, 13107 / 65535.0f, 32768 / 65535.0f, 1};
    case 12: return (cog_vec4){0.1f, 0.9f, 0, 1};
    case 13: return (cog_vec4){205 / 1023.0f, 512 / 1023.0f, 818 / 1023.0f, 2 / 3.0f};
    case 14: return (cog_vec4){0.125f, 0.5f, 0.875f, 1};
    case 15: return (cog_vec4){0.25f, 0, 0, 1};
    }
    return (cog_vec4){};
}

static const char every_wgsl[] =
    "#include cog:wgsl/scene\n"
    "struct Pick { which: u32 }\n"
    "@group(0) @binding(2) var<storage> instances: array<Pick>;\n"
    "struct In {\n"
    "    @location(0) position: vec3f, @location(1) a1: vec4f, @location(2) a2: vec2f, @location(3) a3: vec2f,\n"
    "    @location(4) a4: vec2f, @location(5) a5: vec4f, @location(6) a6: vec2<u32>, @location(7) a7: vec2f,\n"
    "    @location(8) a8: vec4<i32>, @location(9) a9: vec2<u32>, @location(10) a10: f32,\n"
    "    @location(11) a11: vec4<i32>, @location(12) a12: vec2<u32>, @location(13) a13: vec4f,\n"
    "    @location(14) a14: vec4f, @location(15) a15: i32,\n"
    "}\n"
    "struct Out { @builtin(position) at: vec4f, @location(0) @interpolate(flat) c: vec4f }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, v: In) -> Out {\n"
    "    var c = vec4f(0.0);\n"
    "    switch instances[cog_slot(i)].which {\n"
    "        case 1u: { c = v.a1 * 0.5 + 0.5; }\n"
    "        case 2u: { c = vec4f(v.a2, 0.0, 1.0); }\n"
    "        case 3u: { c = vec4f(v.a3, 0.0, 1.0); }\n"
    "        case 4u: { c = vec4f(v.a4 * 0.5 + 0.5, 0.0, 1.0); }\n"
    "        case 5u: { c = v.a5; }\n"
    "        case 6u: { c = vec4f(vec2f(v.a6) / 255.0, 0.0, 1.0); }\n"
    "        case 7u: { c = vec4f(v.a7 * 0.5 + 0.5, 0.0, 1.0); }\n"
    "        case 8u: { c = (vec4f(v.a8) + 128.0) / 255.0; }\n"
    "        case 9u: { c = vec4f(vec2f(v.a9) / 65535.0, 0.0, 1.0); }\n"
    "        case 10u: { c = vec4f(v.a10, 0.0, 0.0, 1.0); }\n"
    "        case 11u: { c = (vec4f(v.a11) + 32768.0) / 65535.0; }\n"
    "        case 12u: { c = vec4f(vec2f(v.a12) / 1000.0, 0.0, 1.0); }\n"
    "        case 13u: { c = v.a13; }\n"
    "        case 14u: { c = v.a14; }\n"
    "        case 15u: { c = vec4f((f32(v.a15) + 1000.0) / 2000.0, 0.0, 0.0, 1.0); }\n"
    "        default: {}\n"
    "    }\n"
    "    let at = scene.projection * scene.view * cog_world(i) * vec4f(v.position, 1.0);\n"
    "    return Out(at, c);\n"
    "}\n"
    "@fragment fn fs_color(o: Out) -> @location(0) vec4f { return o.c; }\n";

static void drawing_every_location(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    uint8_t vertices[6][every_stride] = {};
    for (int i = 0; i < 6; i++) {
        float position[3] = {square_x[i], square_y[i], 0};
        memcpy(vertices[i], position, sizeof position);
        for (int location = 1; location < 16; location++)
            memcpy(vertices[i] + every_offset[location], every_value[location].bytes, every_value[location].size);
    }
    cog_mesh mesh = scene_api->mesh_create(core_api->new_resource_id(), every_location, COG_BYTES(vertices), (cog_bytes){});
    cog_material material = settled_material(every_wgsl);
    for (uint32_t location = 1; location < 16; location++)
        pick(mesh, material, -320 + 40.0f * (float)location, 0, 30, location);
    CHECK(step_until_ready(mesh));
    CHECK_EQ_UINT(every_stride, scene_mesh_ready(mesh, "test")->stride);
    probe_point points[15];
    for (uint32_t location = 1; location < 16; location++)
        points[location - 1] = colour_at(AT(-320 + 40 * (int32_t)location, 0), every_colour(location), 1);
    CHECK(probe_check(points, 15, __FILE__, __LINE__));
}

BODY(drawing_every_location)

TEST_CHILD(draws_every_location) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_every_location);
}

TEST(a_mesh_using_all_16_locations_in_every_kind_of_format_draws_each_attributes_values) {
    struct test_child child;
    SPAWN(draws_every_location, &child);
    check_child(&child);
}

// ---- 16-bit and 32-bit indices, and none

// Positions of enough vertices that indices need 32 bits, all at the origin but those the squares use.
constexpr uint32_t many = 65537;
static float positions[many * 3];

// A square of side 1 centred at (x, 0) in its entity, its four corners at the end of count positions, indexed: its
// positions and indices into the arrays given.
static void square_at(float x, uint32_t count, float *vertices, uint32_t *indices) {
    static const float corner_x[] = {-0.5f, 0.5f, 0.5f, -0.5f}, corner_y[] = {-0.5f, -0.5f, 0.5f, 0.5f};
    static const uint8_t corners[] = {0, 1, 2, 0, 2, 3};
    memset(vertices, 0, count * 3 * sizeof *vertices);
    uint32_t first = count - 4;
    for (uint32_t i = 0; i < 4; i++) {
        vertices[(first + i) * 3] = x + corner_x[i];
        vertices[(first + i) * 3 + 1] = corner_y[i];
    }
    for (int i = 0; i < 6; i++) indices[i] = first + corners[i];
}

// A mesh of the first count of positions whose last four are the square's corners, indexed as its two triangles.
static cog_mesh square_ending(uint32_t count) {
    uint32_t indices[6];
    square_at(0, count, positions, indices);
    return scene_api->mesh_create(core_api->new_resource_id(), position_only, (cog_bytes){positions, count * 3 * sizeof(float)},
                           COG_BYTES(indices));
}

static void drawing_index_sizes(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material unlit = scene_api->material_create(core_api->new_resource_id(),
                                             &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
    cog_mesh narrow = square_ending(many - 1), wide = square_ending(many);
    float unindexed[18];
    for (int i = 0; i < 6; i++) {
        unindexed[i * 3] = square_x[i];
        unindexed[i * 3 + 1] = square_y[i];
        unindexed[i * 3 + 2] = 0;
    }
    cog_mesh none = scene_api->mesh_create(core_api->new_resource_id(), position_only, COG_BYTES(unindexed), (cog_bytes){});
    pick(narrow, unlit, -200, 0, 100, 0);
    pick(wide, unlit, 0, 0, 100, 0);
    pick(none, unlit, 200, 0, 100, 0);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    CHECK(step_until_ready(narrow) && step_until_ready(wide) && step_until_ready(none));
    // The highest index 65535 fits 16 bits, 65536 does not.
    CHECK_EQ_INT(COG_GFX_INDEX_U16, scene_mesh_ready(narrow, "test")->index_format);
    CHECK_EQ_INT(COG_GFX_INDEX_U32, scene_mesh_ready(wide, "test")->index_format);
    CHECK_EQ_UINT(6, scene_mesh_ready(narrow, "test")->index_count);
    CHECK_EQ_UINT(0, scene_mesh_ready(none, "test")->index_count);
    // Each square's centre, a corner in each of its triangles, and outside it.
    PROBE({AT(-200, 0), WHITE}, {AT(-160, 40), WHITE}, {AT(-240, -40), WHITE}, {AT(-200, 60), BLUE},
          {AT(0, 0), WHITE}, {AT(40, 40), WHITE}, {AT(-40, -40), WHITE}, {AT(0, 60), BLUE}, {AT(200, 0), WHITE},
          {AT(240, 40), WHITE}, {AT(160, -40), WHITE}, {AT(200, 60), BLUE}, {AT(100, 0), BLUE});
}

BODY(drawing_index_sizes)

TEST_CHILD(draws_index_sizes) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_index_sizes);
}

TEST(indices_that_all_fit_are_kept_as_16_bit_and_one_over_65535_makes_them_32_bit_and_both_draw_as_unindexed_does) {
    struct test_child child;
    SPAWN(draws_index_sizes, &child);
    check_child(&child);
}

// ---- bounds from positions in float, half-float and normalized formats

static void bounding(void) {
    const float f32x3[] = {-1, 2, 3, 4, -5, 6, 0, 0, -7};
    const uint16_t f16x4[] = {0xb800, 0x4000, 0x3400, 0x3c00, 0x3e00, 0xbc00, 0xc200, 0x3c00}; // -0.5 2 0.25, 1.5 -1 -3
    const int16_t s16x4[] = {-32767, 16384, 0, 0, 32767, -32768, 8192, 0};
    const uint8_t u8x4[] = {0, 51, 255, 0, 102, 0, 0, 0};
    const float f32x2[] = {1, 2, 3, -4};
    cog_mesh meshes[] = {
        scene_api->mesh_create(core_api->new_resource_id(), position_only, COG_BYTES(f32x3), (cog_bytes){}),
        scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT16X4}}, COG_BYTES(f16x4),
                        (cog_bytes){}),
        scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_SNORM16X4}}, COG_BYTES(s16x4),
                        (cog_bytes){}),
        scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_UNORM8X4}}, COG_BYTES(u8x4),
                        (cog_bytes){}),
        scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X2}}, COG_BYTES(f32x2),
                        (cog_bytes){}),
    };
    // Empty until ready.
    check_box(scene_api->mesh_get_bounds(meshes[0]), (cog_vec3){}, (cog_vec3){}, 0);
    for (int i = 0; i < 5; i++) CHECK(step_until_ready(meshes[i]));
    check_box(scene_api->mesh_get_bounds(meshes[0]), (cog_vec3){-1, -5, -7}, (cog_vec3){4, 2, 6}, 0);
    check_box(scene_api->mesh_get_bounds(meshes[1]), (cog_vec3){-0.5f, -1, -3}, (cog_vec3){1.5f, 2, 0.25f}, 0);
    // -32768 reads -1, as -32767 does.
    check_box(scene_api->mesh_get_bounds(meshes[2]), (cog_vec3){-1, -1, 0}, (cog_vec3){1, 16384 / 32767.0f, 8192 / 32767.0f},
              1e-6f);
    check_box(scene_api->mesh_get_bounds(meshes[3]), (cog_vec3){0, 0, 0}, (cog_vec3){0.4f, 0.2f, 1}, 1e-6f);
    check_box(scene_api->mesh_get_bounds(meshes[4]), (cog_vec3){1, -4, 0}, (cog_vec3){3, 2, 0}, 0);
}

BODY(bounding)

TEST_CHILD(bounds) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_bounding);
}

TEST(get_bounds_gives_the_box_around_the_positions_in_float_half_float_and_normalized_formats) {
    struct test_child child;
    SPAWN(bounds, &child);
    check_child(&child);
}

// ---- updates

static cog_mesh updated;

// Moves the square 2 sizes right, from a background job's item.
static bool update_in_the_background(void *, uint32_t) {
    float vertices[12];
    uint32_t indices[6];
    square_at(2, 4, vertices, indices);
    scene_api->mesh_update(updated, COG_BYTES(vertices), COG_BYTES(indices));
    return true;
}

static void updating(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material unlit = scene_api->material_create(core_api->new_resource_id(),
                                             &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
    float vertices[12];
    uint32_t indices[6];
    square_at(-2, 4, vertices, indices);
    updated = scene_api->mesh_create(core_api->new_resource_id(), position_only, COG_BYTES(vertices), COG_BYTES(indices));
    cog_entity entity = pick(updated, unlit, 0, 0, 100, 0);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    CHECK(step_until_ready(updated));
    PROBE({AT(-200, 0), WHITE}, {AT(0, 0), BLUE}, {AT(200, 0), BLUE});
    check_box(scene_api->mesh_get_bounds(updated), (cog_vec3){-2.5f, -0.5f, 0}, (cog_vec3){-1.5f, 0.5f, 0}, 0);
    CHECK_EQ_INT(COG_GFX_INDEX_U16, scene_mesh_ready(updated, "test")->index_format);
    // More vertices than 16 bits index, the square in the middle.
    square_at(0, many, positions, indices);
    scene_api->mesh_update(updated, (cog_bytes){positions, sizeof positions}, COG_BYTES(indices));
    PROBE({AT(-200, 0), BLUE}, {AT(0, 0), WHITE}, {AT(40, -40), WHITE}, {AT(200, 0), BLUE});
    CHECK_EQ_UINT(updated.id, mesh_of(scene_world, entity).id);
    const scene_mesh *drawn = scene_mesh_ready(updated, "test");
    CHECK_EQ_INT(COG_GFX_INDEX_U32, drawn->index_format);
    CHECK_EQ_UINT(many, drawn->vertex_count);
    // The other vertices are all at the origin.
    check_box(scene_api->mesh_get_bounds(updated), (cog_vec3){-0.5f, -0.5f, 0}, (cog_vec3){0.5f, 0.5f, 0}, 0);
    // Wrong data changes nothing.
    const uint32_t past[] = {0, 1, 4};
    scene_api->mesh_update(updated, COG_BYTES(vertices), COG_BYTES(past));
    CHECK_EQ_STR("scene_api->mesh_update: indices[2] is 4, past the 4 vertices", core_api->get_last_error());
    scene_api->mesh_update(updated, (cog_bytes){vertices, 8}, (cog_bytes){});
    CHECK_EQ_STR("scene_api->mesh_update: vertices.size is no whole number of vertices", core_api->get_last_error());
    PROBE({AT(-200, 0), BLUE}, {AT(0, 0), WHITE}, {AT(200, 0), BLUE});
    CHECK_EQ_UINT(many, scene_mesh_ready(updated, "test")->vertex_count);
    // From a background job's item: drawn once uploaded.
    cog_job job = core_api->job_run(update_in_the_background, nullptr, 1, COG_JOB_BACKGROUND);
    while (!core_api->job_is_done(job)) CHECK(platform_api->test_step());
    core_api->job_release(job);
    PROBE({AT(-200, 0), BLUE}, {AT(0, 0), BLUE}, {AT(200, 0), WHITE});
    check_box(scene_api->mesh_get_bounds(updated), (cog_vec3){1.5f, -0.5f, 0}, (cog_vec3){2.5f, 0.5f, 0}, 0);
    CHECK_EQ_INT(COG_GFX_INDEX_U16, scene_mesh_ready(updated, "test")->index_format);
}

BODY(updating)

TEST_CHILD(updates) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_updating);
}

TEST(an_update_with_new_counts_changes_what_draws_the_bounds_and_the_index_size_and_one_from_a_background_job_draws) {
    struct test_child child;
    SPAWN(updates, &child);
    CHECK(strstr(child.output, "scene_api->mesh_update: indices[2] is 4, past the 4 vertices"));
    CHECK(strstr(child.output, "scene_api->mesh_update: vertices.size is no whole number of vertices"));
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- a managed mesh: its handle, its updates held while it loads and reloads, and its unload

#include "gfx/served.h"

static const char managed[] = "held/managed.mesh";

// Steps until the read of managed is held, then answers it.
static bool release_managed(void) {
    while (!held_count())
        if (!platform_api->test_step()) return false;
    answer_held();
    return true;
}

// The handle each load of managed created into.
static uint64_t created;

// Its loader's square, at the left, at every load.
static void load_managed(void *, cog_resource res, const char *, cog_bytes, bool) {
    float vertices[12];
    uint32_t indices[6];
    square_at(-2, 4, vertices, indices);
    created = scene_api->mesh_create(res, position_only, COG_BYTES(vertices), COG_BYTES(indices)).id;
}

// Updates mesh to a square at x.
static void move_mesh_to(cog_mesh mesh, float x) {
    float vertices[12];
    uint32_t indices[6];
    square_at(x, 4, vertices, indices);
    scene_api->mesh_update(mesh, COG_BYTES(vertices), COG_BYTES(indices));
}

static void managing(void) {
    serve(FILES({managed, "mesh"}), true);
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material unlit = scene_api->material_create(core_api->new_resource_id(),
                                             &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
    // Given to an entity before it is ready: nothing drawn, nothing logged.
    cog_mesh mesh = scene_api->mesh_get(managed);
    CHECK(mesh.id != 0);
    pick(mesh, unlit, 0, 0, 100, 0);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    PROBE({AT(-200, 0), BLUE}, {AT(0, 0), BLUE}, {AT(200, 0), BLUE});
    // Updates while it loads: held, and made after its loader's data, in order.
    move_mesh_to(mesh, 0);
    move_mesh_to(mesh, 2);
    CHECK(release_managed());
    while (core_api->get_resource_state(managed) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(managed));
    CHECK_EQ_UINT(mesh.id, created);
    PROBE({AT(-200, 0), BLUE}, {AT(0, 0), BLUE}, {AT(200, 0), WHITE});
    // Lost, as with the device, and reloading: the update waits for the reload's data.
    core_api->resource_lost(mesh.id, core_api->resource_object(mesh.id, &scene_mesh_resource, "test", nullptr, nullptr));
    core_api->resource_reload(managed);
    move_mesh_to(mesh, 0);
    CHECK(release_managed());
    while (core_api->get_resource_state(managed) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    PROBE({AT(-200, 0), BLUE}, {AT(0, 0), WHITE}, {AT(200, 0), BLUE});
    // Unloaded: gone, drawing nothing, its handle kept.
    core_api->resources_unload((const char *const[]){managed}, 1);
    PROBE({AT(-200, 0), BLUE}, {AT(0, 0), BLUE}, {AT(200, 0), BLUE});
    CHECK_EQ_UINT(mesh.id, scene_api->mesh_get(managed).id);
    CHECK(release_managed());
    while (core_api->get_resource_state(managed) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    PROBE({AT(-200, 0), WHITE}, {AT(0, 0), BLUE}, {AT(200, 0), BLUE});
}

BODY(managing)

TEST_CHILD(mesh_manages) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_plugin_register_loader("held/*.mesh", true, load_managed, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_managing);
}

TEST(a_managed_mesh_is_in_its_ids_handle_holds_updates_while_it_loads_and_reloads_and_goes_with_its_id_unloaded) {
    struct test_child child;
    SPAWN(mesh_manages, &child);
    check_child(&child);
}

// ---- the built-in meshes

// Back faces discarded; the normal, the UV or the tangent, picked by the instance component, as a colour.
static const char faces_wgsl[] =
    "#include cog:wgsl/scene\n"
    "struct Pick { which: u32 }\n"
    "@group(0) @binding(2) var<storage> instances: array<Pick>;\n"
    "struct In { @location(0) position: vec3f, @location(1) normal: vec3f, @location(2) uv: vec2f,\n"
    "            @location(3) tangent: vec4f }\n"
    "struct Out { @builtin(position) at: vec4f, @location(0) c: vec4f }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, v: In) -> Out {\n"
    "    var c = vec4f(v.normal * 0.5 + 0.5, 1.0);\n"
    "    if instances[cog_slot(i)].which == 1u { c = vec4f(v.uv, 0.0, 1.0); }\n"
    "    if instances[cog_slot(i)].which == 2u { c = vec4f(v.tangent.xyz * 0.5 + 0.5, v.tangent.w); }\n"
    "    let at = scene.projection * scene.view * cog_world(i) * vec4f(v.position, 1.0);\n"
    "    return Out(at, c);\n"
    "}\n"
    "@fragment fn fs_color(@builtin(front_facing) front: bool, o: Out) -> @location(0) vec4f {\n"
    "    if !front { discard; }\n"
    "    return o.c;\n"
    "}\n";

// A built-in mesh turned so the face with normal and tangent faces the camera, at +Z, its tangent to the right.
typedef struct shown {
    const char *id;
    cog_vec3 axis;
    float angle;
    cog_vec3 normal, tangent;
} shown;

static const shown faces[] = {
    {"cog:meshes/cube", {0, 0, 1}, 0, {0, 0, 1}, {1, 0, 0}},
    {"cog:meshes/cube", {0, 1, 0}, 3.14159265f, {0, 0, -1}, {-1, 0, 0}},
    {"cog:meshes/cube", {0, 1, 0}, -3.14159265f / 2, {1, 0, 0}, {0, 0, -1}},
    {"cog:meshes/cube", {0, 1, 0}, 3.14159265f / 2, {-1, 0, 0}, {0, 0, 1}},
    {"cog:meshes/cube", {1, 0, 0}, 3.14159265f / 2, {0, 1, 0}, {1, 0, 0}},
    {"cog:meshes/cube", {1, 0, 0}, -3.14159265f / 2, {0, -1, 0}, {1, 0, 0}},
    {"cog:meshes/plane", {1, 0, 0}, 3.14159265f / 2, {0, 1, 0}, {1, 0, 0}},
    {"cog:meshes/quad", {0, 0, 1}, 0, {0, 0, 1}, {1, 0, 0}},
    {"cog:meshes/sphere", {0, 0, 1}, 0, {0, 0, 1}, {1, 0, 0}},
};
constexpr uint32_t face_count = sizeof faces / sizeof *faces;

static float shown_x(uint32_t i) {
    return -280 + 70.0f * (float)i;
}

static cog_vec4 encoded(cog_vec3 v) {
    return (cog_vec4){v.x * 0.5f + 0.5f, v.y * 0.5f + 0.5f, v.z * 0.5f + 0.5f, 1};
}

static void showing_built_ins(void) {
    static const cog_mesh_layout layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3,
                                            COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_FLOAT32X4}};
    static const struct {
        const char *id;
        cog_box bounds;
    } sizes[] = {
        {"cog:meshes/quad", {{-0.5f, -0.5f, 0}, {0.5f, 0.5f, 0}}},
        {"cog:meshes/plane", {{-0.5f, 0, -0.5f}, {0.5f, 0, 0.5f}}},
        {"cog:meshes/cube", {{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}}},
        {"cog:meshes/sphere", {{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}}},
    };
    for (int i = 0; i < 4; i++) {
        cog_mesh mesh = scene_api->mesh_get(sizes[i].id);
        CHECK(step_until_ready(mesh));
        check_box(scene_api->mesh_get_bounds(mesh), sizes[i].bounds.min, sizes[i].bounds.max, 1e-6f);
        CHECK(memcmp(&layout, &scene_mesh_ready(mesh, "test")->layout, sizeof layout) == 0);
    }
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_material material = settled_material(faces_wgsl);
    cog_entity entities[face_count];
    for (uint32_t i = 0; i < face_count; i++) {
        entities[i] = pick(scene_api->mesh_get(faces[i].id), material, shown_x(i), 0, 60, 0);
        transform_of(scene_world, entities[i])->rotation = cog_quat_from_axis_angle(faces[i].axis, faces[i].angle);
    }
    CHECK(platform_api->test_step());
    // The normals and the tangents at each centre; the UVs up and left of it, from the top left of the face.
    probe_point points[face_count];
    for (uint32_t which = 0; which < 3; which++) {
        for (uint32_t i = 0; i < face_count; i++) {
            put(scene_world, entities[i], sized_component(4), &which);
            int32_t x = (int32_t)shown_x(i), y = 0;
            cog_vec4 expected = encoded(which == 2 ? faces[i].tangent : faces[i].normal);
            if (which == 1 && i < face_count - 1) {
                x -= 15, y = 15;
                expected = (cog_vec4){0.25f, 0.25f, 0, 1};
            } else if (which == 1) {
                expected = (cog_vec4){0.5f, 0.5f, 0, 1};
            }
            points[i] = colour_at(AT(x, y), expected, which == 1 ? 4 : 2);
        }
        CHECK(probe_check(points, face_count, __FILE__, __LINE__));
    }
}

BODY(showing_built_ins)

TEST_CHILD(shows_built_ins) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_showing_built_ins);
}

TEST(the_built_in_meshes_have_their_documented_bounds_faces_turned_out_and_position_normal_uv_and_tangent) {
    struct test_child child;
    SPAWN(shows_built_ins, &child);
    check_child(&child);
}
