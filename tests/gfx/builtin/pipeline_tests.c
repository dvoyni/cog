// Pipelines' fixed state (api.md, Pipelines and Drawing; architecture.md, Graphics, Shaders and pipelines, and Passes
// and drawing): creates refused for their desc, and shader 0 ignored, in this process; then, each in a child stepping
// an offscreen cog_test_run, attributes of several formats across three slots, one stepped per instance and one the
// same for every vertex, each primitive, culling, each blend preset, depth, depth-only, four-target, four-sample and
// compute pipelines turning READY, a vertex layout the device refuses failing its pipeline, pipelines not matching
// the pass's targets refused while the frame's other draws show, and the gets.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const char white_wgsl[] = "@vertex fn vs(@location(0) position: vec2f) -> @builtin(position) vec4f {\n"
                                 "    return vec4f(position, 0, 1);\n"
                                 "}\n"
                                 "@fragment fn fs() -> @location(0) vec4f { return vec4f(1); }\n";

// A pipeline of white_wgsl's entry points from shader: a position of two floats per vertex, into the screen format.
static cog_gfx_pipeline_desc white_desc(cog_gfx_shader shader) {
    return (cog_gfx_pipeline_desc){
        .shader = shader,
        .vertex = "vs",
        .fragment = "fs",
        .buffers[0] = {.stride = 8, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}}},
        .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
    };
}

// ---- refused creates and shader 0, with no device

// Checks that each of count descs is refused with refusals[i].
static void check_refused(const cog_gfx_pipeline_desc *descs, const char *const *refusals, size_t count) {
    for (size_t i = 0; i < count; i++) {
        CHECK_EQ_UINT(0, gfx_api->pipeline_create(core_api->new_resource_id(), &descs[i]).id);
        CHECK_EQ_STR(refusals[i], core_api->get_last_error());
    }
}

TEST(a_pipeline_with_no_entry_point_or_vertex_buffers_webgpu_would_refuse_is_0_and_sets_the_last_error_naming_why) {
    static const char *const refusals[] = {
        "gfx_api->pipeline_create: desc->vertex and desc->compute are NULL",
        "gfx_api->pipeline_create: desc->buffers[0].attributes[0] ends at byte 12, past the stride of 8",
        "gfx_api->pipeline_create: desc->buffers[1].stride is 6, not a multiple of 4",
        "gfx_api->pipeline_create: desc->buffers[1].attributes[0].location 0 is used twice",
        "gfx_api->pipeline_create: desc->buffers[0] is both per_instance and per_draw",
    };
    EXPECT_ERROR("gfx_api->pipeline_create: desc is NULL");
    for (size_t i = 0; i < 5; i++) EXPECT_ERROR(refusals[i]);
    cog_gfx_pipeline_desc descs[5];
    for (size_t i = 0; i < 5; i++) descs[i] = white_desc((cog_gfx_shader){1});
    descs[0].vertex = nullptr;
    descs[1].buffers[0].attributes[0].format = COG_GFX_VERTEX_FLOAT32X3;
    descs[2].buffers[1] = (cog_gfx_vertex_layout){.stride = 6, .attributes = {{1, COG_GFX_VERTEX_UNORM8X2, 0}}};
    descs[3].buffers[1] = (cog_gfx_vertex_layout){.stride = 4, .attributes = {{0, COG_GFX_VERTEX_UNORM8X4, 0}}};
    descs[4].buffers[0].per_instance = descs[4].buffers[0].per_draw = true;
    CHECK_EQ_UINT(0, gfx_api->pipeline_create(core_api->new_resource_id(), nullptr).id);
    CHECK_EQ_STR("gfx_api->pipeline_create: desc is NULL", core_api->get_last_error());
    check_refused(descs, refusals, 5);
}

