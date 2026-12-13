// Pipelines, bindings and draws (api.md, Pipelines and Drawing; architecture.md, Graphics, Shaders and pipelines,
// Bindings, and Passes and drawing; Resources): creates refused and handle 0 ignored, in this process; then, each in a
// child stepping an offscreen cog_test_run, a textured quad read back exactly and blended ALPHA, a pipeline created
// inside the render callback ready at once, pipelines PENDING, READY and FAILED with their shaders or an entry point
// they lack, draws of a shader or texture still loading drawing nothing until they are ready, and draws refused
// outside a pass, missing a binding or with a stale pipeline.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"
#include "cog_test.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const char quad_wgsl[] = "@group(0) @binding(0) var picture: texture_2d<f32>;\n"
                                "@group(0) @binding(1) var nearest: sampler;\n"
                                "struct Out { @builtin(position) position: vec4f, @location(0) uv: vec2f }\n"
                                "@vertex fn vs(@location(0) position: vec2f, @location(1) uv: vec2f) -> Out {\n"
                                "    return Out(vec4f(position, 0, 1), uv);\n"
                                "}\n"
                                "@fragment fn fs(in: Out) -> @location(0) vec4f {\n"
                                "    return textureSample(picture, nearest, in.uv);\n"
                                "}\n"
                                "@fragment fn fs_half(in: Out) -> @location(0) vec4f {\n"
                                "    return vec4f(textureSample(picture, nearest, in.uv).rgb, 0.5);\n"
                                "}\n";

// A quad's pipeline from shader: position and uv, two floats each, in one vertex buffer, into the screen format.
static cog_gfx_pipeline_desc quad_desc(cog_gfx_shader shader, const char *fragment, cog_gfx_blend blend) {
    return (cog_gfx_pipeline_desc){
        .shader = shader,
        .vertex = "vs",
        .fragment = fragment,
        .buffers[0] = {.stride = 16,
                       .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}, {1, COG_GFX_VERTEX_FLOAT32X2, 8}}},
        .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
        .blend[0] = blend,
    };
}

// ---- refused creates and handle 0, with no device

TEST(a_pipeline_with_no_desc_no_shader_or_what_is_not_built_yet_is_0_and_sets_the_last_error) {
    static const char *const refusals[] = {
        "cog_gfx_pipeline_create: desc is NULL",
        "cog_gfx_pipeline_create: desc->shader is 0",
        "cog_gfx_pipeline_create: desc->vertex is NULL",
        "cog_gfx_pipeline_create: culling is not supported yet",
        "cog_gfx_pipeline_create: a blend other than NONE and ALPHA is not supported yet",
        "cog_gfx_pipeline_create: depth is not supported yet",
        "cog_gfx_pipeline_create: a vertex format other than FLOAT32 to FLOAT32X4 is not supported yet",
    };
    for (size_t i = 0; i < sizeof refusals / sizeof refusals[0]; i++) EXPECT_ERROR(refusals[i]);
    cog_gfx_shader shader = {1};
    cog_gfx_pipeline_desc descs[] = {
        quad_desc((cog_gfx_shader){}, "fs", COG_GFX_BLEND_NONE),
        quad_desc(shader, "fs", COG_GFX_BLEND_NONE),
        quad_desc(shader, "fs", COG_GFX_BLEND_NONE),
        quad_desc(shader, "fs", COG_GFX_BLEND_ADD),
        quad_desc(shader, "fs", COG_GFX_BLEND_NONE),
        quad_desc(shader, "fs", COG_GFX_BLEND_NONE),
    };
    descs[1].vertex = nullptr;
    descs[2].cull = COG_GFX_CULL_BACK;
    descs[4].depth = COG_GFX_FORMAT_DEPTH32F;
    descs[5].buffers[0].attributes[1].format = COG_GFX_VERTEX_UNORM8X4;
    CHECK_EQ_UINT(0, cog_gfx_pipeline_create(cog_new_resource_id(), nullptr).id);
    CHECK_EQ_STR(refusals[0], cog_get_last_error());
    for (size_t i = 0; i < sizeof descs / sizeof descs[0]; i++) {
        CHECK_EQ_UINT(0, cog_gfx_pipeline_create(cog_new_resource_id(), &descs[i]).id);
        CHECK_EQ_STR(refusals[i + 1], cog_get_last_error());
    }
}

