// Textures from PNG and JPEG files, and mips generated (api.md, Textures; architecture.md, Graphics, Resources and
// Errors): an empty file and mips of textures that have none generated refused at the call, in this process; then,
// each in a child stepping an offscreen cog_test_run, images PENDING and drawing nothing until decoded, then drawn as
// their pixels, sRGB or linear, from every kind of PNG and from baseline and progressive JPEGs, with a full chain of
// mips filtered in linear space; mips generated in order with the updates around them, for a 2D texture and for each
// layer of an array; and files that fail once decoding, logged with their ids. Each probe draws one mip of one layer
// of a texture over the 16 x 16 target, a pixel for each texel from the top left.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/images.h"
#include "gfx/served.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// ---- Refused at the call

TEST(an_empty_image_file_returns_0_sets_the_last_error_and_logs_it) {
    EXPECT_ERROR("gfx_api->texture_create_image: file is empty");
    EXPECT_ERROR("gfx_api->texture_create_image: file.ptr is NULL with a size of 5");
    CHECK_EQ_UINT(0, gfx_api->texture_create_image(core_api->new_resource_id(), (cog_bytes){rgba_png, 0}, false).id);
    CHECK_EQ_STR("gfx_api->texture_create_image: file is empty", core_api->get_last_error());
    CHECK_EQ_UINT(0, gfx_api->texture_create_image(core_api->new_resource_id(), (cog_bytes){nullptr, 5}, false).id);
    CHECK_EQ_STR("gfx_api->texture_create_image: file.ptr is NULL with a size of 5", core_api->get_last_error());
}

TEST(an_image_into_handle_0_returns_0_silently_and_mips_of_handle_0_are_ignored) {
    CHECK_EQ_UINT(0, gfx_api->texture_create_image((cog_resource){}, COG_BYTES(rgba_png), false).id);
    gfx_api->texture_generate_mips((cog_gfx_texture){});
}

TEST(an_image_texture_reads_pending_with_size_0_at_once) {
    cog_gfx_texture texture = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(rgba_png), false);
    CHECK(texture.id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(texture));
    cog_size size = gfx_api->texture_get_size(texture);
    CHECK_EQ_INT(0, size.w);
    CHECK_EQ_INT(0, size.h);
    gfx_api->texture_destroy(texture);
}

typedef struct mips_refused {
    cog_gfx_texture_desc desc;
    const char *error;
} mips_refused;

static const mips_refused mips_refusals[] = {
    {{.format = COG_GFX_FORMAT_BC1, .size = {8, 8}, .mips = COG_GFX_ALL_MIPS},
     "the texture is BC1, a compressed format, whose mips are not generated"},
    {{.format = COG_GFX_FORMAT_R32U, .size = {8, 8}, .mips = COG_GFX_ALL_MIPS},
     "the texture is R32U, an integer format, whose mips are not generated"},
    {{.format = COG_GFX_FORMAT_DEPTH16, .size = {8, 8}, .mips = COG_GFX_ALL_MIPS},
     "the texture is DEPTH16, a depth format, whose mips are not generated"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {8, 8}, .samples = 4, .render_target = true},
     "the texture is multisampled, and has no mips"},
    {{.type = COG_GFX_TEXTURE_3D, .format = COG_GFX_FORMAT_RGBA8, .size = {8, 8}, .layers = 4, .mips = COG_GFX_ALL_MIPS},
     "the texture is 3D, whose mips are not generated"},
};