TEST(a_pipeline_with_targets_or_fixed_state_webgpu_would_refuse_is_0_and_sets_the_last_error_naming_why) {
    static const char *const refusals[] = {
        "gfx_api->pipeline_create: a depth bias is set on lines or points",
        "gfx_api->pipeline_create: desc->blend[0] blends into desc->color[0], an integer format",
        "gfx_api->pipeline_create: desc->samples is 2, not 0, 1 or 4",
        "gfx_api->pipeline_create: desc has no colour target and no depth",
        "gfx_api->pipeline_create: desc->color[1] is no colour target format",
        "gfx_api->pipeline_create: desc->depth is no depth format",
    };
    for (size_t i = 0; i < 6; i++) EXPECT_ERROR(refusals[i]);
    cog_gfx_pipeline_desc descs[6];
    for (size_t i = 0; i < 6; i++) descs[i] = white_desc((cog_gfx_shader){1});
    descs[0].primitive = COG_GFX_LINES;
    descs[0].depth = COG_GFX_FORMAT_DEPTH32F;
    descs[0].depth_bias_slope = 1;
    descs[1].color[0] = COG_GFX_FORMAT_R32U;
    descs[1].blend[0] = COG_GFX_BLEND_ADD;
    descs[2].samples = 2;
    descs[3].fragment = nullptr;
    descs[4].color[1] = COG_GFX_FORMAT_DEPTH16;
    descs[5].depth = COG_GFX_FORMAT_RGBA8;
    check_refused(descs, refusals, 6);
}

TEST(a_pipeline_of_shader_0_is_0_silently) {
    EXPECT_ERROR("gfx_api->pipeline_create: desc is NULL");
    gfx_api->pipeline_create(core_api->new_resource_id(), nullptr);
    cog_gfx_pipeline_desc desc = white_desc((cog_gfx_shader){});
    CHECK_EQ_UINT(0, gfx_api->pipeline_create(core_api->new_resource_id(), &desc).id);
    desc.compute = "cs";
    CHECK_EQ_UINT(0, gfx_api->pipeline_create(core_api->new_resource_id(), &desc).id);
    CHECK_EQ_STR("gfx_api->pipeline_create: desc is NULL", core_api->get_last_error());
}

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Runs body offscreen in a 20 by 20 target, failing the child if cog_test_run does.
static void run_offscreen(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {20, 20}}, body, nullptr));
}

// Steps while pipeline reads PENDING, as its shader is preprocessed in the background, reflected and compiled: false
// if the engine quits first.
static bool settle(cog_gfx_pipeline pipeline) {
    while (gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return true;
}

// Creates a pipeline of desc and settles it: READY, or a failed CHECK.
#define CREATE_READY(pipeline, desc)                                                                                   \
    do {                                                                                                               \
        (pipeline) = gfx_api->pipeline_create(core_api->new_resource_id(), (desc));                                    \
        CHECK(settle(pipeline));                                                                                       \
        CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(pipeline));                                       \
    } while (0)

// What the render callback draws: vertex_count vertices and instance_count instances of pipeline from the vertex
// buffers given, if any, over clear.
static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_buffer buffers[3];
    uint32_t buffer_count, vertex_count, instance_count;
    cog_vec4 clear;
} scene = {.clear = {0, 0, 0, 1}};

static void render_scene(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = scene.clear}});
    if (scene.pipeline.id) {
        gfx_api->set_pipeline(scene.pipeline);
        gfx_api->set_vertex_buffers(scene.buffers, scene.buffer_count);
        gfx_api->draw(0, scene.vertex_count, 0, scene.instance_count);
    }
    gfx_api->pass_end();
    probe_read(target);
}

// Draws count vertices of pipeline from a new buffer of the floats at vertices, from the next render on.
static void draw_floats(cog_gfx_pipeline pipeline, const float *vertices, uint32_t count) {
    scene.pipeline = pipeline;
    scene.buffers[0] = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX,
                                              (cog_bytes){vertices, count * 2 * sizeof(float)});
    scene.buffer_count = 1;
    scene.vertex_count = count;
    scene.instance_count = 1;
}

