// Passes (api.md, Passes and Drawing; architecture.md, Graphics, Passes and drawing): a pass outside the render
// callback, in this process; then, each in a child stepping an offscreen cog_test_run and read through probe pixels,
// four colour outputs into four targets, draws into a mip, an array layer, a cube face and a 3D slice sampled later,
// depth cleared, tested and kept, a four-sample triangle resolved, a kept colour resolved with nothing drawn, a
// depth-only pipeline's depth tested later, and one with a colour target writing depth alone in a pass drawing colour,
// the viewport and scissor, a draw sampling a texture its pass renders into, and refused passes while the frame's other
// passes draw.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

TEST(a_pass_begun_or_ended_outside_the_render_callback_does_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("gfx_api->pass_begin: valid only inside the render callback");
    EXPECT_ERROR("gfx_api->pass_end: valid only inside the render callback");
    gfx_api->pass_begin(&(cog_gfx_pass){});
    CHECK_EQ_STR("gfx_api->pass_begin: valid only inside the render callback", core_api->get_last_error());
    gfx_api->pass_end();
    CHECK_EQ_STR("gfx_api->pass_end: valid only inside the render callback", core_api->get_last_error());
}

// A triangle covering the whole target from the vertex index alone, and fragments of one colour each.
#define FULL_WGSL                                                                                                      \
    "@vertex fn full(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"                                   \
    "    return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2 - 1, 0, 1);\n"                                       \
    "}\n"                                                                                                              \
    "@fragment fn red() -> @location(0) vec4f { return vec4f(1, 0, 0, 1); }\n"                                         \
    "@fragment fn green() -> @location(0) vec4f { return vec4f(0, 1, 0, 1); }\n"                                       \
    "@fragment fn blue() -> @location(0) vec4f { return vec4f(0, 0, 1, 1); }\n"

static const char full_wgsl[] = FULL_WGSL;

// Colours in BGRA order, as the screen's target reads them.
#define BLACK {0, 0, 0, 255}
#define RED {0, 0, 255, 255}
#define GREEN {0, 255, 0, 255}
#define BLUE {255, 0, 0, 255}
#define YELLOW {0, 255, 255, 255}
#define MAGENTA {255, 0, 255, 255}
#define CYAN {255, 255, 0, 255}

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Runs body offscreen in a target of size, rendering with render, failing the child if cog_test_run does.
static void run_offscreen(cog_size size, cog_render_fn render, cog_test_fn body) {
    platform_api->on_render(render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = size}, body, nullptr));
}

// Steps while pipeline reads PENDING, as its shader is preprocessed in the background, reflected and compiled: false
// if the engine quits first.
static bool settle(cog_gfx_pipeline pipeline) {
    while (gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return true;
}

// Creates a pipeline of desc into pipeline and settles it: READY, or a failed CHECK.
#define CREATE_READY(pipeline, desc)                                                                                   \
    do {                                                                                                               \
        (pipeline) = gfx_api->pipeline_create(core_api->new_resource_id(), (desc));                                    \
        CHECK(settle(pipeline));                                                                                       \
        CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(pipeline));                                       \
    } while (0)

// A pipeline drawing the full triangle with shader's fragment into one target of format.
static cog_gfx_pipeline_desc full_desc(cog_gfx_shader shader, const char *fragment, cog_gfx_format format) {
    return (cog_gfx_pipeline_desc){.shader = shader, .vertex = "full", .fragment = fragment, .color[0] = format};
}

// A render target of type, format and size, with layers and mips, uploaded at the next step.
static cog_gfx_texture target_of(cog_gfx_texture_type type, cog_gfx_format format, cog_size size, uint32_t layers,
                                 uint32_t mips) {
    return gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){.type = type,
                                                                                  .format = format,
                                                                                  .size = size,
                                                                                  .layers = layers,
                                                                                  .mips = mips,
                                                                                  .render_target = true});
}

static cog_gfx_texture target_2d(cog_gfx_format format, cog_size size) {
    return target_of(COG_GFX_TEXTURE_2D, format, size, 0, 0);
}

// Each test's pipelines, textures and buffers, which its render callback draws with once every pipeline is ready.
static struct {
    cog_gfx_pipeline draw[4], show;
    cog_gfx_texture textures[8];
    cog_gfx_buffer vertices;
    cog_gfx_sampler sampler;
    bool ready, second;
} scene;

// ---- four colour outputs into four targets in one pass

static const char four_wgsl[] =
    FULL_WGSL "struct Four {\n"
              "    @location(0) a: vec4f, @location(1) b: vec4f, @location(2) c: vec4f, @location(3) d: vec4f\n"
              "}\n"
              "@fragment fn four() -> Four {\n"
              "    return Four(vec4f(0, 1, 0, 1), vec4f(0, 0, 1, 1), vec4f(1, 1, 0, 1), vec4f(1));\n"
              "}\n";

