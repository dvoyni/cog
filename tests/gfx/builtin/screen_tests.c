// Render targets following the screen (api.md, Textures; architecture.md, Graphics, Resources): sizes scaled, descs
// cog does not build refused, and with no device one reading PENDING at {0, 0}, in this process; then, each in a child
// stepping an offscreen cog_test_run, targets made at the screen's size and scale, made again at a resize under their
// handles, cleared and drawn into in that step's render, sampled by the same handle before and after it, made again
// by no resize to the same size, and not once destroyed.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

TEST(a_screen_sized_texture_is_the_screens_size_times_its_scale_each_side_rounded_and_at_least_1) {
    cog_size half = cog_gfx_screen_scaled((cog_size){320, 200}, 0.5f);
    CHECK_EQ_INT(160, half.w);
    CHECK_EQ_INT(100, half.h);
    cog_size third = cog_gfx_screen_scaled((cog_size){100, 2}, 1.0f / 3);
    CHECK_EQ_INT(33, third.w);
    CHECK_EQ_INT(1, third.h);
}

static const struct {
    cog_gfx_texture_desc desc;
    const char *error;
} refusals[] = {
    {{.format = COG_GFX_FORMAT_RGBA8}, "size is {0, 0}, the screen's, without render_target: only a render target follows it"},
    {{.format = COG_GFX_FORMAT_RGBA8, .render_target = true, .screen_scale = -1}, "screen_scale is -1, not 0 or more"},
    {{.type = COG_GFX_TEXTURE_CUBE, .format = COG_GFX_FORMAT_RGBA8, .render_target = true},
     "type is CUBE for a texture of the screen's size: a cube's faces are square"},
    {{.format = COG_GFX_FORMAT_RGBA8, .render_target = true, .mips = 2},
     "mips is 2 for a texture of the screen's size, which has one"},
    {{.format = COG_GFX_FORMAT_RGBA8, .render_target = true, .mips = COG_GFX_ALL_MIPS},
     "mips is COG_GFX_ALL_MIPS for a texture of the screen's size, which has one"},
    {{.format = COG_GFX_FORMAT_RGBA8, .render_target = true, .data = {"rgba", 4}},
     "data is given for a texture of the screen's size, whose size is not known yet"},
};

TEST(size_0_0_without_render_target_a_cube_mips_data_or_a_negative_scale_return_0_set_the_last_error_and_log_it) {
    char error[160];
    for (size_t i = 0; i < sizeof refusals / sizeof *refusals; i++) {
        snprintf(error, sizeof error, "gfx_api->texture_create: %s", refusals[i].error);
        EXPECT_ERROR(strdup(error));
        CHECK_EQ_UINT(0, gfx_api->texture_create(core_api->new_resource_id(), &refusals[i].desc).id);
        CHECK_EQ_STR(error, core_api->get_last_error());
    }
}

TEST(with_no_window_nor_offscreen_target_a_screen_sized_target_reads_pending_and_size_0_0) {
    cog_gfx_texture target = gfx_api->texture_create(
        core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .render_target = true});
    CHECK(target.id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(target));
    cog_size size = gfx_api->texture_get_size(target);
    CHECK_EQ_INT(0, size.w);
    CHECK_EQ_INT(0, size.h);
    gfx_api->texture_destroy(target);
}

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// A screen-sized RGBA8 render target at scale.
static cog_gfx_texture make_target(float scale) {
    return gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8,
                                                                                .screen_scale = scale,
                                                                                .render_target = true});
}

static void step_until_ready(cog_gfx_texture texture) {
    while (gfx_api->texture_get_state(texture) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(texture));
}

// The GPU texture handle holds now.
static void *gpu_of(cog_gfx_texture texture) {
    const cog_gfx_object *object =
        core_api->resource_object(texture.id, &cog_gfx_texture_resource, "test", nullptr, nullptr);
    return object ? object->gpu : nullptr;
}

#define CHECK_SIZE(w_, h_, texture)                                                                                    \
    do {                                                                                                               \
        cog_size size_ = gfx_api->texture_get_size(texture);                                                           \
        CHECK_EQ_INT(w_, size_.w);                                                                                     \
        CHECK_EQ_INT(h_, size_.h);                                                                                     \
    } while (0)

// ---- Made at the screen's size, made again at a resize

static struct {
    cog_gfx_texture full, half;
    uint64_t renders;
} resized;

// Clears the full-sized target green and reads it.
static void render_clearing(void *, cog_gfx_texture) {
    resized.renders++;
    if (gfx_api->texture_get_state(resized.full) != COG_RESOURCE_READY) return;
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = resized.full, .clear = {0, 1, 0, 1}}});
    gfx_api->pass_end();
    probe_read(resized.full);
}

static void resizing(void) {
    resized.full = make_target(0);
    resized.half = make_target(0.5f);
    step_until_ready(resized.full);
    step_until_ready(resized.half);
    CHECK_SIZE(320, 200, resized.full);
    CHECK_SIZE(160, 100, resized.half);
    // A resize to the same size makes nothing again.
    uint32_t remakes = cog_gfx_screen_remakes;
    void *full_gpu = gpu_of(resized.full), *half_gpu = gpu_of(resized.half);
    platform_api->test_window_resize((cog_size){320, 200});
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(remakes, cog_gfx_screen_remakes);
    CHECK_EQ_PTR(full_gpu, gpu_of(resized.full));
    CHECK_EQ_PTR(half_gpu, gpu_of(resized.half));
    // A resize makes both again before the next step's render, which clears the full one and reads it back.
    platform_api->test_window_resize((cog_size){640, 400});
    uint64_t renders = resized.renders;
    PROBE({639, 399, {0, 255, 0, 255}}, {0, 0, {0, 255, 0, 255}});
    CHECK_EQ_UINT(renders + 1, resized.renders);
    CHECK_EQ_UINT(remakes + 2, cog_gfx_screen_remakes);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(resized.full));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(resized.half));
    CHECK_SIZE(640, 400, resized.full);
    CHECK_SIZE(320, 200, resized.half);
}