TEST(mips_of_a_compressed_integer_depth_msaa_or_3d_texture_do_nothing_set_the_last_error_and_log_it) {
    char error[160];
    for (size_t i = 0; i < sizeof mips_refusals / sizeof *mips_refusals; i++) {
        cog_gfx_texture texture = gfx_api->texture_create(core_api->new_resource_id(), &mips_refusals[i].desc);
        CHECK(texture.id != 0);
        snprintf(error, sizeof error, "gfx_api->texture_generate_mips: %s", mips_refusals[i].error);
        EXPECT_ERROR(strdup(error));
        gfx_api->texture_generate_mips(texture);
        CHECK_EQ_STR(error, core_api->get_last_error());
        gfx_api->texture_destroy(texture);
    }
}

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Loads one mip of one layer of a texture, 2D or, with ARRAY, a 2D array, at each pixel of the target, the edge
// texels repeated past the mip's size.
static const char shown_wgsl[] = "#const LEVEL=0\n"
                                 "#const LAYER=0\n"
                                 "#if ARRAY\n"
                                 "@group(0) @binding(0) var picture: texture_2d_array<f32>;\n"
                                 "#else\n"
                                 "@group(0) @binding(0) var picture: texture_2d<f32>;\n"
                                 "#endif\n"
                                 "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
                                 "    return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0);\n"
                                 "}\n"
                                 "@fragment fn fs(@builtin(position) at: vec4f) -> @location(0) vec4f {\n"
                                 "    let texel = min(vec2i(at.xy), vec2i(textureDimensions(picture, LEVEL)) - 1);\n"
                                 "#if ARRAY\n"
                                 "    return textureLoad(picture, texel, LAYER, LEVEL);\n"
                                 "#else\n"
                                 "    return textureLoad(picture, texel, LEVEL);\n"
                                 "#endif\n"
                                 "}\n";

// What the render callback draws: shown's texture through its pipeline once given, over a clear of magenta.
static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_texture texture;
} shown;

static void render_shown(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (shown.pipeline.id) {
        gfx_api->set_pipeline(shown.pipeline);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = shown.texture});
        gfx_api->draw(0, 3, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

// Draws mip of layer of texture from now on, a layer of an array or of 2D texture's 0: false if the engine quits
// before its pipeline is ready.
static bool show(cog_gfx_texture texture, uint32_t mip, uint32_t layer, bool array) {
    char level[24], at[24];
    snprintf(level, sizeof level, "LEVEL=%u", mip);
    snprintf(at, sizeof at, "LAYER=%u", layer);
    const char *defines[] = {level, at, "ARRAY"};
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), shown_wgsl, defines, array ? 3 : 2);
    shown.texture = texture;
    shown.pipeline = gfx_api->pipeline_create(core_api->new_resource_id(), &(cog_gfx_pipeline_desc){
                                                                         .shader = shader,
                                                                         .vertex = "vs",
                                                                         .fragment = "fs",
                                                                         .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
                                                                     });
    while (gfx_api->pipeline_get_state(shown.pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return gfx_api->pipeline_get_state(shown.pipeline) == COG_RESOURCE_READY;
}

static bool step_until_settled(cog_gfx_texture texture) {
    while (gfx_api->texture_get_state(texture) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return true;
}

// Runs body offscreen in a 16 by 16 target, drawing what is shown, failing the child if cog_test_run does.
static void run_shown(cog_test_fn body) {
    platform_api->on_render(render_shown, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {16, 16}}, body, nullptr));
}

// The clear's bytes, in BGRA order, as the screen format on desktop systems stores them.
#define MAGENTA {255, 0, 255, 255}

// ---- PENDING, drawing nothing, until decoded

static void check_decoded(void) {
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_texture png = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(rgba_png), false);
    cog_gfx_texture jpeg = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(quadrants_jpg), false);
    CHECK(png.id && jpeg.id);
    CHECK(show(png, 0, 0, false));
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(png));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(jpeg));
    CHECK_EQ_INT(0, gfx_api->texture_get_size(png).w);
    CHECK_EQ_INT(0, gfx_api->texture_get_size(jpeg).h);
    // Drawn while pending: skipped, and nothing logged.
    PROBE({0, 0, MAGENTA}, {3, 3, MAGENTA}, {15, 15, MAGENTA});
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    CHECK(step_until_settled(png) && step_until_settled(jpeg));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(png));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(jpeg));
    CHECK_EQ_INT(4, gfx_api->texture_get_size(png).w);
    CHECK_EQ_INT(4, gfx_api->texture_get_size(png).h);
    CHECK_EQ_INT(16, gfx_api->texture_get_size(jpeg).w);
    CHECK_EQ_INT(16, gfx_api->texture_get_size(jpeg).h);
    PROBE(RGBA_PNG_AT(0, 0), RGBA_PNG_AT(1, 0), RGBA_PNG_AT(3, 0), RGBA_PNG_AT(2, 1), RGBA_PNG_AT(0, 2),
          RGBA_PNG_AT(1, 3), RGBA_PNG_AT(3, 3));
    CHECK(show(jpeg, 0, 0, false));
    PROBE(QUADRANTS);
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(check_decoded)