// Each quadrant of the target shows one texture: the first two on top, left to right, then the others.
static const char show_four_wgsl[] =
    FULL_WGSL "@group(0) @binding(0) var t0: texture_2d<f32>;\n"
              "@group(0) @binding(1) var t1: texture_2d<f32>;\n"
              "@group(0) @binding(2) var t2: texture_2d<f32>;\n"
              "@group(0) @binding(3) var t3: texture_2d<f32>;\n"
              "@fragment fn show(@builtin(position) p: vec4f) -> @location(0) vec4f {\n"
              "    let at = vec2i(p.xy);\n"
              "    var c = textureLoad(t3, at, 0);\n"
              "    if (at.y < 10 && at.x < 10) { c = textureLoad(t0, at, 0); }\n"
              "    else if (at.y < 10) { c = textureLoad(t1, at, 0); }\n"
              "    else if (at.x < 10) { c = textureLoad(t2, at, 0); }\n"
              "    return vec4f(c.rgb, 1);\n"
              "}\n";

static const cog_gfx_format four_formats[] = {COG_GFX_FORMAT_RGBA8, COG_GFX_FORMAT_RGBA16F, COG_GFX_FORMAT_RGBA8_SRGB,
                                              COG_GFX_FORMAT_R8};

static void render_four(void *, cog_gfx_texture target) {
    if (scene.ready) {
        cog_gfx_pass pass = {};
        for (int i = 0; i < 4; i++) pass.color[i] = (cog_gfx_attachment){.texture = scene.textures[i]};
        gfx_api->pass_begin(&pass);
        gfx_api->set_pipeline(scene.draw[0]);
        gfx_api->draw(0, 3, 0, 1);
        gfx_api->pass_end();
    }
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (scene.ready) {
        gfx_api->set_pipeline(scene.show);
        for (uint32_t i = 0; i < 4; i++)
            gfx_api->set_binding((cog_gfx_slot){0, i}, (cog_gfx_bind){.texture = scene.textures[i]});
        gfx_api->draw(0, 3, 0, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

static void drawing_four_targets(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), four_wgsl, nullptr, 0);
    cog_gfx_shader shower = gfx_api->shader_create(core_api->new_resource_id(), show_four_wgsl, nullptr, 0);
    cog_gfx_pipeline_desc four = {.shader = shader, .vertex = "full", .fragment = "four"};
    memcpy(four.color, four_formats, sizeof four.color);
    for (int i = 0; i < 4; i++) scene.textures[i] = target_2d(four_formats[i], (cog_size){20, 20});
    CREATE_READY(scene.draw[0], &four);
    cog_gfx_pipeline_desc show = full_desc(shower, "show", COG_GFX_FORMAT_BGRA8_SRGB);
    CREATE_READY(scene.show, &show);
    scene.ready = true;
    // Green, blue, yellow from an sRGB target, and an R8 target's red.
    PROBE({5, 5, GREEN}, {15, 5, BLUE}, {5, 15, YELLOW}, {15, 15, RED}, {0, 0, GREEN}, {19, 19, RED});
}

BODY(drawing_four_targets)

TEST_CHILD(draws_four_targets) {
    test_register_builtins();
    test_get_apis();
    run_offscreen((cog_size){20, 20}, render_four, body_drawing_four_targets);
}

TEST(a_pipeline_with_four_colour_outputs_writes_each_into_its_own_target_in_one_pass) {
    struct test_child child;
    SPAWN(draws_four_targets, &child);
    check_child(&child);
}

// ---- draws into mip 1, array layer 2, cube face 3 and 3D slice 1, sampled later

// The target's pixels from the left show, at their top: mips 0 and 1, array layers 0 to 2, cube faces 0 to 5 and 3D
// slices 0 and 1.
static const char show_layers_wgsl[] =
    FULL_WGSL "@group(0) @binding(0) var mipped: texture_2d<f32>;\n"
              "@group(0) @binding(1) var layered: texture_2d_array<f32>;\n"
              "@group(0) @binding(2) var cube: texture_cube<f32>;\n"
              "@group(0) @binding(3) var volume: texture_3d<f32>;\n"
              "@group(0) @binding(4) var nearest: sampler;\n"
              "@fragment fn show(@builtin(position) p: vec4f) -> @location(0) vec4f {\n"
              "    var faces = array<vec3f, 6>(vec3f(1, 0, 0), vec3f(-1, 0, 0), vec3f(0, 1, 0), vec3f(0, -1, 0),\n"
              "                                vec3f(0, 0, 1), vec3f(0, 0, -1));\n"
              "    let i = i32(p.x);\n"
              "    let face = textureSampleLevel(cube, nearest, faces[clamp(i - 5, 0, 5)], 0.0);\n"
              "    var c = vec4f(0);\n"
              "    if (i < 2) { c = textureLoad(mipped, vec2i(0), i); }\n"
              "    else if (i < 5) { c = textureLoad(layered, vec2i(0), i - 2, 0); }\n"
              "    else if (i < 11) { c = face; }\n"
              "    else if (i < 13) { c = textureLoad(volume, vec3i(0, 0, i - 11), 0); }\n"
              "    return vec4f(c.rgb, 1);\n"
              "}\n";

static void render_layers(void *, cog_gfx_texture target) {
    if (scene.ready) {
        // Mip 1, array layer 2, cube face 3 (-Y) and 3D slice 1.
        static const uint32_t mips[] = {1, 0, 0, 0}, layers[] = {0, 2, 3, 1};
        for (int i = 0; i < 4; i++) {
            gfx_api->pass_begin(
                &(cog_gfx_pass){.color[0] = {.texture = scene.textures[i], .mip = mips[i], .layer = layers[i]}});
            gfx_api->set_pipeline(scene.draw[0]);
            gfx_api->draw(0, 3, 0, 1);
            gfx_api->pass_end();
        }
    }
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (scene.ready) {
        gfx_api->set_pipeline(scene.show);
        for (uint32_t i = 0; i < 4; i++)
            gfx_api->set_binding((cog_gfx_slot){0, i}, (cog_gfx_bind){.texture = scene.textures[i]});
        gfx_api->set_binding((cog_gfx_slot){0, 4}, (cog_gfx_bind){.sampler = scene.sampler});
        gfx_api->draw(0, 3, 0, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

static void drawing_into_layers(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), full_wgsl, nullptr, 0);
    cog_gfx_shader shower = gfx_api->shader_create(core_api->new_resource_id(), show_layers_wgsl, nullptr, 0);
    cog_size size = {4, 4};
    scene.textures[0] = target_of(COG_GFX_TEXTURE_2D, COG_GFX_FORMAT_RGBA8, size, 0, 2);
    scene.textures[1] = target_of(COG_GFX_TEXTURE_2D_ARRAY, COG_GFX_FORMAT_RGBA8, size, 3, 0);
    scene.textures[2] = target_of(COG_GFX_TEXTURE_CUBE, COG_GFX_FORMAT_RGBA8, size, 0, 0);
    scene.textures[3] = target_of(COG_GFX_TEXTURE_3D, COG_GFX_FORMAT_RGBA8, size, 2, 0);
    scene.sampler = gfx_api->sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){
                                                                       .filter = COG_GFX_FILTER_NEAREST,
                                                                       .mip_filter = COG_GFX_FILTER_NEAREST,
                                                                       .address = COG_GFX_ADDRESS_CLAMP,
                                                                   });
    cog_gfx_pipeline_desc red = full_desc(shader, "red", COG_GFX_FORMAT_RGBA8);
    CREATE_READY(scene.draw[0], &red);
    cog_gfx_pipeline_desc show = full_desc(shower, "show", COG_GFX_FORMAT_BGRA8_SRGB);
    CREATE_READY(scene.show, &show);
    scene.ready = true;
    // Only what was drawn into is red; the rest reads the zeros a texture starts with.
    PROBE({0, 0, BLACK}, {1, 0, RED}, {2, 0, BLACK}, {3, 0, BLACK}, {4, 0, RED}, {5, 0, BLACK}, {6, 0, BLACK},
          {7, 0, BLACK}, {8, 0, RED}, {9, 0, BLACK}, {10, 0, BLACK}, {11, 0, BLACK}, {12, 0, RED}, {13, 0, BLACK});
}