TEST(pipeline_calls_ignore_handle_0_silently) {
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_pipeline_get_state((cog_gfx_pipeline){}));
    cog_gfx_pipeline_destroy((cog_gfx_pipeline){});
}

TEST(a_draw_outside_the_render_callback_does_nothing_and_sets_the_last_error_naming_it) {
    EXPECT_ERROR("cog_gfx_draw: valid only inside the render callback");
    cog_gfx_draw(0, 6, 1);
    CHECK_EQ_STR("cog_gfx_draw: valid only inside the render callback", cog_get_last_error());
}

#if TARGET_OS_OSX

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

// The quad: two triangles over the middle half of the target, each side of its texels 5 pixels, top left first.
static const float vertices[] = {
    -0.5f, 0.5f, 0, 0, 0.5f, 0.5f, 1, 0, -0.5f, -0.5f, 0, 1,
    0.5f, 0.5f, 1, 0, 0.5f, -0.5f, 1, 1, -0.5f, -0.5f, 0, 1,
};

// A 2 by 2 RGBA8 texture: red, green on top, blue, yellow below.
static const uint8_t texels[] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 0, 255};

static const cog_gfx_texture_desc texels_desc = {
    .format = COG_GFX_FORMAT_RGBA8,
    .size = {2, 2},
    .data = {texels, sizeof texels},
};

// What the render callback draws: the quad once its pipeline is given, with clear around it.
static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_buffer vertices;
    cog_gfx_texture texture;
    cog_gfx_sampler sampler;
    cog_vec4 clear;
} quad;

static void render_quad(void *, cog_gfx_texture target) {
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = quad.clear}});
    if (quad.pipeline.id) {
        cog_gfx_set_pipeline(quad.pipeline);
        cog_gfx_set_vertex_buffers(&quad.vertices, 1);
        cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = quad.texture});
        cog_gfx_set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.sampler = quad.sampler});
        cog_gfx_draw(0, 6, 1);
    }
    cog_gfx_pass_end();
    probe_read(target);
}

// Makes the quad's vertices, texture and nearest sampler, cleared around with clear.
static void make_resources(cog_vec4 clear) {
    quad.clear = clear;
    quad.vertices = cog_gfx_buffer_create(cog_new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
    quad.texture = cog_gfx_texture_create(cog_new_resource_id(), &texels_desc);
    quad.sampler = cog_gfx_sampler_create(cog_new_resource_id(), &(cog_gfx_sampler_desc){
                                                                     .filter = COG_GFX_FILTER_NEAREST,
                                                                     .mip_filter = COG_GFX_FILTER_NEAREST,
                                                                     .address = COG_GFX_ADDRESS_CLAMP,
                                                                 });
}

// Makes the quad's resources, and its pipeline from a new shader's fragment entry point blended with blend: the
// shader's handle.
static cog_gfx_shader make_quad(cog_vec4 clear, const char *fragment, cog_gfx_blend blend) {
    make_resources(clear);
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), quad_wgsl, nullptr, 0);
    cog_gfx_pipeline_desc desc = quad_desc(shader, fragment, blend);
    quad.pipeline = cog_gfx_pipeline_create(cog_new_resource_id(), &desc);
    return shader;
}

// Steps while pipeline reads PENDING, as its shader is preprocessed in the background, reflected and compiled, for
// as many steps as that takes: false if the engine quits first.
static bool settle(cog_gfx_pipeline pipeline) {
    while (cog_gfx_pipeline_get_state(pipeline) == COG_RESOURCE_PENDING)
        if (!cog_test_step()) return false;
    return true;
}

// Clear magenta, in BGRA order, as the target reads it.
#define MAGENTA {255, 0, 255, 255}