#define WHITE {255, 255, 255, 255}
#define BLACK {0, 0, 0, 255}

// ---- attributes of several formats across three slots, the second stepped per instance, the third the same for all

static const char attributes_wgsl[] =
    "struct Out { @builtin(position) position: vec4f, @location(0) @interpolate(flat) colour: vec4f }\n"
    "@vertex fn vs(@builtin(instance_index) instance: u32, @location(0) position: vec2f, @location(1) tint: vec4f,\n"
    "              @location(2) signs: vec2i, @location(3) halves: vec2f, @location(4) shift: f32,\n"
    "              @location(5) tag: u32, @location(6) marks: vec2u, @location(7) half: f32) -> Out {\n"
    "    let r = f32(all(tint == vec4f(1, 0, 0, 1)));\n"
    "    let g = f32(all(signs == vec2i(-3, 7)) && all(halves == vec2f(0.5, -2)));\n"
    "    let b = f32(tag == 7u + 2u * instance && all(marks == vec2u(11, 13)) && half == 0.5);\n"
    "    return Out(vec4f(position.x + shift, position.y, 0, 1), vec4f(r, g, b, 1));\n"
    "}\n"
    "@fragment fn fs(in: Out) -> @location(0) vec4f { return in.colour; }\n";

// A vertex of slot 0: FLOAT32X2, UNORM8X4, SINT16X2 and FLOAT16X2, in 20 bytes.
typedef struct vertex {
    float position[2];
    uint8_t tint[4];
    int16_t signs[2];
    uint16_t halves[2];
} vertex;

// An instance of slot 1: FLOAT32 and UINT32.
typedef struct instance {
    float shift;
    uint32_t tag;
} instance;

// The one element of slot 2: UINT8X2, 2 bytes of nothing, and FLOAT32.
typedef struct shared {
    uint8_t marks[4];
    float half;
} shared;

static void drawing_attributes(void) {
    // A quad of x from -0.25 to 0.25 and y from -0.5 to 0.5, red, (-3, 7), and (0.5, -2) as half floats.
    static const float corners[6][2] = {{-0.25f, 0.5f}, {0.25f, 0.5f}, {-0.25f, -0.5f},
                                        {0.25f, 0.5f},  {0.25f, -0.5f}, {-0.25f, -0.5f}};
    vertex vertices[6];
    for (int i = 0; i < 6; i++)
        vertices[i] = (vertex){{corners[i][0], corners[i][1]}, {255, 0, 0, 255}, {-3, 7}, {0x3800, 0xC000}};
    // Shifted left and right, tagged 7 and 9: what each instance's index makes of 7 + 2 * index.
    static const instance instances[] = {{-0.5f, 7}, {0.5f, 9}};
    static const shared element = {{11, 13}, 0.5f};
    static_assert(sizeof(vertex) == 20 && sizeof(instance) == 8 && sizeof(shared) == 8);
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), attributes_wgsl, nullptr, 0);
    cog_gfx_pipeline_desc desc = {
        .shader = shader,
        .vertex = "vs",
        .fragment = "fs",
        .buffers = {{.stride = 20,
                     .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0},
                                    {1, COG_GFX_VERTEX_UNORM8X4, 8},
                                    {2, COG_GFX_VERTEX_SINT16X2, 12},
                                    {3, COG_GFX_VERTEX_FLOAT16X2, 16}}},
                    {.stride = 8,
                     .per_instance = true,
                     .attributes = {{4, COG_GFX_VERTEX_FLOAT32, 0}, {5, COG_GFX_VERTEX_UINT32, 4}}},
                    {.stride = 8,
                     .per_draw = true,
                     .attributes = {{6, COG_GFX_VERTEX_UINT8X2, 0}, {7, COG_GFX_VERTEX_FLOAT32, 4}}}},
        .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
    };
    cog_gfx_pipeline pipeline;
    CREATE_READY(pipeline, &desc);
    scene.pipeline = pipeline;
    scene.buffers[0] = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
    scene.buffers[1] = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(instances));
    scene.buffers[2] = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(element));
    scene.buffer_count = 3;
    scene.vertex_count = 6;
    scene.instance_count = 2;
    // White where every attribute read as written: the instances' quads, with clear between and around them.
    PROBE({5, 10, WHITE}, {15, 10, WHITE}, {3, 5, WHITE}, {16, 14, WHITE}, {10, 10, BLACK}, {5, 3, BLACK},
          {15, 16, BLACK}, {0, 10, BLACK});
}