BODY(drawing_into_layers)

TEST_CHILD(draws_into_layers) {
    test_register_builtins();
    test_get_apis();
    run_offscreen((cog_size){16, 2}, render_layers, body_drawing_into_layers);
}

TEST(drawing_into_mip_1_array_layer_2_cube_face_3_and_3d_slice_1_changes_only_those_as_later_samples_show) {
    struct test_child child;
    SPAWN(draws_into_layers, &child);
    check_child(&child);
}

// ---- depth cleared to 0.5, tested LESS, and kept with colour into the next pass

// Positions with depth, drawn red, green or blue.
static const char depth_wgsl[] =
    "@vertex fn at(@location(0) position: vec3f) -> @builtin(position) vec4f { return vec4f(position, 1); }\n"
    "@fragment fn red() -> @location(0) vec4f { return vec4f(1, 0, 0, 1); }\n"
    "@fragment fn green() -> @location(0) vec4f { return vec4f(0, 1, 0, 1); }\n"
    "@fragment fn blue() -> @location(0) vec4f { return vec4f(0, 0, 1, 1); }\n";

// A quad of two triangles from x0 to x1, the target's whole height, at depth z.
#define QUAD(x0, x1, z) x0, 1, z, x1, 1, z, x0, -1, z, x1, 1, z, x1, -1, z, x0, -1, z

// The left third at 0.4, the middle third at 0.6, the whole target at 0.45, the left half at 0.3 and the whole target
// at 0.5.
static const float depth_quads[] = {
    QUAD(-1, -1.0f / 3, 0.4f), QUAD(-1.0f / 3, 1.0f / 3, 0.6f), QUAD(-1, 1, 0.45f), QUAD(-1, 0, 0.3f),
    QUAD(-1, 1, 0.5f),
};