// The target cleared everywhere: the corners, the middle of an edge, and each quadrant's centre.
#define ALL_CLEAR                                                                                                      \
    {0, 0, MAGENTA}, {19, 19, MAGENTA}, {2, 10, MAGENTA}, {7, 7, MAGENTA}, {12, 7, MAGENTA}, {7, 12, MAGENTA},         \
        {12, 12, MAGENTA}

// Each texel's colour at its quadrant's centre, in BGRA order, and the clear colour around the quad.
#define QUAD_DRAWN                                                                                                     \
    {7, 7, {0, 0, 255, 255}}, {12, 7, {0, 255, 0, 255}}, {7, 12, {255, 0, 0, 255}}, {12, 12, {0, 255, 255, 255}},     \
        {0, 0, MAGENTA}, {19, 19, MAGENTA}, {2, 10, MAGENTA}, {10, 2, MAGENTA}

// ---- a textured quad, sampled nearest, read back exactly

static void drawing_the_quad(void) {
    make_quad((cog_vec4){1, 0, 1, 1}, "fs", COG_GFX_BLEND_NONE);
    CHECK(settle(quad.pipeline));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_pipeline_get_state(quad.pipeline));
    PROBE(QUAD_DRAWN);
}

BODY(drawing_the_quad)

TEST_CHILD(draws_a_textured_quad) {
    cog_on_render(render_quad, nullptr);
    run_offscreen(body_drawing_the_quad);
}

TEST(a_2x2_texture_sampled_nearest_on_two_triangles_reads_back_each_texel_at_its_quadrants_centre_and_clear_around) {
    struct test_child child;
    SPAWN(draws_a_textured_quad, &child);
    check_child(&child);
}

// ---- a pipeline created inside the render callback, ready at once

static cog_gfx_shader created_from;
static cog_resource_state state_once_created;

// Creates the quad's pipeline in the first frame its shader is ready, then draws it in the same frame.
static void render_creating(void *, cog_gfx_texture target) {
    if (!quad.pipeline.id && cog_gfx_shader_get_state(created_from) == COG_RESOURCE_READY) {
        cog_gfx_pipeline_desc desc = quad_desc(created_from, "fs", COG_GFX_BLEND_NONE);
        quad.pipeline = cog_gfx_pipeline_create(cog_new_resource_id(), &desc);
        state_once_created = cog_gfx_pipeline_get_state(quad.pipeline);
    }
    render_quad(nullptr, target);
}

static void creating_in_the_render_callback(void) {
    make_resources((cog_vec4){1, 0, 1, 1});
    created_from = cog_gfx_shader_create(cog_new_resource_id(), quad_wgsl, nullptr, 0);
    // The render callback creates the pipeline in the first frame the shader is ready.
    while (!quad.pipeline.id) CHECK(cog_test_step());
    PROBE(QUAD_DRAWN);
    CHECK_EQ_INT(COG_RESOURCE_READY, state_once_created);
}

BODY(creating_in_the_render_callback)

TEST_CHILD(creates_a_pipeline_in_the_render_callback) {
    cog_on_render(render_creating, nullptr);
    run_offscreen(body_creating_in_the_render_callback);
}

TEST(a_pipeline_created_inside_the_render_callback_reads_ready_before_it_returns_and_draws_in_that_frame) {
    struct test_child child;
    SPAWN(creates_a_pipeline_in_the_render_callback, &child);
    check_child(&child);
}

// ---- the quad blended ALPHA at half alpha over black

// value, linear from 0 to 1, sRGB-encoded in a byte, as the target stores it.
static uint8_t srgb_byte(double value) {
    double encoded = value <= 0.0031308 ? value * 12.92 : 1.055 * pow(value, 1 / 2.4) - 0.055;
    return (uint8_t)lround(encoded * 255);
}

static void blending_half_alpha(void) {
    make_quad((cog_vec4){0, 0, 0, 1}, "fs_half", COG_GFX_BLEND_ALPHA);
    CHECK(settle(quad.pipeline));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_pipeline_get_state(quad.pipeline));
    // Half the linear colour over black, within one step; alpha 0.5 + 1·(1 − 0.5).
    uint8_t half = srgb_byte(0.5);
    PROBE({7, 7, {0, 0, half, 255}, 1}, {12, 7, {0, half, 0, 255}, 1}, {7, 12, {half, 0, 0, 255}, 1},
          {12, 12, {0, half, half, 255}, 1}, {0, 0, {0, 0, 0, 255}});
}

