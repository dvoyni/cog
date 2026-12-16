// gfx's built-in loaders (api.md, Resources; architecture.md, Resources, Built-in loaders): each in a child stepping an
// offscreen cog_test_run, with a game file system serving the files, a PNG and a JPEG load as sRGB textures with a full
// chain of mips, a WGSL file as a shader whose include resolves beside it, a TTF as an SDF font, and a BIN as a buffer
// of every usage, each got at once and drawing nothing until it is ready; a corrupt PNG, a WGSL file that does not
// compile and a TTF that is no font each fail their id, logged once with it; a game's loaders registered before
// cog_test_run replace the built-ins for the same pattern, or take a more specific one; and ids unloaded to 0 draw
// nothing until got again into the same handles. Probes draw into a 16 x 16 target: the texture's last mip over its
// top half, and the buffer's quad, green, over its bottom left quarter.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"
#include "cog_test.h"
#include "gfx/images.h"
#include "gfx/lacks.h"
#include "gfx/served.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static const unsigned char lato[] = {
#embed "../../vendor/test_fonts/Lato-Subset.ttf"
};
static const unsigned char proggy_clean[] = {
#embed "../../vendor/test_fonts/ProggyClean.ttf"
};

// Two triangles over the bottom left quarter of the target, as the BIN file's vertices.
static const float quarter[] = {-1, 0, 0, 0, -1, -1, 0, 0, 0, -1, -1, -1};

// A WGSL file including one beside it, whose function it calls.
static const char fill_wgsl[] = "#include ./common.wgsl\n"
                                "@fragment fn fs() -> @location(0) vec4f {\n"
                                "    return fill();\n"
                                "}\n";
static const char common_wgsl[] = "fn fill() -> vec4f {\n    return vec4f(0, 1, 0, 1);\n}\n";

// A green quad from a vertex buffer's positions.
static const char quad_wgsl[] = "@vertex fn vs(@location(0) position: vec2f) -> @builtin(position) vec4f {\n"
                                "    return vec4f(position, 0, 1);\n"
                                "}\n"
                                "@fragment fn fs() -> @location(0) vec4f {\n"
                                "    return vec4f(0, 1, 0, 1);\n"
                                "}\n";

static const char checker_id[] = "art/checker.png", quadrants_id[] = "art/quadrants.jpg", fill_id[] = "shaders/fill.wgsl",
                  lato_id[] = "fonts/lato.ttf", quarter_id[] = "mesh/quarter.bin";

static const struct file *const files = FILES(
    BINARY(checker_id, checker_png), BINARY(quadrants_id, quadrants_jpg), {fill_id, fill_wgsl},
    {"shaders/common.wgsl", common_wgsl}, BINARY(lato_id, lato), BINARY(quarter_id, quarter),
    BINARY("fonts/pixel/proggy.ttf", proggy_clean), {"bad/corrupt.png", "this is no image"},
    {"bad/broken.wgsl", "@fragment fn fs( -> @location(0) vec4f {}\n"}, {"bad/not_a_font.ttf", "this is no font"});

// The length of an array.
#define COUNT(array) (sizeof array / sizeof *array)

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Loads a texture's last mip, its average, over the top half of the target.
static const char last_mip_wgsl[] = "@group(0) @binding(0) var picture: texture_2d<f32>;\n"
                                    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
                                    "    return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0);\n"
                                    "}\n"
                                    "@fragment fn fs(@builtin(position) at: vec4f) -> @location(0) vec4f {\n"
                                    "    if (at.y >= 8.0) { discard; }\n"
                                    "    return textureLoad(picture, vec2i(0), i32(textureNumLevels(picture)) - 1);\n"
                                    "}\n";

// What the render callback draws, over a clear of magenta: the texture's last mip, and the buffer as a green quad's
// vertices, each once its pipeline is given, the quad once its buffer is too.
static struct {
    cog_gfx_pipeline mip, quad;
    cog_gfx_texture texture;
    cog_gfx_buffer vertices;
} drawn;

static void render(void *, cog_gfx_texture target) {
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (drawn.mip.id) {
        cog_gfx_set_pipeline(drawn.mip);
        cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = drawn.texture});
        cog_gfx_draw(0, 3, 1);
    }
    if (drawn.quad.id && drawn.vertices.id) {
        cog_gfx_set_pipeline(drawn.quad);
        cog_gfx_set_vertex_buffers(&drawn.vertices, 1);
        cog_gfx_draw(0, 6, 1);
    }
    cog_gfx_pass_end();
    probe_read(target);
}