// A pipeline of depth_wgsl's fragment, NULL for depth only, into the screen format, unless depth only, and DEPTH32F,
// tested LESS, written if write.
static cog_gfx_pipeline_desc depth_desc(cog_gfx_shader shader, const char *fragment, bool write) {
    return (cog_gfx_pipeline_desc){
        .shader = shader,
        .vertex = "at",
        .fragment = fragment,
        .buffers[0] = {.stride = 12, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X3, 0}}},
        .color[0] = fragment ? COG_GFX_FORMAT_BGRA8_SRGB : COG_GFX_FORMAT_NONE,
        .depth = COG_GFX_FORMAT_DEPTH32F,
        .depth_write = write,
    };
}

// Red at 0.4 and green at 0.6 over depth cleared to 0.5, then, once second is set, blue at 0.45 in a second pass
// keeping both.
static void render_depth(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 0, 1}},
                                        .depth = {.texture = scene.textures[0], .clear = {0.5f}}});
    if (scene.ready) {
        gfx_api->set_vertex_buffers(&scene.vertices, 1);
        gfx_api->set_pipeline(scene.draw[0]);
        gfx_api->draw(0, 6, 0, 1);
        gfx_api->set_pipeline(scene.draw[1]);
        gfx_api->draw(6, 6, 0, 1);
    }
    gfx_api->pass_end();
    if (scene.ready && scene.second) {
        gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .keep = true},
                                            .depth = {.texture = scene.textures[0], .keep = true}});
        gfx_api->set_vertex_buffers(&scene.vertices, 1);
        gfx_api->set_pipeline(scene.draw[2]);
        gfx_api->draw(12, 6, 0, 1);
        gfx_api->pass_end();
    }
    probe_read(target);
}

static void testing_depth(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), depth_wgsl, nullptr, 0);
    scene.vertices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(depth_quads));
    scene.textures[0] = target_2d(COG_GFX_FORMAT_DEPTH32F, (cog_size){30, 10});
    cog_gfx_pipeline_desc desc = depth_desc(shader, "red", true);
    CREATE_READY(scene.draw[0], &desc);
    desc = depth_desc(shader, "green", true);
    CREATE_READY(scene.draw[1], &desc);
    desc = depth_desc(shader, "blue", false);
    CREATE_READY(scene.draw[2], &desc);
    scene.ready = true;
    // 0.4 passes and 0.6 does not.
    PROBE({5, 5, RED}, {15, 5, BLACK}, {25, 5, BLACK});
    // The next pass keeps red, and the depth 0.4 under it, which stops 0.45, while 0.5 elsewhere lets it through.
    scene.second = true;
    PROBE({5, 5, RED}, {15, 5, BLUE}, {25, 5, BLUE});
}

BODY(testing_depth)

TEST_CHILD(tests_depth) {
    test_register_builtins();
    test_get_apis();
    run_offscreen((cog_size){30, 10}, render_depth, body_testing_depth);
}

TEST(depth_cleared_to_half_passes_a_less_draw_at_0_4_and_stops_one_at_0_6_and_keep_carries_colour_and_depth_on) {
    struct test_child child;
    SPAWN(tests_depth, &child);
    check_child(&child);
}

// ---- a four-sample triangle resolved into a plain texture

static const char triangle_wgsl[] =
    "@vertex fn at(@location(0) position: vec2f) -> @builtin(position) vec4f { return vec4f(position, 0, 1); }\n"
    "@fragment fn white() -> @location(0) vec4f { return vec4f(1); }\n";

// The texture at binding 0 shown pixel for pixel.
static const char show_wgsl[] =
    FULL_WGSL "@group(0) @binding(0) var picture: texture_2d<f32>;\n"
              "@fragment fn show(@builtin(position) p: vec4f) -> @location(0) vec4f {\n"
              "    return vec4f(textureLoad(picture, vec2i(p.xy), 0).rgb, 1);\n"
              "}\n";

// The lower left half of the target, below its diagonal from the top left corner to the bottom right one.
static const float triangle[] = {-1, 1, 1, -1, -1, -1};