BODY(blending_half_alpha)

TEST_CHILD(blends_the_quad) {
    cog_on_render(render_quad, nullptr);
    run_offscreen(body_blending_half_alpha);
}

TEST(the_quad_blended_alpha_at_half_alpha_over_black_reads_half_the_linear_colour_srgb_encoded_within_one_step) {
    struct test_child child;
    SPAWN(blends_the_quad, &child);
    check_child(&child);
}

// ---- PENDING with its shader, then READY; FAILED with a failed shader and for an entry point it lacks

static uint64_t failed_with_shader, failed_for_entry;

static void reading_states(void) {
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), quad_wgsl, nullptr, 0);
    cog_gfx_pipeline_desc desc = quad_desc(shader, "fs", COG_GFX_BLEND_NONE);
    cog_gfx_pipeline pipeline = cog_gfx_pipeline_create(cog_new_resource_id(), &desc);
    CHECK(pipeline.id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_shader_get_state(shader));
    // PENDING for as long as the shader is, which is preprocessed in the background for as many steps as it takes.
    while (cog_gfx_shader_get_state(shader) == COG_RESOURCE_PENDING) {
        CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_pipeline_get_state(pipeline));
        CHECK(cog_test_step());
    }
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_shader_get_state(shader));
    CHECK(settle(pipeline));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_pipeline_get_state(pipeline));

    cog_gfx_shader broken = cog_gfx_shader_create(
        cog_new_resource_id(), "@fragment fn fs() -> @location(0) vec4f { return undefined_color; }\n", nullptr, 0);
    desc = quad_desc(broken, "fs", COG_GFX_BLEND_NONE);
    cog_gfx_pipeline of_broken = cog_gfx_pipeline_create(cog_new_resource_id(), &desc);
    failed_with_shader = of_broken.id;
    CHECK(settle(of_broken));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_shader_get_state(broken));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_pipeline_get_state(of_broken));

    desc = quad_desc(shader, "fs", COG_GFX_BLEND_NONE);
    desc.vertex = "vs_missing";
    cog_gfx_pipeline lacking = cog_gfx_pipeline_create(cog_new_resource_id(), &desc);
    failed_for_entry = lacking.id;
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_pipeline_get_state(lacking));
    CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_pipeline_get_state(lacking));

    cog_gfx_pipeline_destroy(pipeline);
    cog_gfx_pipeline_destroy(of_broken);
    cog_gfx_pipeline_destroy(lacking);
    cog_gfx_shader_destroy(shader);
    cog_gfx_shader_destroy(broken);
    CHECK(cog_test_step());
}

BODY(reading_states)

TEST_CHILD(reads_pipeline_states) {
    run_offscreen(body_reading_states);
    printf("pipelines 0x%016llx 0x%016llx\n", (unsigned long long)failed_with_shader,
           (unsigned long long)failed_for_entry);
}

TEST(a_pipeline_reads_pending_with_its_shader_then_ready_and_failed_with_a_failed_shader_or_a_missing_entry_point) {
    struct test_child child;
    SPAWN(reads_pipeline_states, &child);
    CHECK_EQ_INT(0, child.exit_code);
    unsigned long long with_shader = 0, for_entry = 0;
    const char *handles = strstr(child.output, "pipelines 0x");
    CHECK(handles && sscanf(handles, "pipelines 0x%llx 0x%llx", &with_shader, &for_entry) == 2);
    char expected[256];
    // The broken shader's failure, then its pipeline's, then the missing entry point's, logged with the reason.
    const char *logs = after_version(&child);
    CHECK(strncmp(logs, "ERROR: shader 0x", 16) == 0 && strstr(logs, "undefined_color"));
    snprintf(expected, sizeof expected, "ERROR: pipeline 0x%016llx: its shader failed\n", with_shader);
    const char *with = strstr(logs, expected);
    CHECK(with);
    snprintf(expected, sizeof expected,
             "ERROR: pipeline 0x%016llx: its shader has no @vertex entry point \"vs_missing\"\n", for_entry);
    CHECK(strstr(with, expected));
}