BODY(drawing_attributes)

TEST_CHILD(draws_attributes) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_attributes);
}

TEST(attributes_of_several_formats_across_three_slots_one_per_instance_one_per_draw_reach_the_shader_as_their_wgsl_types) {
    struct test_child child;
    SPAWN(draws_attributes, &child);
    check_child(&child);
}

// ---- each primitive's shape

// Pixel centres in NDC: column x and row y of the 20 by 20 target.
#define COLUMN(x) (((x) + 0.5f) / 10 - 1)
#define ROW(y) (1 - ((y) + 0.5f) / 10)

static void drawing_primitives(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), white_wgsl, nullptr, 0);
    cog_gfx_pipeline_desc desc = white_desc(shader);
    cog_gfx_pipeline pipelines[5];
    for (int i = 0; i < 5; i++) {
        desc.primitive = (cog_gfx_primitive)i;
        CREATE_READY(pipelines[i], &desc);
    }

    // The lower left half.
    static const float triangle[] = {-1, 1, -1, -1, 1, -1};
    draw_floats(pipelines[COG_GFX_TRIANGLES], triangle, 3);
    PROBE({2, 17, WHITE}, {10, 12, WHITE}, {17, 2, BLACK}, {12, 8, BLACK});

    // The middle half, of two triangles; as a list it would be only its upper left one.
    static const float strip[] = {-0.5f, 0.5f, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f, -0.5f};
    draw_floats(pipelines[COG_GFX_TRIANGLE_STRIP], strip, 4);
    PROBE({6, 6, WHITE}, {13, 6, WHITE}, {6, 13, WHITE}, {13, 13, WHITE}, {2, 2, BLACK}, {17, 17, BLACK});

    // Row 4 across and column 15 down; as a strip they would be joined in the top right corner.
    const float lines[] = {-1, ROW(4), 1, ROW(4), COLUMN(15), 1, COLUMN(15), -1};
    draw_floats(pipelines[COG_GFX_LINES], lines, 4);
    PROBE({2, 4, WHITE}, {10, 4, WHITE}, {15, 10, WHITE}, {15, 17, WHITE}, {2, 3, BLACK}, {2, 5, BLACK},
          {14, 10, BLACK}, {16, 10, BLACK}, {18, 2, BLACK});

    // Row 15 from the left to column 15, then up it; as a list only the row.
    const float line_strip[] = {-1, ROW(15), COLUMN(15), ROW(15), COLUMN(15), 1};
    draw_floats(pipelines[COG_GFX_LINE_STRIP], line_strip, 3);
    PROBE({2, 15, WHITE}, {10, 15, WHITE}, {15, 8, WHITE}, {10, 14, BLACK}, {10, 16, BLACK}, {2, 8, BLACK},
          {14, 8, BLACK});

    // A pixel each.
    const float points[] = {COLUMN(5), ROW(5), COLUMN(14), ROW(9)};
    draw_floats(pipelines[COG_GFX_POINTS], points, 2);
    PROBE({5, 5, WHITE}, {14, 9, WHITE}, {4, 5, BLACK}, {6, 5, BLACK}, {5, 4, BLACK}, {5, 6, BLACK},
          {13, 9, BLACK}, {14, 10, BLACK});
}

BODY(drawing_primitives)

TEST_CHILD(draws_primitives) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_primitives);
}

TEST(each_primitive_draws_its_shape) {
    struct test_child child;
    SPAWN(draws_primitives, &child);
    check_child(&child);
}