TEST_CHILD(decodes_a_png_and_a_jpeg) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_shown(body_check_decoded);
}

TEST(a_png_and_a_jpeg_read_pending_drawing_nothing_until_decoded_then_ready_at_their_size_drawing_their_pixels) {
    struct test_child child;
    SPAWN(decodes_a_png_and_a_jpeg, &child);
    check_child(&child);
}

// ---- PENDING, then READY at its size, undrawn

// Runs body offscreen in a 16 by 16 target, drawing nothing, failing the child if cog_test_run does.
static void run_undrawn(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {16, 16}}, body, nullptr));
}

static void check_settled(void) {
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_texture png = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(dot_png), false);
    cog_gfx_texture jpeg = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(dot_jpg), true);
    CHECK(png.id && jpeg.id);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(png));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(jpeg));
    CHECK_EQ_INT(0, gfx_api->texture_get_size(png).w);
    CHECK_EQ_INT(0, gfx_api->texture_get_size(jpeg).h);
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    CHECK(step_until_settled(png) && step_until_settled(jpeg));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(png));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(jpeg));
    cog_size png_size = gfx_api->texture_get_size(png), jpeg_size = gfx_api->texture_get_size(jpeg);
    CHECK(png_size.w == 1 && png_size.h == 1 && jpeg_size.w == 1 && jpeg_size.h == 1);
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(check_settled)

TEST_CHILD(image_settles_undrawn) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_undrawn(body_check_settled);
}

TEST(a_png_and_a_jpeg_of_one_mip_read_pending_with_size_0_while_decoding_then_ready_at_their_size) {
    struct test_child child;
    SPAWN(image_settles_undrawn, &child);
    check_child(&child);
}

// Through the built-in loaders: an image, and files that fail as their names say, a WebP, text, or a truncated PNG.
static const struct file loaded_files[] = {
    BINARY("art/dot.png", dot_png),
    BINARY("art/dot.jpg", dot_jpg),
    BINARY("art/webp.png", dot_webp),
    {"art/text.png", "this is no image"},
    {"art/truncated.png", (const char *)rgba_png, sizeof rgba_png / 2},
    {},
};

static void check_loaded(void) {
    serve(loaded_files, false);
    static const char *const ids[] = {"art/dot.png", "art/dot.jpg", "art/webp.png", "art/text.png",
                                      "art/truncated.png"};
    cog_gfx_texture textures[5];
    // A handle at once, PENDING: decodes held, so no worker can fail a file before its state is read.
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    for (int i = 0; i < 5; i++) {
        textures[i] = gfx_api->texture_get(ids[i]);
        CHECK(textures[i].id != 0);
        CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(textures[i]));
    }
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    for (int i = 0; i < 5; i++) {
        // Stepped until the id settles, which its texture has by then: the id is READY only once its loader's work
        // has ended too, on a worker, which may be after its texture is.
        while (core_api->get_resource_state(ids[i]) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
        CHECK_EQ_INT(i < 2 ? COG_RESOURCE_READY : COG_RESOURCE_FAILED, gfx_api->texture_get_state(textures[i]));
        CHECK_EQ_INT(i < 2 ? COG_RESOURCE_READY : COG_RESOURCE_FAILED, core_api->get_resource_state(ids[i]));
    }
    CHECK_EQ_INT(1, gfx_api->texture_get_size(textures[0]).w);
    CHECK_EQ_INT(1, gfx_api->texture_get_size(textures[1]).h);
    // Found later: no call failed.
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(check_loaded)

TEST_CHILD(image_loads_files) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_undrawn(body_check_loaded);
}

