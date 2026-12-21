// Samplers and the embedded textures and samplers (api.md, Samplers and Resources; architecture.md, Graphics and
// Resources): descs refused, in this process; then, each in a child stepping an offscreen cog_test_run and reading
// probe pixels, a texture magnified NEAREST and LINEAR, the three address modes over UVs from -1 to 2, mips sampled
// between two levels, a comparison sampler over a depth texture, anisotropy, and the embedded "cog:" textures and
// samplers, ready after the first step.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/resources.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

// ---- descs refused, with no device

static void check_refused(const cog_gfx_sampler_desc *desc, const char *error) {
    CHECK_EQ_UINT(0, gfx_api->sampler_create(core_api->new_resource_id(), desc).id);
    CHECK_EQ_STR(error, core_api->get_last_error());
}

TEST(a_sampler_with_no_desc_or_an_unknown_filter_address_or_compare_is_refused_with_why) {
    EXPECT_ERROR("gfx_api->sampler_create: desc is NULL");
    EXPECT_ERROR("gfx_api->sampler_create: filter is no cog_gfx_filter");
    EXPECT_ERROR("gfx_api->sampler_create: mip_filter is no cog_gfx_filter");
    EXPECT_ERROR("gfx_api->sampler_create: address is no cog_gfx_address");
    EXPECT_ERROR("gfx_api->sampler_create: compare is no cog_gfx_compare");
    check_refused(nullptr, "gfx_api->sampler_create: desc is NULL");
    check_refused(&(cog_gfx_sampler_desc){.filter = (cog_gfx_filter)2}, "gfx_api->sampler_create: filter is no cog_gfx_filter");
    check_refused(&(cog_gfx_sampler_desc){.mip_filter = (cog_gfx_filter)2},
                  "gfx_api->sampler_create: mip_filter is no cog_gfx_filter");
    check_refused(&(cog_gfx_sampler_desc){.address = (cog_gfx_address)3},
                  "gfx_api->sampler_create: address is no cog_gfx_address");
    check_refused(&(cog_gfx_sampler_desc){.compare = (cog_gfx_compare)9},
                  "gfx_api->sampler_create: compare is no cog_gfx_compare");
}

TEST(anisotropy_with_a_nearest_filter_or_mip_filter_is_refused_with_why_and_with_every_filter_linear_is_created) {
    EXPECT_ERROR("gfx_api->sampler_create: anisotropy 16 needs filter and mip_filter LINEAR");
    check_refused(&(cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_NEAREST, .anisotropy = 16},
                  "gfx_api->sampler_create: anisotropy 16 needs filter and mip_filter LINEAR");
    check_refused(&(cog_gfx_sampler_desc){.mip_filter = COG_GFX_FILTER_NEAREST, .anisotropy = 16},
                  "gfx_api->sampler_create: anisotropy 16 needs filter and mip_filter LINEAR");
    CHECK(gfx_api->sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){.anisotropy = 16}).id != 0);
    // 1 is off, so any filter takes it.
    CHECK(gfx_api->sampler_create(core_api->new_resource_id(),
                                  &(cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_NEAREST, .anisotropy = 1})
          .id != 0);
}

TEST(a_comparison_sampler_is_created) {
    CHECK(gfx_api->sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){.compare = COG_GFX_COMPARE_LESS}).id !=
          0);
}

TEST(an_embedded_id_holds_its_type_from_its_first_get_and_a_get_of_another_type_is_0) {
    EXPECT_ERROR("gfx_api->sampler_get: \"cog:textures/white\" holds a texture, not a sampler");
    CHECK(gfx_api->texture_get("cog:textures/white").id != 0);
    CHECK_EQ_UINT(core_api->resource_id("cog:textures/white").id, gfx_api->texture_get("cog:textures/white").id);
    CHECK_EQ_UINT(0, gfx_api->sampler_get("cog:textures/white").id);
}