// ---- culling

static void culling(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), white_wgsl, nullptr, 0);
    cog_gfx_pipeline_desc desc = white_desc(shader);
    cog_gfx_pipeline pipelines[3];
    for (int i = 0; i < 3; i++) {
        desc.cull = (cog_gfx_cull)i;
        CREATE_READY(pipelines[i], &desc);
    }
    // On the left a triangle wound counter-clockwise, facing front; on the right one wound clockwise.
    static const float triangles[] = {-0.9f, -0.5f, -0.1f, -0.5f, -0.5f, 0.5f, 0.1f, -0.5f, 0.5f, 0.5f, 0.9f, -0.5f};
    draw_floats(pipelines[COG_GFX_CULL_NONE], triangles, 6);
    PROBE({5, 11, WHITE}, {14, 11, WHITE}, {10, 11, BLACK});
    draw_floats(pipelines[COG_GFX_CULL_BACK], triangles, 6);
    PROBE({5, 11, WHITE}, {14, 11, BLACK});
    draw_floats(pipelines[COG_GFX_CULL_FRONT], triangles, 6);
    PROBE({5, 11, BLACK}, {14, 11, WHITE});
    // Clockwise faces in front, culling the back ones drops the counter-clockwise triangle.
    desc.cull = COG_GFX_CULL_BACK;
    desc.front_clockwise = true;
    cog_gfx_pipeline clockwise;
    CREATE_READY(clockwise, &desc);
    draw_floats(clockwise, triangles, 6);
    PROBE({5, 11, BLACK}, {14, 11, WHITE});
}

BODY(culling)

TEST_CHILD(culls) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_culling);
}

TEST(no_culling_draws_both_windings_back_drops_the_clockwise_triangle_front_the_other_and_front_clockwise_swaps_them) {
    struct test_child child;
    SPAWN(culls, &child);
    check_child(&child);
}

// ---- blend presets over a known background

// The whole target, from one triangle of no vertex buffer, in a colour of alpha 0.25.
static const char blend_wgsl[] = "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
                                 "    return vec4f(f32(i & 1u) * 4 - 1, f32(i >> 1u) * 4 - 1, 0, 1);\n"
                                 "}\n"
                                 "@fragment fn fs() -> @location(0) vec4f { return vec4f(0.8, 0.4, 0, 0.25); }\n";

static const cog_vec4 source = {0.8f, 0.4f, 0, 0.25f}, background = {0.2f, 0.6f, 1, 0.5f};

// The pixel blend gives of source over background, as api.md's formulas say, in the target's BGRA order: each
// channel within one step, since the background is stored in 8 bits before it is blended.
static probe_point blended(cog_gfx_blend blend) {
    const float *s = &source.x, *d = &background.x;
    double a = s[3], out[4];
    for (int i = 0; i < 3; i++)
        out[i] = blend == COG_GFX_BLEND_NONE            ? s[i]
                 : blend == COG_GFX_BLEND_ALPHA         ? s[i] * a + d[i] * (1 - a)
                 : blend == COG_GFX_BLEND_PREMULTIPLIED ? s[i] + d[i] * (1 - a)
                 : blend == COG_GFX_BLEND_ADD           ? s[i] * a + d[i]
                                                        : s[i] * d[i];
    out[3] = blend == COG_GFX_BLEND_NONE                                             ? a
             : blend == COG_GFX_BLEND_ALPHA || blend == COG_GFX_BLEND_PREMULTIPLIED ? a + d[3] * (1 - a)
                                                                                     : d[3];
    return (probe_point){10, 10,
                         {srgb_byte(fmin(out[2], 1)), srgb_byte(fmin(out[1], 1)), srgb_byte(fmin(out[0], 1)),
                          (uint8_t)lround(out[3] * 255)},
                         1};
}