// ---- a shader and a texture whose ids still load: their files held by a game file system

static const char held_shader[] = "held/quad.wgsl";
static const char held_texture[] = "held/texels.tex";

// The reads held, by path, until completed.
static struct {
    cog_mutex lock;
    struct held_read {
        const char *path;
        bool asked;
        cog_fs_request request;
    } reads[2];
} held = {.reads = {{held_shader + 5}, {held_texture + 5}}};

static void hold_read(void *, cog_fs_request request, const char *path) {
    cog_mutex_lock(&held.lock);
    for (int i = 0; i < 2; i++)
        if (strcmp(path, held.reads[i].path) == 0) {
            held.reads[i].asked = true;
            held.reads[i].request = request;
        }
    cog_mutex_unlock(&held.lock);
}

static void answer_none(void *, cog_fs_request request, const char *) {
    cog_fs_complete(request, COG_FS_NOT_FOUND);
}

// Steps until the read of reads[i] is asked, then completes it.
static bool release_read(int i) {
    for (;;) {
        cog_mutex_lock(&held.lock);
        bool asked = held.reads[i].asked;
        cog_mutex_unlock(&held.lock);
        if (asked) break;
        if (!cog_test_step()) return false;
    }
    cog_fs_complete_read(held.reads[i].request, COG_FS_OK, (cog_bytes){"held", 4});
    return true;
}

static void load_shader(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_shader_create(res, quad_wgsl, nullptr, 0);
}

static void load_texture(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_texture_create(res, &texels_desc);
}

static void waiting_for_loads(void) {
    cog_fs fs = cog_fs_create(&(cog_fs_reader){.read = hold_read, .stat = answer_none, .list = answer_none}, nullptr);
    cog_fs_mount_read_only(fs, "held", 10);
    make_resources((cog_vec4){1, 0, 1, 1});
    // A pipeline of a shader whose id still loads draws nothing, logging nothing, until the shader is ready.
    const char *ids[] = {held_shader};
    cog_resources_load(ids, 1);
    cog_gfx_shader shader = {cog_resource_id(held_shader).id};
    cog_gfx_pipeline_desc desc = quad_desc(shader, "fs", COG_GFX_BLEND_NONE);
    quad.pipeline = cog_gfx_pipeline_create(cog_new_resource_id(), &desc);
    CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_pipeline_get_state(quad.pipeline));
    PROBE(ALL_CLEAR);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_pipeline_get_state(quad.pipeline));
    CHECK(release_read(0));
    CHECK(settle(quad.pipeline));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_pipeline_get_state(quad.pipeline));
    PROBE(QUAD_DRAWN);
    // A texture bound whose id still loads is skipped, and the draw needing it draws nothing until it is ready.
    cog_gfx_texture_destroy(quad.texture);
    quad.texture = cog_gfx_texture_get(held_texture);
    PROBE(ALL_CLEAR);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_texture_get_state(quad.texture));
    CHECK(release_read(1));
    while (cog_gfx_texture_get_state(quad.texture) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_texture_get_state(quad.texture));
    PROBE(QUAD_DRAWN);
}

BODY(waiting_for_loads)

TEST_CHILD(draws_what_still_loads) {
    cog_on_resource_request("held/*.wgsl", true, load_shader, nullptr);
    cog_on_resource_request("held/*.tex", true, load_texture, nullptr);
    cog_on_render(render_quad, nullptr);
    run_offscreen(body_waiting_for_loads);
}

TEST(a_draw_with_a_shader_or_a_texture_still_loading_draws_nothing_and_logs_nothing_and_draws_once_they_are_ready) {
    struct test_child child;
    SPAWN(draws_what_still_loads, &child);
    check_child(&child);
}

// ---- draws refused: outside a pass, missing a binding, with a stale pipeline; handle 0 ignored

static struct {
    bool tried;
    cog_gfx_pipeline stale;
    char outside_pass[96], missing[128], stale_error[96], after_zero[128];
} refused;