BODY(resizing)

TEST_CHILD(resizes_targets) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_clearing, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {320, 200}}, body_resizing, nullptr));
}

TEST(screen_sized_targets_read_the_screens_size_times_their_scale_and_after_a_resize_keep_their_handles_at_the_new) {
    struct test_child child;
    SPAWN(resizes_targets, &child);
    check_child(&child);
}

// ---- Destroyed before a resize

static void destroying(void) {
    cog_gfx_texture kept = make_target(0), destroyed = make_target(0);
    step_until_ready(kept);
    step_until_ready(destroyed);
    gfx_api->texture_destroy(destroyed);
    uint32_t remakes = cog_gfx_screen_remakes;
    platform_api->test_window_resize((cog_size){30, 20});
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(remakes + 1, cog_gfx_screen_remakes);
    CHECK_SIZE(30, 20, kept);
    // Stale, which this call logs.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(destroyed));
    char expected[96];
    snprintf(expected, sizeof expected, "gfx_api->texture_get_state: resource 0x%016llx is stale",
             (unsigned long long)destroyed.id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    printf("stale 0x%016llx\n", (unsigned long long)destroyed.id);
}

BODY(destroying)

TEST_CHILD(destroys_a_target) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {10, 10}}, body_destroying, nullptr));
}

TEST(a_screen_sized_target_destroyed_before_a_resize_is_not_made_again_and_its_handle_stays_stale) {
    struct test_child child;
    SPAWN(destroys_a_target, &child);
    CHECK_EQ_INT(0, child.exit_code);
    unsigned long long stale = 0;
    const char *at = strstr(child.output, "stale 0x");
    CHECK(at && sscanf(at, "stale 0x%llx", &stale) == 1);
    char expected[160];
    snprintf(expected, sizeof expected,
             "ERROR: gfx_api->texture_get_state: resource 0x%016llx is stale\nstale 0x%016llx\n", stale, stale);
    CHECK_EQ_STR(expected, after_version(&child));
}

// ---- Sampled by the same handle across a resize

static const char sampling_wgsl[] = "@group(0) @binding(0) var picture: texture_2d<f32>;\n"
                                    "@group(0) @binding(1) var nearest: sampler;\n"
                                    "struct Out { @builtin(position) position: vec4f, @location(0) uv: vec2f }\n"
                                    "@vertex fn vs(@builtin(vertex_index) i: u32) -> Out {\n"
                                    "    let uv = vec2f(f32(i & 1u) * 2, f32(i >> 1u) * 2);\n"
                                    "    return Out(vec4f(uv * vec2f(2, -2) + vec2f(-1, 1), 0, 1), uv);\n"
                                    "}\n"
                                    "@fragment fn fs(in: Out) -> @location(0) vec4f {\n"
                                    "    return textureSample(picture, nearest, in.uv);\n"
                                    "}\n";

static struct {
    cog_gfx_texture sampled;
    cog_gfx_sampler sampler;
    cog_gfx_pipeline pipeline;
    cog_vec4 colour; // what the sampled target is cleared to
} drawn;

// Clears the sampled target, then draws it over the whole screen, sampled, and reads the screen.
static void render_sampling(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = drawn.sampled, .clear = drawn.colour}});
    gfx_api->pass_end();
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target}});
    gfx_api->set_pipeline(drawn.pipeline);
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = drawn.sampled});
    gfx_api->set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.sampler = drawn.sampler});
    gfx_api->draw(0, 3, 1);
    gfx_api->pass_end();
    probe_read(target);
}

static void sampling(void) {
    drawn.sampled = make_target(0);
    drawn.sampler = gfx_api->sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){
                                                                       .filter = COG_GFX_FILTER_NEAREST,
                                                                       .mip_filter = COG_GFX_FILTER_NEAREST,
                                                                       .address = COG_GFX_ADDRESS_CLAMP,
                                                                   });
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), sampling_wgsl, nullptr, 0);
    drawn.pipeline = gfx_api->pipeline_create(
        core_api->new_resource_id(),
        &(cog_gfx_pipeline_desc){.shader = shader, .vertex = "vs", .fragment = "fs", .color[0] = COG_GFX_FORMAT_BGRA8_SRGB});
    drawn.colour = (cog_vec4){1, 0, 0, 1};
    while (gfx_api->pipeline_get_state(drawn.pipeline) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(drawn.pipeline));
    // Red in BGRA order, then green from the texture made again at the resize.
    PROBE({0, 0, {0, 0, 255, 255}}, {19, 19, {0, 0, 255, 255}});
    drawn.colour = (cog_vec4){0, 1, 0, 1};
    platform_api->test_window_resize((cog_size){40, 30});
    PROBE({0, 0, {0, 255, 0, 255}}, {20, 15, {0, 255, 0, 255}}, {39, 29, {0, 255, 0, 255}});
    CHECK_SIZE(40, 30, drawn.sampled);
}

BODY(sampling)

TEST_CHILD(samples_a_target_across_a_resize) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_sampling, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {20, 20}}, body_sampling, nullptr));
}

TEST(a_draw_sampling_a_screen_sized_target_by_the_same_handle_before_and_after_a_resize_samples_the_new_texture) {
    struct test_child child;
    SPAWN(samples_a_target_across_a_resize, &child);
    check_child(&child);
}