static void render_resolved(void *, cog_gfx_texture target) {
    if (scene.ready) {
        gfx_api->pass_begin(&(cog_gfx_pass){
            .color[0] = {.texture = scene.textures[0], .resolve = scene.textures[1], .clear = {0, 0, 0, 1}}});
        gfx_api->set_pipeline(scene.draw[0]);
        gfx_api->set_vertex_buffers(&scene.vertices, 1);
        gfx_api->draw(0, 3, 0, 1);
        gfx_api->pass_end();
    }
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (scene.ready) {
        gfx_api->set_pipeline(scene.show);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = scene.textures[1]});
        gfx_api->draw(0, 3, 0, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

static void resolving(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), triangle_wgsl, nullptr, 0);
    cog_gfx_shader shower = gfx_api->shader_create(core_api->new_resource_id(), show_wgsl, nullptr, 0);
    scene.vertices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(triangle));
    scene.textures[0] = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){
            .format = COG_GFX_FORMAT_RGBA8, .size = {20, 20}, .samples = 4, .render_target = true});
    scene.textures[1] = target_2d(COG_GFX_FORMAT_RGBA8, (cog_size){20, 20});
    cog_gfx_pipeline_desc white = {
        .shader = shader,
        .vertex = "at",
        .fragment = "white",
        .buffers[0] = {.stride = 8, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}}},
        .color[0] = COG_GFX_FORMAT_RGBA8,
        .samples = 4,
    };
    CREATE_READY(scene.draw[0], &white);
    cog_gfx_pipeline_desc show = full_desc(shower, "show", COG_GFX_FORMAT_BGRA8_SRGB);
    CREATE_READY(scene.show, &show);
    scene.ready = true;
    // Half the samples of a pixel on the diagonal are covered, and resolve to half white, sRGB-encoded on the screen.
    uint8_t half = srgb_byte(0.5);
    PROBE({2, 10, {255, 255, 255, 255}}, {10, 2, BLACK}, {5, 5, {half, half, half, 255}, 3},
          {14, 14, {half, half, half, 255}, 3});
}

BODY(resolving)

TEST_CHILD(resolves) {
    test_register_builtins();
    test_get_apis();
    run_offscreen((cog_size){20, 20}, render_resolved, body_resolving);
}

TEST(a_four_sample_triangle_resolved_into_a_plain_texture_gives_blended_pixels_along_its_edge) {
    struct test_child child;
    SPAWN(resolves, &child);
    check_child(&child);
}

// ---- a pass that draws nothing and resolves what it keeps

static bool clears_depth;

// A colour into four samples, then a pass that keeps and resolves it, draws nothing and clears another attachment: red
// and a second colour, or green and a depth.
static void render_undrawn(void *, cog_gfx_texture) {
    const cog_vec4 color = clears_depth ? (cog_vec4){0, 1, 0, 1} : (cog_vec4){1, 0, 0, 1};
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = scene.textures[0], .clear = color}});
    gfx_api->pass_end();
    cog_gfx_pass pass = {.color[0] = {.texture = scene.textures[0], .resolve = scene.textures[1], .keep = true}};
    if (clears_depth)
        pass.depth = (cog_gfx_attachment){.texture = scene.textures[3], .clear = {1}};
    else
        pass.color[1] = (cog_gfx_attachment){.texture = scene.textures[2]};
    gfx_api->pass_begin(&pass);
    gfx_api->pass_end();
    probe_read(scene.textures[1]);
}

static void resolving_undrawn(void) {
    static const cog_gfx_format formats[] = {COG_GFX_FORMAT_BGRA8_SRGB, COG_GFX_FORMAT_BGRA8_SRGB,
                                             COG_GFX_FORMAT_BGRA8_SRGB, COG_GFX_FORMAT_DEPTH32F};
    for (int i = 0; i < 4; i++)
        scene.textures[i] = gfx_api->texture_create(
            core_api->new_resource_id(),
            &(cog_gfx_texture_desc){
                .format = formats[i], .size = {20, 20}, .samples = i == 1 ? 1 : 4, .render_target = true});
    PROBE({10, 10, RED});
    clears_depth = true;
    PROBE({10, 10, GREEN});
}

BODY(resolving_undrawn)

TEST_CHILD(resolves_undrawn) {
    test_register_builtins();
    test_get_apis();
    run_offscreen((cog_size){20, 20}, render_undrawn, body_resolving_undrawn);
}

TEST(a_kept_four_sample_colour_is_resolved_by_a_pass_that_clears_another_attachment_and_draws_nothing) {
    struct test_child child;
    SPAWN(resolves_undrawn, &child);
    check_child(&child);
}

// ---- a depth-only pipeline filling a depth target a later pass tests against

// Depth only, 0.3 over the left half of depth cleared to 1; then blue at 0.5, tested against it.
static void render_depth_only(void *, cog_gfx_texture target) {
    if (scene.ready) {
        gfx_api->pass_begin(&(cog_gfx_pass){.depth = {.texture = scene.textures[0], .clear = {1}}});
        gfx_api->set_pipeline(scene.draw[0]);
        gfx_api->set_vertex_buffers(&scene.vertices, 1);
        gfx_api->draw(18, 6, 0, 1);
        gfx_api->pass_end();
    }
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 0, 1}},
                                        .depth = {.texture = scene.textures[0], .keep = true}});
    if (scene.ready) {
        gfx_api->set_pipeline(scene.draw[1]);
        gfx_api->set_vertex_buffers(&scene.vertices, 1);
        gfx_api->draw(24, 6, 0, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

static void filling_depth_only(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), depth_wgsl, nullptr, 0);
    scene.vertices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(depth_quads));
    scene.textures[0] = target_2d(COG_GFX_FORMAT_DEPTH32F, (cog_size){20, 20});
    cog_gfx_pipeline_desc desc = depth_desc(shader, nullptr, true);
    CREATE_READY(scene.draw[0], &desc);
    desc = depth_desc(shader, "blue", false);
    CREATE_READY(scene.draw[1], &desc);
    scene.ready = true;
    PROBE({5, 10, BLACK}, {15, 10, BLUE}, {0, 0, BLACK}, {19, 19, BLUE});
}