static void blending(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), blend_wgsl, nullptr, 0);
    scene.clear = background;
    scene.buffer_count = 0;
    scene.vertex_count = 3;
    scene.instance_count = 1;
    for (int blend = COG_GFX_BLEND_NONE; blend <= COG_GFX_BLEND_MULTIPLY; blend++) {
        cog_gfx_pipeline_desc desc = {
            .shader = shader,
            .vertex = "vs",
            .fragment = "fs",
            .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
            .blend[0] = (cog_gfx_blend)blend,
        };
        CREATE_READY(scene.pipeline, &desc);
        probe_point expected = blended((cog_gfx_blend)blend);
        PROBE(expected, {0, 0, {expected.bytes[0], expected.bytes[1], expected.bytes[2], expected.bytes[3]}, 1});
    }
}

BODY(blending)

TEST_CHILD(blends) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_blending);
}

TEST(each_blend_preset_over_a_known_background_gives_the_colour_and_alpha_its_formula_says) {
    struct test_child child;
    SPAWN(blends, &child);
    check_child(&child);
}

// ---- depth, depth-only, four-target, four-sample and compute pipelines READY with their shaders

static const char targets_wgsl[] =
    "@vertex fn vs(@location(0) position: vec2f) -> @builtin(position) vec4f { return vec4f(position, 0, 1); }\n"
    "@fragment fn fs() -> @location(0) vec4f { return vec4f(1); }\n"
    "struct Four { @location(0) a: vec4f, @location(1) b: u32, @location(2) c: vec4f, @location(3) d: vec4f }\n"
    "@fragment fn fs_four() -> Four { return Four(vec4f(1), 1u, vec4f(1), vec4f(1)); }\n"
    "@group(0) @binding(0) var<storage, read_write> counts: array<u32>;\n"
    "@compute @workgroup_size(1) fn cs(@builtin(global_invocation_id) id: vec3u) { counts[id.x] += 1u; }\n";

static void readying(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), targets_wgsl, nullptr, 0);
    cog_gfx_pipeline pipeline;
    cog_gfx_pipeline_desc depth = white_desc(shader);
    depth.depth = COG_GFX_FORMAT_DEPTH32F;
    depth.depth_compare = COG_GFX_COMPARE_LESS_EQUAL;
    depth.depth_write = true;
    depth.depth_bias = 2;
    depth.depth_bias_slope = 1.5f;
    CREATE_READY(pipeline, &depth);

    cog_gfx_pipeline_desc depth_only = white_desc(shader);
    depth_only.fragment = nullptr;
    depth_only.depth = COG_GFX_FORMAT_DEPTH16;
    depth_only.depth_write = true;
    depth_only.cull = COG_GFX_CULL_FRONT;
    CREATE_READY(pipeline, &depth_only);

    cog_gfx_pipeline_desc four = white_desc(shader);
    four.fragment = "fs_four";
    memcpy(four.color,
           (cog_gfx_format[]){COG_GFX_FORMAT_RGBA8, COG_GFX_FORMAT_R32U, COG_GFX_FORMAT_RGBA16F, COG_GFX_FORMAT_R8},
           sizeof four.color);
    memcpy(four.blend,
           (cog_gfx_blend[]){COG_GFX_BLEND_PREMULTIPLIED, COG_GFX_BLEND_NONE, COG_GFX_BLEND_ADD,
                             COG_GFX_BLEND_MULTIPLY},
           sizeof four.blend);
    four.depth = COG_GFX_FORMAT_DEPTH24_STENCIL8;
    CREATE_READY(pipeline, &four);

    cog_gfx_pipeline_desc four_samples = white_desc(shader);
    four_samples.samples = 4;
    four_samples.blend[0] = COG_GFX_BLEND_ALPHA;
    CREATE_READY(pipeline, &four_samples);

    CREATE_READY(pipeline, (&(cog_gfx_pipeline_desc){.shader = shader, .compute = "cs"}));
}

BODY(readying)

TEST_CHILD(readies_pipelines) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_readying);
}

TEST(depth_depth_only_four_target_four_sample_and_compute_pipelines_read_ready_once_their_shader_does) {
    struct test_child child;
    SPAWN(readies_pipelines, &child);
    check_child(&child);
}