// A full-target quad sampling picture with chosen: fs at its UVs, fs_level at mip level 0.25 there.
static const char sample_wgsl[] = "@group(0) @binding(0) var picture: texture_2d<f32>;\n"
                                  "@group(0) @binding(1) var chosen: sampler;\n"
                                  "struct Out { @builtin(position) position: vec4f, @location(0) uv: vec2f }\n"
                                  "@vertex fn vs(@location(0) position: vec2f, @location(1) uv: vec2f) -> Out {\n"
                                  "    return Out(vec4f(position, 0, 1), uv);\n"
                                  "}\n"
                                  "@fragment fn fs(in: Out) -> @location(0) vec4f {\n"
                                  "    return textureSample(picture, chosen, in.uv);\n"
                                  "}\n"
                                  "@fragment fn fs_level(in: Out) -> @location(0) vec4f {\n"
                                  "    return textureSampleLevel(picture, chosen, in.uv, 0.25);\n"
                                  "}\n";

// The quad comparing a depth of 0.5 with picture's through chosen: white where it passes, black where it does not.
static const char compare_wgsl[] = "@group(0) @binding(0) var picture: texture_depth_2d;\n"
                                   "@group(0) @binding(1) var chosen: sampler_comparison;\n"
                                   "struct Out { @builtin(position) position: vec4f, @location(0) uv: vec2f }\n"
                                   "@vertex fn vs(@location(0) position: vec2f, @location(1) uv: vec2f) -> Out {\n"
                                   "    return Out(vec4f(position, 0, 1), uv);\n"
                                   "}\n"
                                   "@fragment fn fs(in: Out) -> @location(0) vec4f {\n"
                                   "    let passed = textureSampleCompareLevel(picture, chosen, in.uv, 0.5);\n"
                                   "    return vec4f(passed, passed, passed, 1);\n"
                                   "}\n";

// The target: 12 pixels wide, so UVs from -1 to 2 put the centres of pixels 0, 3, 4, 7, 8 and 11 on the centres of
// a 4-texel texture's outer texels in each band.
static const cog_size target = {12, 2};

// What the render callback draws, once given a pipeline: the quad, the texture sampled through the sampler.
static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_buffer quad;
    cog_gfx_texture texture;
    cog_gfx_sampler sampler;
} drawn;

static void render(void *, cog_gfx_texture into) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = into, .clear = {1, 0, 1, 1}}});
    if (drawn.pipeline.id) {
        gfx_api->set_pipeline(drawn.pipeline);
        gfx_api->set_vertex_buffers(&drawn.quad, 1);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = drawn.texture});
        gfx_api->set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.sampler = drawn.sampler});
        gfx_api->draw(0, 6, 1);
    }
    gfx_api->pass_end();
    probe_read(into);
}

// The quad over the whole target, its U running from u0 at the left to u1 at the right, V from 0 to 1.
static cog_gfx_buffer quad_over(float u0, float u1) {
    const float vertices[] = {
        -1, 1, u0, 0, 1, 1, u1, 0, -1, -1, u0, 1, 1, 1, u1, 0, 1, -1, u1, 1, -1, -1, u0, 1,
    };
    return gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
}

// A pipeline drawing the quad with shader's fs_entry into the screen format, stepped until it settles: 0 if the
// engine quit first or it failed.
static cog_gfx_pipeline pipeline_of(cog_gfx_shader shader, const char *fs_entry) {
    cog_gfx_pipeline pipeline = gfx_api->pipeline_create(
        core_api->new_resource_id(),
        &(cog_gfx_pipeline_desc){
            .shader = shader,
            .vertex = "vs",
            .fragment = fs_entry,
            .buffers[0] = {.stride = 16,
                           .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}, {1, COG_GFX_VERTEX_FLOAT32X2, 8}}},
            .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
        });
    while (gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return (cog_gfx_pipeline){};
    return gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_READY ? pipeline : (cog_gfx_pipeline){};
}

// An RGBA8 texture of size from texels, row by row, its mips 0 for 1.
static cog_gfx_texture texture_of(cog_size size, const uint8_t *texels, uint32_t mips) {
    return gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                              .format = COG_GFX_FORMAT_RGBA8,
                                                              .size = size,
                                                              .mips = mips,
                                                              .data = {texels, (size_t)size.w * (size_t)size.h * 4},
                                                          });
}

// A linear value's byte in the sRGB target.
static uint8_t srgb(float linear) {
    float encoded = linear <= 0.0031308f ? linear * 12.92f : 1.055f * powf(linear, 1 / 2.4f) - 0.055f;
    return (uint8_t)lroundf(encoded * 255);
}