BODY(filling_depth_only)

TEST_CHILD(fills_depth_only) {
    test_register_builtins();
    test_get_apis();
    run_offscreen((cog_size){20, 20}, render_depth_only, body_filling_depth_only);
}

TEST(a_depth_only_pipeline_fills_a_depth_target_that_a_later_pass_tests_against) {
    struct test_child child;
    SPAWN(fills_depth_only, &child);
    check_child(&child);
}

// ---- a depth-only pipeline with a colour target, drawn in a pass with colour: depth written, colour untouched

// In one pass over black and depth cleared to 1: depth only, 0.3 over the left half, then blue at 0.5 tested against
// it.
static void render_depth_among_colour(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 0, 1}},
                                        .depth = {.texture = scene.textures[0], .clear = {1}}});
    if (scene.ready) {
        gfx_api->set_vertex_buffers(&scene.vertices, 1);
        gfx_api->set_pipeline(scene.draw[0]);
        gfx_api->draw(18, 6, 0, 1);
        gfx_api->set_pipeline(scene.draw[1]);
        gfx_api->draw(24, 6, 0, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

static void filling_depth_among_colour(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), depth_wgsl, nullptr, 0);
    scene.vertices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(depth_quads));
    scene.textures[0] = target_2d(COG_GFX_FORMAT_DEPTH32F, (cog_size){20, 20});
    cog_gfx_pipeline_desc desc = depth_desc(shader, nullptr, true);
    desc.color[0] = COG_GFX_FORMAT_BGRA8_SRGB;
    CREATE_READY(scene.draw[0], &desc);
    // It keeps its colour target, so it fits the pass.
    const cog_gfx_pipeline_object *kept = cog_gfx_pipeline_ready(scene.draw[0], "test");
    CHECK(kept);
    CHECK_EQ_INT(COG_GFX_FORMAT_BGRA8_SRGB, kept->desc.color[0]);
    CHECK_EQ_PTR(nullptr, kept->desc.fragment);
    desc = depth_desc(shader, "blue", false);
    CREATE_READY(scene.draw[1], &desc);
    scene.ready = true;
    PROBE({5, 10, BLACK}, {15, 10, BLUE}, {0, 0, BLACK}, {19, 19, BLUE});
}

BODY(filling_depth_among_colour)

TEST_CHILD(fills_depth_among_colour) {
    test_register_builtins();
    test_get_apis();
    run_offscreen((cog_size){20, 20}, render_depth_among_colour, body_filling_depth_among_colour);
}

TEST(a_depth_only_pipeline_with_a_colour_target_writes_depth_and_no_colour_in_a_pass_drawing_colour) {
    struct test_child child;
    SPAWN(fills_depth_among_colour, &child);
    check_child(&child);
}

// ---- viewport and scissor, reset by the next pass

// Red in the top left quadrant's viewport and green in the bottom right one's scissor, then blue added everywhere in a
// second pass.
static void render_rectangles(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 0, 1}}});
    if (scene.ready) {
        gfx_api->set_viewport((cog_rect){0, 0, 10, 10});
        gfx_api->set_pipeline(scene.draw[0]);
        gfx_api->draw(0, 3, 0, 1);
        gfx_api->set_viewport((cog_rect){0, 0, 20, 20});
        gfx_api->set_scissor((cog_rect){10, 10, 10, 10});
        gfx_api->set_pipeline(scene.draw[1]);
        gfx_api->draw(0, 3, 0, 1);
    }
    gfx_api->pass_end();
    if (scene.ready) {
        gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .keep = true}});
        gfx_api->set_pipeline(scene.draw[2]);
        gfx_api->draw(0, 3, 0, 1);
        gfx_api->pass_end();
    }
    probe_read(target);
}

static void limiting_rectangles(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), full_wgsl, nullptr, 0);
    cog_gfx_pipeline_desc desc = full_desc(shader, "red", COG_GFX_FORMAT_BGRA8_SRGB);
    CREATE_READY(scene.draw[0], &desc);
    desc = full_desc(shader, "green", COG_GFX_FORMAT_BGRA8_SRGB);
    CREATE_READY(scene.draw[1], &desc);
    desc = full_desc(shader, "blue", COG_GFX_FORMAT_BGRA8_SRGB);
    desc.blend[0] = COG_GFX_BLEND_ADD;
    CREATE_READY(scene.draw[2], &desc);
    scene.ready = true;
    PROBE({0, 0, MAGENTA}, {9, 9, MAGENTA}, {10, 10, CYAN}, {19, 19, CYAN}, {10, 9, BLUE}, {9, 10, BLUE},
          {15, 5, BLUE}, {5, 15, BLUE});
}