// ---- a vertex layout the device refuses

// white_wgsl's vertex entry point reads @location(0) as a vec2f, and the layout gives it unsigned integers.
static void refusing_a_layout(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), white_wgsl, nullptr, 0);
    cog_gfx_pipeline_desc desc = white_desc(shader);
    desc.buffers[0].attributes[0].format = COG_GFX_VERTEX_UINT32X2;
    cog_gfx_pipeline pipeline = gfx_api->pipeline_create(core_api->new_resource_id(), &desc);
    CHECK(pipeline.id != 0);
    CHECK(settle(pipeline));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->pipeline_get_state(pipeline));
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(refusing_a_layout)

TEST_CHILD(refuses_a_layout) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_refusing_a_layout);
}

TEST(a_pipeline_whose_vertex_layout_gives_a_location_the_wrong_type_reads_failed_with_the_devices_reason_on_one_line) {
    struct test_child child;
    SPAWN(refuses_a_layout, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    CHECK(strncmp(output, "ERROR: pipeline 0x", 18) == 0);
    CHECK(strstr(output, ": validation error: "));
    CHECK_EQ_PTR(nullptr, strchr(strchr(output, '\n') + 1, '\n'));
}

// ---- pipelines not matching the pass's targets refused, the frame's other draws still shown

static struct {
    bool tried;
    cog_gfx_pipeline good, colour, samples, depth, compute;
    cog_gfx_buffer quad;
    char errors[5][160];
} mismatch;

// In the frame PROBE reads, once all are ready, tries the mismatched pipelines around the quad's: one set outside the
// pass, which its first draw refuses, and each in it, which leave the quad's set.
static void render_mismatched(void *, cog_gfx_texture target) {
    if (!mismatch.tried && probe.wanted) {
        mismatch.tried = true;
        gfx_api->set_pipeline(mismatch.colour);
        gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 0, 1}}});
        gfx_api->set_vertex_buffers(&mismatch.quad, 1);
        gfx_api->draw(0, 4, 0, 1);
        snprintf(mismatch.errors[0], sizeof mismatch.errors[0], "%s", core_api->get_last_error());
        gfx_api->set_pipeline(mismatch.good);
        const cog_gfx_pipeline refused[] = {mismatch.colour, mismatch.samples, mismatch.depth, mismatch.compute};
        for (int i = 0; i < 4; i++) {
            gfx_api->set_pipeline(refused[i]);
            snprintf(mismatch.errors[i + 1], sizeof mismatch.errors[i + 1], "%s", core_api->get_last_error());
        }
        gfx_api->draw(0, 4, 0, 1);
    } else {
        gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 0, 1}}});
    }
    gfx_api->pass_end();
    probe_read(target);
}

static const char compute_wgsl[] = "@compute @workgroup_size(1) fn cs() {}\n";

static void refusing_mismatches(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), white_wgsl, nullptr, 0);
    cog_gfx_shader computing = gfx_api->shader_create(core_api->new_resource_id(), compute_wgsl, nullptr, 0);
    static const float strip[] = {-0.5f, 0.5f, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f, -0.5f};
    mismatch.quad = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(strip));
    cog_gfx_pipeline_desc desc = white_desc(shader);
    desc.primitive = COG_GFX_TRIANGLE_STRIP;
    CREATE_READY(mismatch.good, &desc);
    desc.color[0] = COG_GFX_FORMAT_RGBA8;
    CREATE_READY(mismatch.colour, &desc);
    desc.color[0] = COG_GFX_FORMAT_BGRA8_SRGB;
    desc.samples = 4;
    CREATE_READY(mismatch.samples, &desc);
    desc.samples = 0;
    desc.depth = COG_GFX_FORMAT_DEPTH32F;
    CREATE_READY(mismatch.depth, &desc);
    CREATE_READY(mismatch.compute, (&(cog_gfx_pipeline_desc){.shader = computing, .compute = "cs"}));
    PROBE({6, 6, WHITE}, {13, 13, WHITE}, {2, 2, BLACK}, {17, 17, BLACK});
    CHECK(mismatch.tried);
    static const char *const expected[] = {
        "gfx_api->draw: the pipeline's colour target 0 is RGBA8, the pass's BGRA8_SRGB",
        "gfx_api->set_pipeline: the pipeline's colour target 0 is RGBA8, the pass's BGRA8_SRGB",
        "gfx_api->set_pipeline: the pipeline takes 4 samples, the pass's targets have 1",
        "gfx_api->set_pipeline: the pipeline's depth is DEPTH32F, the pass's NONE",
        "gfx_api->set_pipeline: the pipeline is a compute one, which is set and dispatched outside passes",
    };
    for (int i = 0; i < 5; i++) CHECK_EQ_STR(expected[i], mismatch.errors[i]);
}