// Tries the refused draws in the frame PROBE reads, once the quad's pipeline is ready, and draws the quad otherwise.
static void render_refused(void *, cog_gfx_texture target) {
    if (refused.tried || !probe.wanted || cog_gfx_pipeline_get_state(quad.pipeline) != COG_RESOURCE_READY) {
        render_quad(nullptr, target);
        return;
    }
    refused.tried = true;
    cog_gfx_set_pipeline(quad.pipeline);
    cog_gfx_draw(0, 6, 1);
    snprintf(refused.outside_pass, sizeof refused.outside_pass, "%s", cog_get_last_error());
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = quad.clear}});
    // The sampler is not set.
    cog_gfx_set_pipeline(quad.pipeline);
    cog_gfx_set_vertex_buffers(&quad.vertices, 1);
    cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = quad.texture});
    cog_gfx_draw(0, 6, 1);
    snprintf(refused.missing, sizeof refused.missing, "%s", cog_get_last_error());
    // A stale pipeline, set with the sampler, draws nothing.
    cog_gfx_set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.sampler = quad.sampler});
    cog_gfx_set_pipeline(refused.stale);
    snprintf(refused.stale_error, sizeof refused.stale_error, "%s", cog_get_last_error());
    cog_gfx_draw(0, 6, 1);
    // Handle 0 is ignored silently, leaving the stale one set.
    cog_gfx_set_pipeline((cog_gfx_pipeline){});
    cog_gfx_draw(0, 6, 1);
    snprintf(refused.after_zero, sizeof refused.after_zero, "%s", cog_get_last_error());
    cog_gfx_pass_end();
    probe_read(target);
}

static void refusing_draws(void) {
    cog_gfx_shader shader = make_quad((cog_vec4){1, 0, 1, 1}, "fs", COG_GFX_BLEND_NONE);
    cog_gfx_pipeline_desc desc = quad_desc(shader, "fs", COG_GFX_BLEND_NONE);
    refused.stale = cog_gfx_pipeline_create(cog_new_resource_id(), &desc);
    cog_gfx_pipeline_destroy(refused.stale);
    CHECK(settle(quad.pipeline));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_pipeline_get_state(quad.pipeline));
    PROBE(ALL_CLEAR);
    CHECK(refused.tried);
    CHECK_EQ_STR("cog_gfx_draw: valid only inside a pass: begin one first", refused.outside_pass);
    CHECK_EQ_STR("cog_gfx_draw: the binding \"nearest\" at group 0, binding 1 is not set", refused.missing);
    char expected[96];
    snprintf(expected, sizeof expected, "cog_gfx_set_pipeline: resource 0x%016llx is stale",
             (unsigned long long)refused.stale.id);
    CHECK_EQ_STR(expected, refused.stale_error);
    CHECK_EQ_STR(expected, refused.after_zero);
    // The next frames draw the quad as before.
    PROBE(QUAD_DRAWN);
}

BODY(refusing_draws)

TEST_CHILD(refuses_draws) {
    cog_on_render(render_refused, nullptr);
    run_offscreen(body_refusing_draws);
    printf("stale 0x%016llx\n", (unsigned long long)refused.stale.id);
}

TEST(draws_outside_a_pass_or_missing_a_binding_do_nothing_and_log_why_and_a_stale_pipeline_logs_its_stale_use) {
    struct test_child child;
    SPAWN(refuses_draws, &child);
    CHECK_EQ_INT(0, child.exit_code);
    unsigned long long stale = 0;
    const char *at = strstr(child.output, "stale 0x");
    CHECK(at && sscanf(at, "stale 0x%llx", &stale) == 1);
    char expected[512];
    snprintf(expected, sizeof expected,
             "ERROR: cog_gfx_draw: valid only inside a pass: begin one first\n"
             "ERROR: cog_gfx_draw: the binding \"nearest\" at group 0, binding 1 is not set\n"
             "ERROR: cog_gfx_set_pipeline: resource 0x%016llx is stale\n"
             "stale 0x%016llx\n",
             stale, stale);
    CHECK_EQ_STR(expected, after_version(&child));
}

#endif