BODY(limiting_rectangles)

TEST_CHILD(limits_rectangles) {
    test_register_builtins();
    test_get_apis();
    run_offscreen((cog_size){20, 20}, render_rectangles, body_limiting_rectangles);
}

TEST(the_viewport_and_scissor_limit_a_draw_to_their_rectangles_and_the_next_pass_draws_to_the_whole_target) {
    struct test_child child;
    SPAWN(limits_rectangles, &child);
    check_child(&child);
}

// ---- a draw sampling a texture its pass renders into

static struct {
    bool tried;
    char error[160];
} sampled;

// Green into the texture, with a draw sampling it there once, then the texture shown.
static void render_sampled(void *, cog_gfx_texture target) {
    if (scene.ready) {
        gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = scene.textures[0], .clear = {0, 1, 0, 1}}});
        if (!sampled.tried) {
            sampled.tried = true;
            gfx_api->set_pipeline(scene.draw[0]);
            gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = scene.textures[0]});
            gfx_api->draw(0, 3, 0, 1);
            snprintf(sampled.error, sizeof sampled.error, "%s", core_api->get_last_error());
        }
        gfx_api->pass_end();
    }
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (scene.ready) {
        gfx_api->set_pipeline(scene.show);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = scene.textures[0]});
        gfx_api->draw(0, 3, 0, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

static void sampling_what_renders(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), show_wgsl, nullptr, 0);
    scene.textures[0] = target_2d(COG_GFX_FORMAT_RGBA8, (cog_size){20, 20});
    cog_gfx_pipeline_desc desc = full_desc(shader, "show", COG_GFX_FORMAT_RGBA8);
    CREATE_READY(scene.draw[0], &desc);
    desc = full_desc(shader, "show", COG_GFX_FORMAT_BGRA8_SRGB);
    CREATE_READY(scene.show, &desc);
    scene.ready = true;
    // The texture keeps its clear, and the later pass samples it.
    PROBE({0, 0, GREEN}, {10, 10, GREEN}, {19, 19, GREEN});
    CHECK(sampled.tried);
    CHECK_EQ_STR("gfx_api->draw: the binding \"picture\" at group 0, binding 0 is a texture the pass renders into",
                 sampled.error);
}

BODY(sampling_what_renders)

TEST_CHILD(samples_what_renders) {
    test_register_builtins();
    test_get_apis();
    run_offscreen((cog_size){20, 20}, render_sampled, body_sampling_what_renders);
}

TEST(a_draw_binding_a_texture_its_pass_renders_into_does_nothing_and_logs_it_and_a_later_pass_samples_it) {
    struct test_child child;
    SPAWN(samples_what_renders, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: gfx_api->draw: the binding \"picture\" at group 0, binding 0 is a texture the pass renders "
                 "into\n",
                 after_version(&child));
}

// ---- refused passes, the frame's other passes still drawing

static const char *const refusals[] = {
    "gfx_api->pass_begin: pass is NULL",
    "gfx_api->pass_begin: pass->depth.clear.x is 2, outside 0 to 1",
    "gfx_api->pass_begin: pass->color[1] is {10, 10}, pass->color[0] {20, 20}",
    "gfx_api->pass_begin: pass->color[0].texture was not created with render_target",
    "gfx_api->pass_begin: pass->color[0].mip 2 is past the texture's 2 mips",
    "gfx_api->pass_begin: pass->color[0].layer 3 is past the 3 layers of mip 0",
    "gfx_api->pass_begin: pass->color[0].resolve is RGBA16F, the texture RGBA8",
    "gfx_api->pass_begin: pass->color[0].resolve is {10, 10} at mip 0, the texture {20, 20}",
    "gfx_api->pass_begin: pass->depth.texture is RGBA8, not a depth format",
    "gfx_api->pass_begin: pass->color[1] renders into the mip and layer pass->color[0] does",
    "gfx_api->pass_end: no pass is begun",
    "gfx_api->pass_begin: a pass is begun already: end it first",
    "gfx_api->set_viewport: rect {0, 0, 30, 20} is not inside the pass's {20, 20} target",
    "gfx_api->set_scissor: rect {-1, 0, 5, 5} is not inside the pass's {20, 20} target",
};

constexpr int refusal_count = sizeof refusals / sizeof refusals[0];

static struct {
    bool tried;
    char errors[refusal_count][160];
} refused;

// Keeps the last error as the refusal at i.
static void keep_error(int i) {
    snprintf(refused.errors[i], sizeof refused.errors[i], "%s", core_api->get_last_error());
}

// Begins pass, which is refused, draws in it, which does nothing silently, and ends it, keeping the error as the
// refusal at i.
static void refuse(const cog_gfx_pass *pass, int i) {
    gfx_api->pass_begin(pass);
    gfx_api->set_pipeline(scene.draw[0]);
    gfx_api->set_viewport((cog_rect){0, 0, 1, 1});
    gfx_api->draw(0, 3, 0, 1);
    gfx_api->pass_end();
    keep_error(i);
}