// A pipeline of an unmanaged shader of wgsl, with the quad's vertex buffer if vertices: stepped until it leaves
// PENDING, 0 if it is not READY then.
static cog_gfx_pipeline pipeline_of(const char *wgsl, bool vertices) {
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), wgsl, nullptr, 0);
    cog_gfx_pipeline_desc desc = {.shader = shader, .vertex = "vs", .fragment = "fs", .color[0] = COG_GFX_FORMAT_BGRA8_SRGB};
    if (vertices) desc.buffers[0] = (cog_gfx_vertex_layout){.stride = 8, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}}};
    cog_gfx_pipeline pipeline = cog_gfx_pipeline_create(cog_new_resource_id(), &desc);
    while (cog_gfx_pipeline_get_state(pipeline) == COG_RESOURCE_PENDING)
        if (!cog_test_step()) return (cog_gfx_pipeline){};
    return cog_gfx_pipeline_get_state(pipeline) == COG_RESOURCE_READY ? pipeline : (cog_gfx_pipeline){};
}

// Draws texture and vertices from now on, once both pipelines are ready: false if they never are.
static bool draw(cog_gfx_texture texture, cog_gfx_buffer vertices) {
    drawn.texture = texture;
    drawn.vertices = vertices;
    if (!drawn.mip.id) drawn.mip = pipeline_of(last_mip_wgsl, false);
    if (!drawn.quad.id) drawn.quad = pipeline_of(quad_wgsl, true);
    return drawn.mip.id && drawn.quad.id;
}

// Steps, answering the reads held after each, until none of ids reads PENDING.
static bool settle(const char *const *ids, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        while (cog_get_resource_state(ids[i]) == COG_RESOURCE_PENDING) {
            if (!cog_test_step()) return false;
            answer_held();
        }
    return true;
}

static void run_offscreen(cog_test_fn body) {
    cog_on_render(render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {16, 16}}, body, nullptr));
}

// The target's bytes, in BGRA order, as the screen format on desktop systems stores them.
#define MAGENTA {255, 0, 255, 255}
#define GREEN {0, 255, 0, 255}
// Black and white, and red, green, blue and white, average to 0.5 in each channel, which the target encodes to 188.
#define AVERAGE(tolerance) {188, 188, 188, 255}, tolerance
// A point in the texture's top half, the buffer's bottom left quarter and the bottom right one, which neither draws.
#define TOP(...) {8, 3, __VA_ARGS__}
#define QUARTER(colour) {4, 12, colour}
#define CLEAR {12, 12, MAGENTA}

// Whether the BIN is got: its buffer is of every usage, indirect among them, which a device may lack; there it is
// neither got nor drawn, and its quarter shows the clear.
static bool bin_got;

// The buffer's quarter once its file is ready: green, or the clear where the BIN is not got.
static probe_point bin_quarter(void) {
    return bin_got ? (probe_point)QUARTER(GREEN) : (probe_point)QUARTER(MAGENTA);
}

// ---- each kind loaded, drawing nothing until ready

// The BIN last, left out where it is not got.
static const char *const loaded[] = {checker_id, quadrants_id, fill_id, lato_id, quarter_id};