BODY(refusing_mismatches)

TEST_CHILD(refuses_mismatched_pipelines) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_mismatched, nullptr);
    run_offscreen(body_refusing_mismatches);
}

TEST(a_pipeline_not_matching_the_passs_targets_is_refused_and_logged_and_the_frames_other_draws_still_show) {
    struct test_child child;
    SPAWN(refuses_mismatched_pipelines, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: gfx_api->draw: the pipeline's colour target 0 is RGBA8, the pass's BGRA8_SRGB\n"
                 "ERROR: gfx_api->set_pipeline: the pipeline's colour target 0 is RGBA8, the pass's BGRA8_SRGB\n"
                 "ERROR: gfx_api->set_pipeline: the pipeline takes 4 samples, the pass's targets have 1\n"
                 "ERROR: gfx_api->set_pipeline: the pipeline's depth is DEPTH32F, the pass's NONE\n"
                 "ERROR: gfx_api->set_pipeline: the pipeline is a compute one, which is set and dispatched outside "
                 "passes\n",
                 after_version(&child));
}

// ---- the gets

static const char piped[] = "pipes/white.pipe", shaded[] = "pipes/white.wgsl";
static cog_gfx_shader unmanaged;
static uint64_t loaded_into;

static void load_pipeline(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    cog_gfx_pipeline_desc desc = white_desc(unmanaged);
    __atomic_store_n(&loaded_into, gfx_api->pipeline_create(res, &desc).id, __ATOMIC_RELEASE);
}

static void load_shader(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, white_wgsl, nullptr, 0);
}

static void getting(void) {
    unmanaged = gfx_api->shader_create(core_api->new_resource_id(), white_wgsl, nullptr, 0);
    cog_gfx_pipeline pipeline = gfx_api->pipeline_get(piped);
    CHECK_EQ_UINT(core_api->resource_id(piped).id, pipeline.id);
    while (core_api->get_resource_state(piped) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(piped));
    CHECK_EQ_UINT(pipeline.id, __atomic_load_n(&loaded_into, __ATOMIC_ACQUIRE));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(pipeline));
    CHECK_EQ_UINT(pipeline.id, gfx_api->pipeline_get(piped).id);

    cog_gfx_shader shader = gfx_api->shader_get(shaded);
    while (core_api->get_resource_state(shaded) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->shader_get_state(shader));
    CHECK_EQ_UINT(0, gfx_api->pipeline_get(shaded).id);
}

BODY(getting)

TEST_CHILD(gets_pipelines) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("pipes/*.pipe", 0, load_pipeline, nullptr);
    core_api->loader_register("pipes/*.wgsl", 0, load_shader, nullptr);
    run_offscreen(body_getting);
}

TEST(a_pipeline_get_gives_the_handle_its_loader_creates_into_and_0_for_an_id_holding_another_type) {
    struct test_child child;
    SPAWN(gets_pipelines, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: gfx_api->pipeline_get: \"pipes/white.wgsl\" holds a shader, not a pipeline\n",
                 after_version(&child));
}