// Whether output has a line starting with start, which it cuts out of output.
static bool cut_line(char *output, const char *start) {
    char *line = strstr(output, start);
    if (!line || (line != output && line[-1] != '\n')) return false;
    char *end = line + strcspn(line, "\n");
    if (*end) end++;
    memmove(line, end, strlen(end) + 1);
    return true;
}

TEST(png_and_jpeg_ids_load_ready_while_a_webp_and_text_fail_as_no_png_or_jpeg_and_a_cut_png_as_undecoded_logged) {
    struct test_child child;
    SPAWN(image_loads_files, &child);
    bool webp_logged = cut_line(child.output, "ERROR: \"art/webp.png\": texture: not a PNG or JPEG\n");
    bool text_logged = cut_line(child.output, "ERROR: \"art/text.png\": texture: not a PNG or JPEG\n");
    bool truncated_logged = cut_line(child.output, "ERROR: \"art/truncated.png\": texture: the PNG does not decode: ");
    // The rest is what failed in the child, if anything did.
    check_child(&child);
    CHECK(webp_logged);
    CHECK(text_logged);
    CHECK(truncated_logged);
}

// ---- sRGB and linear

static void check_linear(void) {
    cog_gfx_texture srgb = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(grey_128_png), false);
    cog_gfx_texture linear = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(grey_128_png), true);
    CHECK(step_until_settled(srgb) && step_until_settled(linear));
    // 128 sampled from RGBA8_SRGB is 0.216, which the sRGB target encodes back to 128; from RGBA8 it is 0.502, encoded
    // to 188.
    CHECK(show(srgb, 0, 0, false));
    PROBE({0, 0, BGRA(128, 128, 128, 255)}, {3, 3, BGRA(128, 128, 128, 255)});
    CHECK(show(linear, 0, 0, false));
    PROBE({0, 0, BGRA(188, 188, 188, 255), 1}, {3, 3, BGRA(188, 188, 188, 255), 1});
}

BODY(check_linear)

TEST_CHILD(decodes_srgb_and_linear) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_shown(body_check_linear);
}

TEST(a_png_of_grey_128_samples_as_about_0_22_in_srgb_and_about_0_5_linear) {
    struct test_child child;
    SPAWN(decodes_srgb_and_linear, &child);
    check_child(&child);
}

// ---- Greyscale, palette, 16-bit and progressive

// Draws the image in file, sRGB, once decoded: false if it never is.
static bool show_image(const uint8_t *file, size_t size) {
    cog_gfx_texture texture = gfx_api->texture_create_image(core_api->new_resource_id(), (cog_bytes){file, size}, false);
    return step_until_settled(texture) && gfx_api->texture_get_state(texture) == COG_RESOURCE_READY &&
           show(texture, 0, 0, false);
}

// How far a 16-bit channel may read from its high byte: on the web the browser decodes it, rounding it to 8 bits.
#if defined(__wasm__)
constexpr uint8_t rounding_tolerance = 1;
#else
constexpr uint8_t rounding_tolerance = 0;
#endif

static void check_kinds(void) {
    CHECK(show_image(grey_png, sizeof grey_png));
    PROBE({0, 0, BGRA(0, 0, 0, 255)}, {3, 1, BGRA(64, 64, 64, 255)}, {1, 2, BGRA(128, 128, 128, 255)},
          {2, 3, BGRA(255, 255, 255, 255)});
    CHECK(show_image(palette_png, sizeof palette_png));
    PROBE({0, 0, BGRA(255, 0, 0, 255)}, {1, 1, BGRA(0, 255, 0, 255)}, {2, 2, BGRA(0, 0, 255, 255)},
          {3, 3, BGRA(64, 64, 64, 255)});
    // 16-bit channels keep their high byte, which the web's browser may round up instead.
    CHECK(show_image(rgb16_png, sizeof rgb16_png));
    PROBE({0, 0, BGRA(128, 255, 64, 255), rounding_tolerance}, {3, 3, BGRA(128, 255, 64, 255), rounding_tolerance});
    CHECK(show_image(grey16_png, sizeof grey16_png));
    PROBE({0, 0, BGRA(128, 128, 128, 255), rounding_tolerance}, {3, 3, BGRA(128, 128, 128, 255), rounding_tolerance});
    CHECK(show_image(progressive_jpg, sizeof progressive_jpg));
    PROBE(QUADRANTS);
}