static void loading(void) {
    bin_got = makes_indirect_buffers();
    uint32_t loaded_count = COUNT(loaded) - !bin_got;
    serve(files, true);
    // Each get gives its id's handle at once.
    cog_gfx_texture checker = cog_gfx_texture_get(checker_id), quadrants = cog_gfx_texture_get(quadrants_id);
    cog_gfx_shader fill = cog_gfx_shader_get(fill_id);
    cog_gfx_font font = cog_gfx_font_get(lato_id);
    cog_gfx_buffer vertices = bin_got ? cog_gfx_buffer_get(quarter_id) : (cog_gfx_buffer){};
    CHECK_EQ_UINT(cog_resource_id(checker_id).id, checker.id);
    CHECK_EQ_UINT(cog_resource_id(quadrants_id).id, quadrants.id);
    CHECK_EQ_UINT(cog_resource_id(fill_id).id, fill.id);
    CHECK_EQ_UINT(cog_resource_id(lato_id).id, font.id);
    if (bin_got) CHECK_EQ_UINT(cog_resource_id(quarter_id).id, vertices.id);
    // Drawn while their files are held: nothing drawn, nothing logged.
    CHECK(draw(checker, vertices));
    while (!held_count()) CHECK(cog_test_step());
    PROBE(TOP(MAGENTA), QUARTER(MAGENTA), CLEAR);
    CHECK(settle(loaded, loaded_count));
    for (size_t i = 0; i < loaded_count; i++) CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state(loaded[i]));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_shader_get_state(fill));
    // The shader's include was read beside it.
    CHECK_EQ_INT(1, reads_of("shaders/common.wgsl"));
    // Images sRGB, with full chains: the last mip is the average, taken in linear space.
    CHECK_EQ_INT(4, cog_gfx_texture_get_size(checker).w);
    CHECK_EQ_INT(16, cog_gfx_texture_get_size(quadrants).w);
    PROBE(TOP(AVERAGE(1)), bin_quarter(), CLEAR);
    CHECK(draw(quadrants, vertices));
    PROBE(TOP(AVERAGE(4)));
    // An SDF font that lays text out.
    CHECK_EQ_INT(COG_GFX_FONT_SDF, cog_gfx_font_get_face(font).rendering);
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(2, cog_gfx_font_layout_text(font, "Hi", &(cog_gfx_text_style){.size = 1}, glyphs, 4));
    CHECK(glyphs[1].rect.x > glyphs[0].rect.x);
    CHECK(cog_gfx_font_measure_text(font, "Hi", &(cog_gfx_text_style){.size = 1}).x > 0);
    CHECK_EQ_STR("", cog_get_last_error());
}

BODY(loading)

TEST_CHILD(loads_each_kind) {
    run_offscreen(body_loading);
}

TEST(a_png_jpeg_wgsl_ttf_and_bin_got_at_once_draw_nothing_until_ready_then_load_as_texture_shader_font_and_buffer) {
    struct test_child child;
    SPAWN(loads_each_kind, &child);
    CHECK_CHILD_OR_SKIP(&child);
}

// ---- files that fail their ids

static const char *const failing[] = {"bad/corrupt.png", "bad/broken.wgsl", "bad/not_a_font.ttf"};

static void failing_files(void) {
    serve(files, false);
    cog_gfx_texture texture = cog_gfx_texture_get(failing[0]);
    cog_gfx_shader shader = cog_gfx_shader_get(failing[1]);
    cog_gfx_font font = cog_gfx_font_get(failing[2]);
    CHECK(texture.id && shader.id && font.id);
    CHECK(settle(failing, COUNT(failing)));
    for (size_t i = 0; i < COUNT(failing); i++) CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state(failing[i]));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_texture_get_state(texture));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_shader_get_state(shader));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_font_get_state(font));
    // Some more steps, logging nothing more.
    for (int i = 0; i < 3; i++) CHECK(cog_test_step());
}

BODY(failing_files)

TEST_CHILD(fails_files) {
    run_offscreen(body_failing_files);
}

// How many times text is in output.
static int count_of(const char *output, const char *text) {
    int count = 0;
    for (const char *at = output; (at = strstr(at, text)); at += strlen(text)) count++;
    return count;
}

TEST(a_corrupt_png_a_wgsl_file_that_does_not_compile_and_a_ttf_no_font_fail_their_ids_logged_once_with_them) {
    struct test_child child;
    SPAWN(fails_files, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    static const char *const logged[] = {"ERROR: \"bad/corrupt.png\": texture: not a PNG or JPEG\n",
                                         "ERROR: \"bad/broken.wgsl\": shader: ", "ERROR: \"bad/not_a_font.ttf\": font: "};
    char quoted[64];
    for (size_t i = 0; i < COUNT(failing); i++) {
        CHECK_EQ_INT(1, count_of(output, logged[i]));
        snprintf(quoted, sizeof quoted, "\"%s\"", failing[i]);
        CHECK_EQ_INT(1, count_of(output, quoted));
    }
    // Nothing else.
    CHECK_EQ_INT((int)COUNT(failing), count_of(output, "\n"));
}

// ---- a game's loaders in place of the built-ins

static const char *const overridden[] = {checker_id, quadrants_id, "art/rgba.png", lato_id, "fonts/pixel/proggy.ttf"};

// The game's loader for every PNG: a 1 x 1 texture, counted.
static uint32_t pngs_loaded;

static void load_png(void *, cog_resource res, const char *, cog_bytes, bool) {
    static const uint8_t white[4] = {255, 255, 255, 255};
    __atomic_fetch_add(&pngs_loaded, 1, __ATOMIC_RELAXED);
    cog_gfx_texture_create(res, &(cog_gfx_texture_desc){
                                    .format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {1, 1}, .data = COG_BYTES(white)});
}

// The game's loader for its pixel fonts.
static void load_pixel_font(void *, cog_resource res, const char *, cog_bytes file, bool) {
    cog_gfx_font_create(res, file, &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_PIXEL});
}