// The target's bytes, B, G, R, A, at x on its top row, for red weighed by red over blue: a blend unless red is 0 or 1.
static probe_point red_over_blue(int32_t x, float red) {
    return (probe_point){x, 0, {srgb(1 - red), 0, srgb(red), 255}, 2};
}

#define RED 255, 0, 0, 255
#define BLUE 0, 0, 255, 255
static const uint8_t red_blue[] = {RED, BLUE};
static const uint8_t red_red_blue_blue[] = {RED, RED, BLUE, BLUE};

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Runs body offscreen into the target with render drawing, failing the child if cog_test_run does.
static void run_offscreen(cog_test_fn body) {
    platform_api->on_render(render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = target}, body, nullptr));
}

// The resources the checks below draw, made by make_shared.
static struct {
    cog_gfx_pipeline sample, level;
    cog_gfx_buffer unit, bands;   // UVs from 0 to 1, and from -1 to 2
    cog_gfx_texture two, four;    // red and blue; red, red, blue and blue
    cog_gfx_texture mips;         // 2×2, mip 0 red and mip 1 blue
} shared;

// Makes what the checks share, stepped until the pipelines settle: false if they never do.
static bool make_shared(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), sample_wgsl, nullptr, 0);
    shared.unit = quad_over(0, 1);
    shared.bands = quad_over(-1, 2);
    shared.two = texture_of((cog_size){2, 1}, red_blue, 0);
    shared.four = texture_of((cog_size){4, 1}, red_red_blue_blue, 0);
    static const uint8_t reds[] = {RED, RED, RED, RED};
    static const uint8_t blue[] = {BLUE};
    shared.mips = texture_of((cog_size){2, 2}, reds, 2);
    gfx_api->texture_update(shared.mips, &(cog_gfx_texture_region){.mip = 1}, COG_BYTES(blue));
    shared.sample = pipeline_of(shader, "fs");
    shared.level = pipeline_of(shader, "fs_level");
    return shared.sample.id && shared.level.id;
}

// The two texels magnified over the target: NEAREST gives each pure, LINEAR blends them by distance at the two
// pixels around the centre, whatever the address mode, as their footprints stay inside the texture.
static void check_magnified(cog_gfx_sampler sampler, cog_gfx_filter filter) {
    drawn.pipeline = shared.sample;
    drawn.quad = shared.unit;
    drawn.texture = shared.two;
    drawn.sampler = sampler;
    // Pixel x's centre is at (x + 0.5) / 6 - 0.5 in texels: 5 at 5/12, 6 at 7/12.
    bool linear = filter == COG_GFX_FILTER_LINEAR;
    PROBE(red_over_blue(5, linear ? 7.0f / 12 : 1), red_over_blue(6, linear ? 5.0f / 12 : 0));
}

// The four texels over UVs from -1 to 2: each band's outer texels' centres, as the address mode gives them.
static void check_bands(cog_gfx_sampler sampler, cog_gfx_address address) {
    drawn.pipeline = shared.sample;
    drawn.quad = shared.bands;
    drawn.texture = shared.four;
    drawn.sampler = sampler;
    // Red (1) or blue (0) at pixels 0, 3, 4, 7, 8 and 11.
    static const float bands[][6] = {
        [COG_GFX_ADDRESS_REPEAT] = {1, 0, 1, 0, 1, 0},
        [COG_GFX_ADDRESS_CLAMP] = {1, 1, 1, 0, 0, 0},
        [COG_GFX_ADDRESS_MIRROR] = {0, 1, 1, 0, 0, 1},
    };
    const float *red = bands[address];
    PROBE(red_over_blue(0, red[0]), red_over_blue(3, red[1]), red_over_blue(4, red[2]), red_over_blue(7, red[3]),
          red_over_blue(8, red[4]), red_over_blue(11, red[5]));
}

// The mips sampled at level 0.25: NEAREST gives mip 0's red, LINEAR three parts of it to one of mip 1's blue.
static void check_mips(cog_gfx_sampler sampler, cog_gfx_filter mip_filter) {
    drawn.pipeline = shared.level;
    drawn.quad = shared.unit;
    drawn.texture = shared.mips;
    drawn.sampler = sampler;
    PROBE(red_over_blue(6, mip_filter == COG_GFX_FILTER_LINEAR ? 0.75f : 1));
}