BODY(check_kinds)

TEST_CHILD(decodes_each_kind) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_shown(body_check_kinds);
}

TEST(greyscale_palette_and_16_bit_pngs_and_a_progressive_jpeg_decode_to_rgba_with_opaque_alpha) {
    struct test_child child;
    SPAWN(decodes_each_kind, &child);
    check_child(&child);
}

// ---- A full chain of mips, filtered in linear space

static void check_chain(void) {
    cog_gfx_texture checker = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(checker_png), false);
    cog_gfx_texture jpeg = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(quadrants_jpg), false);
    CHECK(step_until_settled(checker) && step_until_settled(jpeg));
    // Black and white average to 0.5, which the target encodes to 188: averaged as sRGB bytes they would give 128.
    CHECK(show(checker, 1, 0, false));
    PROBE({0, 0, BGRA(188, 188, 188, 255), 1}, {1, 1, BGRA(188, 188, 188, 255), 1});
    CHECK(show(checker, 2, 0, false));
    PROBE({0, 0, BGRA(188, 188, 188, 255), 1});
    // Red, green, blue and white average to 0.5 in each channel at the JPEG's last level, its fifth.
    CHECK(show(jpeg, 4, 0, false));
    PROBE({0, 0, BGRA(188, 188, 188, 255), 4});
}

BODY(check_chain)

TEST_CHILD(decodes_a_chain) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_shown(body_check_chain);
}

TEST(an_image_has_a_full_chain_of_mips_filtered_in_linear_space_so_alternating_black_and_white_samples_as_0_5) {
    struct test_child child;
    SPAWN(decodes_a_chain, &child);
    check_child(&child);
}

// ---- Mips generated in order with updates

static uint8_t white[4 * 4 * 4], black[4 * 4 * 4], red[4 * 4 * 4], green[4 * 4 * 4], blue[4 * 4 * 4];

static void paint(uint8_t pixels[4 * 4 * 4], uint8_t r, uint8_t g, uint8_t b) {
    for (int i = 0; i < 16; i++) memcpy(pixels + 4 * i, (uint8_t[]){r, g, b, 255}, 4);
}

static void check_generated(void) {
    paint(white, 255, 255, 255);
    paint(black, 0, 0, 0);
    paint(red, 255, 0, 0);
    paint(green, 0, 255, 0);
    paint(blue, 0, 0, 255);
    // 2D: mip 0 white, its mips generated, then mip 0 red, which the mips never see.
    cog_gfx_texture flat = gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                                              .format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                              .size = {4, 4},
                                                                              .mips = COG_GFX_ALL_MIPS,
                                                                              .data = COG_BYTES(black),
                                                                          });
    gfx_api->texture_update(flat, nullptr, COG_BYTES(white));
    gfx_api->texture_generate_mips(flat);
    gfx_api->texture_update(flat, nullptr, COG_BYTES(red));
    CHECK(show(flat, 0, 0, false));
    PROBE({0, 0, BGRA(255, 0, 0, 255)}, {3, 3, BGRA(255, 0, 0, 255)});
    CHECK(show(flat, 1, 0, false));
    PROBE({0, 0, BGRA(255, 255, 255, 255)}, {1, 1, BGRA(255, 255, 255, 255)});
    CHECK(show(flat, 2, 0, false));
    PROBE({0, 0, BGRA(255, 255, 255, 255)});
    // An array: each layer's mips from its own mip 0.
    uint8_t layers[3 * sizeof black];
    memcpy(layers, black, sizeof black);
    memcpy(layers + sizeof black, black, sizeof black);
    memcpy(layers + 2 * sizeof black, black, sizeof black);
    cog_gfx_texture array = gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                                               .type = COG_GFX_TEXTURE_2D_ARRAY,
                                                                               .format = COG_GFX_FORMAT_RGBA8,
                                                                               .size = {4, 4},
                                                                               .layers = 3,
                                                                               .mips = COG_GFX_ALL_MIPS,
                                                                               .data = COG_BYTES(layers),
                                                                           });
    gfx_api->texture_update(array, &(cog_gfx_texture_region){.layer = 1}, COG_BYTES(green));
    gfx_api->texture_update(array, &(cog_gfx_texture_region){.layer = 2}, COG_BYTES(blue));
    gfx_api->texture_generate_mips(array);
    CHECK(show(array, 2, 0, true));
    PROBE({0, 0, BGRA(0, 0, 0, 255)});
    CHECK(show(array, 2, 1, true));
    PROBE({0, 0, BGRA(0, 255, 0, 255)});
    CHECK(show(array, 2, 2, true));
    PROBE({0, 0, BGRA(0, 0, 255, 255)});
    // An image still decoding holds its update and its mips until its own are made, then takes them in order.
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_texture image = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(checker_png), false);
    gfx_api->texture_update(image, nullptr, COG_BYTES(red));
    gfx_api->texture_generate_mips(image);
    CHECK(platform_api->test_step());
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    CHECK(step_until_settled(image));
    CHECK(show(image, 2, 0, false));
    PROBE({0, 0, BGRA(255, 0, 0, 255)});
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(check_generated)