// Red over the whole target in the first pass, then, in the frame PROBE reads, every refusal, and green over the
// whole target in a pass of its own.
static void render_refused(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (scene.ready) {
        gfx_api->set_pipeline(scene.draw[0]);
        gfx_api->draw(0, 3, 0, 1);
    }
    gfx_api->pass_end();
    if (!scene.ready || refused.tried || !probe.wanted) {
        probe_read(target);
        return;
    }
    refused.tried = true;
    cog_gfx_texture *t = scene.textures;
    refuse(nullptr, 0);
    refuse(&(cog_gfx_pass){.color[0] = {.texture = target}, .depth = {.texture = t[7], .clear = {2}}}, 1);
    refuse(&(cog_gfx_pass){.color = {{.texture = target}, {.texture = t[0]}}}, 2);
    refuse(&(cog_gfx_pass){.color[0] = {.texture = t[1]}}, 3);
    refuse(&(cog_gfx_pass){.color[0] = {.texture = t[2], .mip = 2}}, 4);
    refuse(&(cog_gfx_pass){.color[0] = {.texture = t[3], .layer = 3}}, 5);
    refuse(&(cog_gfx_pass){.color[0] = {.texture = t[4], .resolve = t[5]}}, 6);
    refuse(&(cog_gfx_pass){.color[0] = {.texture = t[4], .resolve = t[0]}}, 7);
    refuse(&(cog_gfx_pass){.color[0] = {.texture = target}, .depth = {.texture = t[6]}}, 8);
    refuse(&(cog_gfx_pass){.color = {{.texture = t[3], .layer = 1}, {.texture = t[3], .layer = 1}}}, 9);
    gfx_api->pass_end();
    keep_error(10);
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .keep = true}});
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target}});
    keep_error(11);
    gfx_api->set_viewport((cog_rect){0, 0, 30, 20});
    keep_error(12);
    gfx_api->set_scissor((cog_rect){-1, 0, 5, 5});
    keep_error(13);
    gfx_api->set_pipeline(scene.draw[1]);
    gfx_api->draw(0, 3, 0, 1);
    gfx_api->pass_end();
    probe_read(target);
}

static void refusing_passes(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), full_wgsl, nullptr, 0);
    cog_gfx_texture *t = scene.textures;
    t[0] = target_2d(COG_GFX_FORMAT_RGBA8, (cog_size){10, 10});
    t[1] = gfx_api->texture_create(core_api->new_resource_id(),
                                   &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {20, 20}});
    t[2] = target_of(COG_GFX_TEXTURE_2D, COG_GFX_FORMAT_RGBA8, (cog_size){20, 20}, 0, 2);
    t[3] = target_of(COG_GFX_TEXTURE_2D_ARRAY, COG_GFX_FORMAT_RGBA8, (cog_size){20, 20}, 3, 0);
    t[4] = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){
            .format = COG_GFX_FORMAT_RGBA8, .size = {20, 20}, .samples = 4, .render_target = true});
    t[5] = target_2d(COG_GFX_FORMAT_RGBA16F, (cog_size){20, 20});
    t[6] = target_2d(COG_GFX_FORMAT_RGBA8, (cog_size){20, 20});
    t[7] = target_2d(COG_GFX_FORMAT_DEPTH32F, (cog_size){20, 20});
    cog_gfx_pipeline_desc desc = full_desc(shader, "red", COG_GFX_FORMAT_BGRA8_SRGB);
    CREATE_READY(scene.draw[0], &desc);
    desc = full_desc(shader, "green", COG_GFX_FORMAT_BGRA8_SRGB);
    CREATE_READY(scene.draw[1], &desc);
    scene.ready = true;
    PROBE({0, 0, GREEN}, {10, 10, GREEN}, {19, 19, GREEN});
    CHECK(refused.tried);
    for (int i = 0; i < refusal_count; i++) CHECK_EQ_STR(refusals[i], refused.errors[i]);
    // The frames after draw as before.
    PROBE({0, 0, RED}, {19, 19, RED});
}

BODY(refusing_passes)

TEST_CHILD(refuses_passes) {
    test_register_builtins();
    test_get_apis();
    run_offscreen((cog_size){20, 20}, render_refused, body_refusing_passes);
}

TEST(each_refused_pass_does_nothing_and_logs_why_while_the_frames_other_passes_still_draw) {
    struct test_child child;
    SPAWN(refuses_passes, &child);
    CHECK_EQ_INT(0, child.exit_code);
    char expected[2048] = "";
    for (int i = 0; i < refusal_count; i++) {
        strcat(expected, "ERROR: ");
        strcat(expected, refusals[i]);
        strcat(expected, "\n");
    }
    CHECK_EQ_STR(expected, after_version(&child));
}