static cog_gfx_sampler sampler_of(cog_gfx_sampler_desc desc) {
    return gfx_api->sampler_create(core_api->new_resource_id(), &desc);
}

// ---- filters

static void filtering(void) {
    CHECK(make_shared());
    check_magnified(sampler_of((cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_NEAREST}), COG_GFX_FILTER_NEAREST);
    check_magnified(sampler_of((cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_LINEAR}), COG_GFX_FILTER_LINEAR);
    // Anisotropy changes nothing magnified head on.
    cog_gfx_sampler anisotropic = sampler_of((cog_gfx_sampler_desc){.anisotropy = 16});
    check_magnified(anisotropic, COG_GFX_FILTER_LINEAR);
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(anisotropic.id, &cog_gfx_sampler_resource));
}

BODY(filtering)

TEST_CHILD(filters) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_filtering);
}

TEST(a_2x1_texture_magnified_reads_each_texel_pure_with_nearest_and_blended_by_distance_with_linear) {
    struct test_child child;
    SPAWN(filters, &child);
    check_child(&child);
}

// ---- address modes

static void addressing(void) {
    CHECK(make_shared());
    for (cog_gfx_address address = COG_GFX_ADDRESS_REPEAT; address <= COG_GFX_ADDRESS_MIRROR; address++)
        check_bands(sampler_of((cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_NEAREST, .address = address}),
                    address);
}

BODY(addressing)

TEST_CHILD(addresses) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_addressing);
}

TEST(uvs_from_minus_1_to_2_repeat_clamp_and_mirror_each_with_their_own_colours_in_the_three_bands) {
    struct test_child child;
    SPAWN(addresses, &child);
    check_child(&child);
}

// ---- mips

static void mipmapping(void) {
    CHECK(make_shared());
    check_mips(sampler_of((cog_gfx_sampler_desc){.mip_filter = COG_GFX_FILTER_NEAREST}), COG_GFX_FILTER_NEAREST);
    check_mips(sampler_of((cog_gfx_sampler_desc){.mip_filter = COG_GFX_FILTER_LINEAR}), COG_GFX_FILTER_LINEAR);
}

BODY(mipmapping)

TEST_CHILD(mipmaps) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_mipmapping);
}

TEST(between_two_mips_of_different_colours_mip_filter_nearest_gives_one_and_linear_a_blend) {
    struct test_child child;
    SPAWN(mipmaps, &child);
    check_child(&child);
}

// ---- comparison

static void comparing(void) {
    // Depths of a quarter and three quarters, compared with 0.5.
    static const uint16_t depths[] = {16384, 49152};
    cog_gfx_texture depth = gfx_api->texture_create(
        core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH16, .size = {2, 1}});
    gfx_api->texture_update(depth, nullptr, COG_BYTES(depths));
    drawn.quad = quad_over(0, 1);
    drawn.texture = depth;
    drawn.sampler = sampler_of((cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_NEAREST,
                                                      .mip_filter = COG_GFX_FILTER_NEAREST,
                                                      .address = COG_GFX_ADDRESS_CLAMP,
                                                      .compare = COG_GFX_COMPARE_LESS});
    drawn.pipeline = pipeline_of(gfx_api->shader_create(core_api->new_resource_id(), compare_wgsl, nullptr, 0), "fs");
    CHECK(drawn.pipeline.id);
    PROBE({2, 0, {0, 0, 0, 255}}, {9, 0, {255, 255, 255, 255}});
}

BODY(comparing)

TEST_CHILD(compares) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_comparing);
}

TEST(a_less_comparison_sampler_on_a_depth16_texture_gives_1_where_the_reference_is_less_than_its_depth_and_0_elsewhere) {
    struct test_child child;
    SPAWN(compares, &child);
    check_child(&child);
}

// ---- the embedded textures and samplers

static const char *const embedded_textures[] = {"cog:textures/white", "cog:textures/black", "cog:textures/normal"};