TEST_CHILD(generates_mips) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_shown(body_check_generated);
}

TEST(mips_generated_after_an_update_of_mip_0_carry_it_into_every_level_of_a_2d_texture_and_each_layer_of_an_array) {
    struct test_child child;
    SPAWN(generates_mips, &child);
    check_child(&child);
}

// ---- Failing once decoding

static const char not_an_image[] = "this is no image";

// gen/<name>.png: a file that fails as its name says.
static void load_failing(void *, cog_resource res, const char *id, cog_bytes, bool) {
    cog_bytes file = strstr(id, "not")         ? (cog_bytes){not_an_image, sizeof not_an_image}
                     : strstr(id, "truncated") ? (cog_bytes){rgba_png, sizeof rgba_png / 2}
                                               : COG_BYTES(wide_png);
    gfx_api->texture_create_image(res, file, false);
}

static const char *const failing[] = {"gen/not.png", "gen/truncated.png", "gen/wide.png"};

static void check_failing(void) {
    for (int i = 0; i < 3; i++) {
        cog_gfx_texture texture = gfx_api->texture_get(failing[i]);
        CHECK(texture.id != 0);
        CHECK(step_until_settled(texture));
#if defined(__wasm__)
        // The web's device refuses the wide one some frames after it reads READY (architecture.md, Graphics).
        while (gfx_api->texture_get_state(texture) == COG_RESOURCE_READY && platform_api->test_step()) {}
#endif
        CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(texture));
        CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(failing[i]));
    }
    cog_gfx_texture unmanaged = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(not_an_image), true);
    CHECK(step_until_settled(unmanaged));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(unmanaged));
    // Found later: no call failed.
    CHECK_EQ_STR("", core_api->get_last_error());
    printf("handle 0x%016llx\n", (unsigned long long)unmanaged.id);
}

BODY(check_failing)

TEST_CHILD(fails_images) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_plugin_register_loader("gen/*.png", false, load_failing, nullptr);
    run_shown(body_check_failing);
}

TEST(a_file_no_png_or_jpeg_a_truncated_one_and_one_larger_than_the_device_takes_fail_later_logged_with_their_ids) {
    struct test_child child;
    SPAWN(fails_images, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "ERROR: \"gen/not.png\": texture: not a PNG or JPEG\n"));
    CHECK(strstr(child.output, "ERROR: \"gen/truncated.png\": texture: the PNG does not decode: "));
    // The device refuses it.
    CHECK(strstr(child.output, "ERROR: \"gen/wide.png\": texture: validation error: "));
    unsigned long long handle = 0;
    const char *printed = strstr(child.output, "handle 0x");
    CHECK(printed && sscanf(printed, "handle 0x%llx", &handle) == 1);
    char expected[96];
    snprintf(expected, sizeof expected, "ERROR: texture 0x%016llx: not a PNG or JPEG\n", handle);
    CHECK(strstr(child.output, expected));
}