static void overriding(void) {
    serve(FILES(BINARY(checker_id, checker_png), BINARY("art/rgba.png", rgba_png), BINARY(quadrants_id, quadrants_jpg),
                BINARY(lato_id, lato), BINARY("fonts/pixel/proggy.ttf", proggy_clean)),
          false);
    cog_gfx_texture checker = cog_gfx_texture_get(checker_id), rgba = cog_gfx_texture_get("art/rgba.png");
    cog_gfx_texture quadrants = cog_gfx_texture_get(quadrants_id);
    cog_gfx_font lato_font = cog_gfx_font_get(lato_id), proggy = cog_gfx_font_get("fonts/pixel/proggy.ttf");
    CHECK(settle(overridden, COUNT(overridden)));
    for (size_t i = 0; i < COUNT(overridden); i++)
        CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state(overridden[i]));
    // Every PNG through the game's loader, and the JPEG still through the built-in.
    CHECK_EQ_UINT(2, __atomic_load_n(&pngs_loaded, __ATOMIC_RELAXED));
    CHECK_EQ_INT(1, cog_gfx_texture_get_size(checker).w);
    CHECK_EQ_INT(1, cog_gfx_texture_get_size(rgba).w);
    CHECK_EQ_INT(16, cog_gfx_texture_get_size(quadrants).w);
    // The pixel font through the game's loader, and other TTFs still SDF.
    CHECK_EQ_INT(COG_GFX_FONT_PIXEL, cog_gfx_font_get_face(proggy).rendering);
    CHECK_EQ_INT(COG_GFX_FONT_SDF, cog_gfx_font_get_face(lato_font).rendering);
    CHECK_EQ_STR("", cog_get_last_error());
}

BODY(overriding)

TEST_CHILD(overrides_the_built_ins) {
    // As a game's main() registers them, before cog_run.
    cog_on_resource_request("*.png", true, load_png, nullptr);
    cog_on_resource_request("fonts/pixel/*.ttf", true, load_pixel_font, nullptr);
    run_offscreen(body_overriding);
}

TEST(a_games_loader_for_png_before_the_run_takes_every_png_and_one_for_pixel_ttfs_only_those) {
    struct test_child child;
    SPAWN(overrides_the_built_ins, &child);
    check_child(&child);
}

// ---- unloaded to 0, then got again

// The BIN last, left out where it is not got.
static const char *const reloaded[] = {checker_id, quarter_id};

static void unloading(void) {
    bin_got = makes_indirect_buffers();
    uint32_t reloaded_count = COUNT(reloaded) - !bin_got;
    serve(files, false);
    cog_gfx_texture checker = cog_gfx_texture_get(checker_id);
    cog_gfx_buffer vertices = bin_got ? cog_gfx_buffer_get(quarter_id) : (cog_gfx_buffer){};
    CHECK(draw(checker, vertices));
    CHECK(settle(reloaded, reloaded_count));
    PROBE(TOP(AVERAGE(1)), bin_quarter(), CLEAR);
    // The get's hold released: each resource destroyed, its handle drawing nothing, logging nothing.
    cog_resources_unload(reloaded, reloaded_count);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state(checker_id));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_texture_get_state(checker));
    PROBE(TOP(MAGENTA), QUARTER(MAGENTA), CLEAR);
    // Got again: loaded again, into the same handles.
    CHECK_EQ_UINT(checker.id, cog_gfx_texture_get(checker_id).id);
    if (bin_got) CHECK_EQ_UINT(vertices.id, cog_gfx_buffer_get(quarter_id).id);
    CHECK(settle(reloaded, reloaded_count));
    CHECK_EQ_INT(2, reads_of(checker_id));
    CHECK_EQ_INT(bin_got ? 2 : 0, reads_of(quarter_id));
    PROBE(TOP(AVERAGE(1)), bin_quarter(), CLEAR);
    CHECK_EQ_STR("", cog_get_last_error());
}

BODY(unloading)

TEST_CHILD(unloads_and_gets_again) {
    run_offscreen(body_unloading);
}

TEST(an_id_unloaded_to_0_draws_nothing_and_a_get_loads_it_again_into_the_same_handle) {
    struct test_child child;
    SPAWN(unloads_and_gets_again, &child);
    CHECK_CHILD_OR_SKIP(&child);
}