static const struct {
    const char *id;
    cog_gfx_filter filter;
    cog_gfx_address address;
} embedded_samplers[] = {
    {"cog:samplers/linear_clamp", COG_GFX_FILTER_LINEAR, COG_GFX_ADDRESS_CLAMP},
    {"cog:samplers/linear_repeat", COG_GFX_FILTER_LINEAR, COG_GFX_ADDRESS_REPEAT},
    {"cog:samplers/nearest_clamp", COG_GFX_FILTER_NEAREST, COG_GFX_ADDRESS_CLAMP},
    {"cog:samplers/nearest_repeat", COG_GFX_FILTER_NEAREST, COG_GFX_ADDRESS_REPEAT},
};

static void embedding(void) {
    cog_gfx_texture textures[3];
    cog_gfx_sampler samplers[4];
    for (int i = 0; i < 3; i++) textures[i] = gfx_api->texture_get(embedded_textures[i]);
    for (int i = 0; i < 4; i++) samplers[i] = gfx_api->sampler_get(embedded_samplers[i].id);
    CHECK(platform_api->test_step());
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(embedded_textures[i]));
        CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(textures[i]));
    }
    for (int i = 0; i < 4; i++) {
        CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(embedded_samplers[i].id));
        CHECK_EQ_INT(COG_RESOURCE_READY, state_of(samplers[i].id, &cog_gfx_sampler_resource));
    }
    CHECK(make_shared());
    // Each texture's one texel: white, black, and the normal unencoded, 128 / 255 of linear, encoded by the target.
    drawn.pipeline = shared.sample;
    drawn.quad = shared.unit;
    drawn.sampler = samplers[2];
    static const uint8_t expected[3][4] = {{255, 255, 255, 255}, {0, 0, 0, 255}, {255, 188, 188, 255}};
    for (int i = 0; i < 3; i++) {
        drawn.texture = textures[i];
        PROBE({6, 1, {expected[i][0], expected[i][1], expected[i][2], expected[i][3]}, 1});
    }
    for (int i = 0; i < 4; i++) {
        check_magnified(samplers[i], embedded_samplers[i].filter);
        check_mips(samplers[i], embedded_samplers[i].filter);
        check_bands(samplers[i], embedded_samplers[i].address);
    }
}

BODY(embedding)

TEST_CHILD(embeds) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_embedding);
}

TEST(the_embedded_textures_and_samplers_are_ready_after_the_first_step_and_sample_as_api_md_gives_them) {
    struct test_child child;
    SPAWN(embeds, &child);
    check_child(&child);
}

// Marked lost, as device loss marks them, and reloaded: made again in the same handles by their own loaders.
static void losing(void) {
    cog_gfx_texture white = gfx_api->texture_get("cog:textures/white");
    cog_gfx_sampler nearest = gfx_api->sampler_get("cog:samplers/nearest_clamp");
    CHECK(platform_api->test_step());
    core_api->resource_lost(white.id, core_api->resource_object(white.id, &cog_gfx_texture_resource, "test", nullptr, nullptr));
    core_api->resource_lost(nearest.id, core_api->resource_object(nearest.id, &cog_gfx_sampler_resource, "test", nullptr, nullptr));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(white));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(nearest.id, &cog_gfx_sampler_resource));
    core_api->resource_reload_lost();
    while (gfx_api->texture_get_state(white) == COG_RESOURCE_PENDING ||
           state_of(nearest.id, &cog_gfx_sampler_resource) == COG_RESOURCE_PENDING)
        CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(white));
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(nearest.id, &cog_gfx_sampler_resource));
    CHECK_EQ_UINT(white.id, gfx_api->texture_get("cog:textures/white").id);
    CHECK_EQ_UINT(nearest.id, gfx_api->sampler_get("cog:samplers/nearest_clamp").id);
    CHECK(make_shared());
    drawn.pipeline = shared.sample;
    drawn.quad = shared.unit;
    drawn.texture = white;
    drawn.sampler = nearest;
    PROBE({6, 1, {255, 255, 255, 255}});
}

BODY(losing)

TEST_CHILD(loses_and_reloads) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_losing);
}

TEST(an_embedded_texture_and_sampler_marked_lost_are_made_again_in_their_handles_by_a_reload) {
    struct test_child child;
    SPAWN(loses_and_reloads, &child);
    check_child(&child);
}
