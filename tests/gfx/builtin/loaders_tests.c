// gfx's built-in loaders (api.md, Resources; architecture.md, Resources, Built-in loaders): each in a child stepping an
// offscreen cog_test_run, with a game file system serving the files, a PNG and a JPEG load as sRGB textures with a full
// chain of mips, a WGSL file as a shader whose include resolves beside it, a TTF as an SDF font, and a BIN as a buffer
// of every usage, each got at once and drawing nothing until it is ready; an image loads whatever format its id's
// extension names; a corrupt PNG, a WGSL file that does not compile and a TTF that is no font each fail their id,
// logged once with it; a text a loader makes stays, drawing nothing, where its font fails; a game's loaders registered
// before cog_test_run replace the built-ins for the same pattern, or take a more specific one; and ids unloaded to 0
// draw nothing until got again into the same handles. Probes draw into a 16 x 16 target: the texture's last mip over
// its top half, and the buffer's quad, green, over its bottom left quarter. The loaders are gfx's plugin's: a
// composition without gfx has none of them, and each reaches gfx through the registry, so a gfx wrapped after the
// builtins sees each file's create.

#include "core/builtin/core.h"
#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/images.h"
#include "gfx_calls.h"
#include "gfx/served.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static const unsigned char lato[] = {
#embed "../../../vendor/test_fonts/Lato-Subset.ttf"
};
static const unsigned char proggy_clean[] = {
#embed "../../../vendor/test_fonts/ProggyClean.ttf"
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
// vertices, each once its pipeline is given.
static struct {
    cog_gfx_pipeline mip, quad;
    cog_gfx_texture texture;
    cog_gfx_buffer vertices;
} drawn;

static void render(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (drawn.mip.id) {
        gfx_api->set_pipeline(drawn.mip);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = drawn.texture});
        gfx_api->draw(0, 3, 0, 1);
    }
    if (drawn.quad.id) {
        gfx_api->set_pipeline(drawn.quad);
        gfx_api->set_vertex_buffers(&drawn.vertices, 1);
        gfx_api->draw(0, 6, 0, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

// A pipeline of an unmanaged shader of wgsl, with the quad's vertex buffer if vertices: stepped until it leaves
// PENDING, 0 if it is not READY then.
static cog_gfx_pipeline pipeline_of(const char *wgsl, bool vertices) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
    cog_gfx_pipeline_desc desc = {.shader = shader, .vertex = "vs", .fragment = "fs", .color[0] = COG_GFX_FORMAT_BGRA8_SRGB};
    if (vertices) desc.buffers[0] = (cog_gfx_vertex_layout){.stride = 8, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}}};
    cog_gfx_pipeline pipeline = gfx_api->pipeline_create(core_api->new_resource_id(), &desc);
    while (gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return (cog_gfx_pipeline){};
    return gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_READY ? pipeline : (cog_gfx_pipeline){};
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
        while (core_api->get_resource_state(ids[i]) == COG_RESOURCE_PENDING) {
            if (!platform_api->test_step()) return false;
            answer_held();
        }
    return true;
}

static void run_offscreen(cog_test_fn body) {
    platform_api->on_render(render, nullptr);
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

// ---- each kind loaded, drawing nothing until ready

static const char *const loaded[] = {checker_id, quadrants_id, fill_id, lato_id, quarter_id};

static void loading(void) {
    serve(files, true);
    // Each get gives its id's handle at once.
    cog_gfx_texture checker = gfx_api->texture_get(checker_id), quadrants = gfx_api->texture_get(quadrants_id);
    cog_gfx_shader fill = gfx_api->shader_get(fill_id);
    cog_gfx_font font = gfx_api->font_get(lato_id);
    cog_gfx_buffer vertices = gfx_api->buffer_get(quarter_id);
    CHECK_EQ_UINT(core_api->resource_id(checker_id).id, checker.id);
    CHECK_EQ_UINT(core_api->resource_id(quadrants_id).id, quadrants.id);
    CHECK_EQ_UINT(core_api->resource_id(fill_id).id, fill.id);
    CHECK_EQ_UINT(core_api->resource_id(lato_id).id, font.id);
    CHECK_EQ_UINT(core_api->resource_id(quarter_id).id, vertices.id);
    // Drawn while their files are held: nothing drawn, nothing logged.
    CHECK(draw(checker, vertices));
    while (!held_count()) CHECK(platform_api->test_step());
    PROBE(TOP(MAGENTA), QUARTER(MAGENTA), CLEAR);
    CHECK(settle(loaded, COUNT(loaded)));
    for (size_t i = 0; i < COUNT(loaded); i++)
        CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(loaded[i]));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->shader_get_state(fill));
    // The shader's include was read beside it.
    CHECK_EQ_INT(1, reads_of("shaders/common.wgsl"));
    // Images sRGB, with full chains: the last mip is the average, taken in linear space.
    CHECK_EQ_INT(4, gfx_api->texture_get_size(checker).w);
    CHECK_EQ_INT(16, gfx_api->texture_get_size(quadrants).w);
    PROBE(TOP(AVERAGE(1)), QUARTER(GREEN), CLEAR);
    CHECK(draw(quadrants, vertices));
    PROBE(TOP(AVERAGE(4)));
    // An SDF font that lays text out.
    CHECK_EQ_INT(COG_GFX_FONT_SDF, cog_gfx_font_get_face(font).rendering);
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(2, gfx_api->font_layout_text(font, "Hi", &(cog_gfx_text_style){.size = 1}, glyphs, 4));
    CHECK(glyphs[1].rect.x > glyphs[0].rect.x);
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, "Hi", &(cog_gfx_text_style){.size = 1});
    CHECK(gfx_api->text_get_info(text).size.x > 0);
    gfx_api->text_destroy(text);
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(loading)

TEST_CHILD(loads_each_kind) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_loading);
}

TEST(a_png_jpeg_wgsl_ttf_and_bin_got_at_once_draw_nothing_until_ready_then_load_as_texture_shader_font_and_buffer) {
    struct test_child child;
    SPAWN(loads_each_kind, &child);
    check_child(&child);
}

// ---- an id whose file is of another format than its extension's, as a resource set's version may be

static const char *const renamed[] = {"art/a_jpeg.png", "art/a_png.jpg", quarter_id};

static void loading_renamed_images(void) {
    serve(FILES(BINARY(renamed[0], quadrants_jpg), BINARY(renamed[1], checker_png), BINARY(quarter_id, quarter)), false);
    cog_gfx_texture jpeg = gfx_api->texture_get(renamed[0]), png = gfx_api->texture_get(renamed[1]);
    cog_gfx_buffer vertices = gfx_api->buffer_get(quarter_id); // for draw, which draws both
    CHECK(settle(renamed, COUNT(renamed)));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(renamed[0]));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(renamed[1]));
    // Each its own file's image: its size, and its average.
    CHECK_EQ_INT(16, gfx_api->texture_get_size(jpeg).w);
    CHECK_EQ_INT(4, gfx_api->texture_get_size(png).w);
    CHECK(draw(jpeg, vertices));
    PROBE(TOP(AVERAGE(4)));
    CHECK(draw(png, vertices));
    PROBE(TOP(AVERAGE(1)));
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(loading_renamed_images)

TEST_CHILD(loads_renamed_images) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_loading_renamed_images);
}

TEST(a_jpeg_loads_through_an_id_ending_in_png_and_a_png_through_one_ending_in_jpg) {
    struct test_child child;
    SPAWN(loads_renamed_images, &child);
    check_child(&child);
}

// ---- files that fail their ids

static const char *const failing[] = {"bad/corrupt.png", "bad/broken.wgsl", "bad/not_a_font.ttf"};

static void failing_files(void) {
    serve(files, false);
    cog_gfx_texture texture = gfx_api->texture_get(failing[0]);
    cog_gfx_shader shader = gfx_api->shader_get(failing[1]);
    cog_gfx_font font = gfx_api->font_get(failing[2]);
    CHECK(texture.id && shader.id && font.id);
    CHECK(settle(failing, COUNT(failing)));
    for (size_t i = 0; i < COUNT(failing); i++) CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(failing[i]));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(texture));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->shader_get_state(shader));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->font_get_state(font));
    // Some more steps, logging nothing more.
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
}

BODY(failing_files)

TEST_CHILD(fails_files) {
    test_register_builtins();
    test_get_apis();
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
    static const char *const logged[] = {"ERROR: \"bad/corrupt.png\": texture: no registered decoder takes the file\n",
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

// ---- a text a loader makes whose font fails

static cog_gfx_text find_label(int index) {
    return (cog_gfx_text){core_api->resource_id(index ? "game.labels#1" : "game.labels#0").id};
}

// Two texts, the first of a font that fails.
static void load_labels(void *, cog_resource, const char *, cog_bytes, cog_bytes, bool) {
    static const char *const fonts[] = {"bad/not_a_font.ttf", "fonts/lato.ttf"};
    for (int i = 0; i < 2; i++)
        gfx_api->text_create((cog_resource){find_label(i).id}, gfx_api->font_get(fonts[i]), "Hi",
                             &(cog_gfx_text_style){.size = 10});
}

static bool draws_nothing(cog_gfx_text text) {
    cog_gfx_text_info info = gfx_api->text_get_info(text);
    return gfx_api->text_get_state(text) == COG_RESOURCE_READY && info.size.x == 0 && info.size.y == 0 &&
           gfx_api->text_get_caret(text, 1).h == 0;
}

static void failing_font(void) {
    serve(files, false);
    core_api->loader_register("*.labels", 0, load_labels, nullptr);
    static const char *const id = "game.labels";
    core_api->resources_load(&id, 1);
    CHECK(settle(&id, 1));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
    CHECK(draws_nothing(find_label(0)));
    CHECK(gfx_api->text_get_info(find_label(1)).size.x > 0 && gfx_api->text_get_caret(find_label(1), 1).h > 0);

    // Its words changed, then loaded again, it logs nothing more.
    gfx_api->text_update(find_label(0), "Hello", nullptr);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK(draws_nothing(find_label(0)));
    CHECK_EQ_STR("Hello", gfx_api->text_get_info(find_label(0)).string);
    core_api->resource_reload(id);
    CHECK(settle(&id, 1));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));

    // A game's own text fails with its font.
    cog_gfx_text own = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("bad/not_a_font.ttf"), "Hi",
                                            &(cog_gfx_text_style){.size = 10});
    while (gfx_api->text_get_state(own) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->text_get_state(own));
}

BODY(failing_font)

TEST_CHILD(loads_a_text_of_a_failing_font) {
    test_register_headless();
    test_get_apis();
    run_offscreen(body_failing_font);
}

TEST(a_text_a_loader_makes_draws_nothing_once_its_font_fails_and_its_id_loads) {
    struct test_child child;
    SPAWN(loads_a_text_of_a_failing_font, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_INT(1, count_of(child.output, "ERROR: \"game.labels#0\": text: it draws nothing: its font "
                                           "bad/not_a_font.ttf failed or is gone\n"));
    CHECK_EQ_INT(1, count_of(child.output, "ERROR: text 0x"));
    CHECK_EQ_INT(3, count_of(child.output, "ERROR: ")); // and the font's own
}

// ---- a game's loaders in place of the built-ins

static const char *const overridden[] = {checker_id, quadrants_id, "art/rgba.png", lato_id, "fonts/pixel/proggy.ttf"};

// The game's loader for every PNG: a 1 x 1 texture, counted.
static uint32_t pngs_loaded;

static void load_png(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    static const uint8_t white[4] = {255, 255, 255, 255};
    __atomic_fetch_add(&pngs_loaded, 1, __ATOMIC_RELAXED);
    gfx_api->texture_create(res, &(cog_gfx_texture_desc){
                                     .format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {1, 1}, .data = COG_BYTES(white)});
}

// The game's loader for its pixel fonts.
static void load_pixel_font(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    gfx_api->font_create(res, file, &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_PIXEL});
}

static void overriding(void) {
    serve(FILES(BINARY(checker_id, checker_png), BINARY("art/rgba.png", rgba_png), BINARY(quadrants_id, quadrants_jpg),
                BINARY(lato_id, lato), BINARY("fonts/pixel/proggy.ttf", proggy_clean)),
          false);
    cog_gfx_texture checker = gfx_api->texture_get(checker_id), rgba = gfx_api->texture_get("art/rgba.png");
    cog_gfx_texture quadrants = gfx_api->texture_get(quadrants_id);
    cog_gfx_font lato_font = gfx_api->font_get(lato_id), proggy = gfx_api->font_get("fonts/pixel/proggy.ttf");
    CHECK(settle(overridden, COUNT(overridden)));
    for (size_t i = 0; i < COUNT(overridden); i++)
        CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(overridden[i]));
    // Every PNG through the game's loader, and the JPEG still through the built-in.
    CHECK_EQ_UINT(2, __atomic_load_n(&pngs_loaded, __ATOMIC_RELAXED));
    CHECK_EQ_INT(1, gfx_api->texture_get_size(checker).w);
    CHECK_EQ_INT(1, gfx_api->texture_get_size(rgba).w);
    CHECK_EQ_INT(16, gfx_api->texture_get_size(quadrants).w);
    // The pixel font through the game's loader, and other TTFs still SDF.
    CHECK_EQ_INT(COG_GFX_FONT_PIXEL, cog_gfx_font_get_face(proggy).rendering);
    CHECK_EQ_INT(COG_GFX_FONT_SDF, cog_gfx_font_get_face(lato_font).rendering);
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(overriding)

TEST_CHILD(overrides_the_built_ins) {
    test_register_builtins();
    test_get_apis();
    // As a game's main() registers them, before cog_run.
    core_api->loader_register("*.png", COG_LOADER_READ_FILE, load_png, nullptr);
    core_api->loader_register("fonts/pixel/*.ttf", COG_LOADER_READ_FILE, load_pixel_font, nullptr);
    run_offscreen(body_overriding);
}

TEST(a_games_loader_for_png_before_the_run_takes_every_png_and_one_for_pixel_ttfs_only_those) {
    struct test_child child;
    SPAWN(overrides_the_built_ins, &child);
    check_child(&child);
}

// ---- unloaded to 0, then got again

static const char *const reloaded[] = {checker_id, quarter_id};

static void unloading(void) {
    serve(files, false);
    cog_gfx_texture checker = gfx_api->texture_get(checker_id);
    cog_gfx_buffer vertices = gfx_api->buffer_get(quarter_id);
    CHECK(draw(checker, vertices));
    CHECK(settle(reloaded, COUNT(reloaded)));
    PROBE(TOP(AVERAGE(1)), QUARTER(GREEN), CLEAR);
    // The get's hold released: each resource destroyed, its handle drawing nothing, logging nothing.
    core_api->resources_unload(reloaded, COUNT(reloaded));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(checker_id));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(checker));
    PROBE(TOP(MAGENTA), QUARTER(MAGENTA), CLEAR);
    // Got again: loaded again, into the same handles.
    CHECK_EQ_UINT(checker.id, gfx_api->texture_get(checker_id).id);
    CHECK_EQ_UINT(vertices.id, gfx_api->buffer_get(quarter_id).id);
    CHECK(settle(reloaded, COUNT(reloaded)));
    CHECK_EQ_INT(2, reads_of(checker_id));
    CHECK_EQ_INT(2, reads_of(quarter_id));
    PROBE(TOP(AVERAGE(1)), QUARTER(GREEN), CLEAR);
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(unloading)

TEST_CHILD(unloads_and_gets_again) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_unloading);
}

TEST(an_id_unloaded_to_0_draws_nothing_and_a_get_loads_it_again_into_the_same_handle) {
    struct test_child child;
    SPAWN(unloads_and_gets_again, &child);
    check_child(&child);
}

// ---- registered by gfx's plugin

// One id of each of gfx's patterns.
static const struct {
    const char *id;
    uint32_t flags;
} of_each_pattern[] = {
    {"a.png", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS}, {"a.jpg", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS},
    {"a.jpeg", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS}, {"a.wgsl", COG_LOADER_READ_FILE},
    {"a.ttf", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS}, {"a.otf", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS},
    {"a.bin", COG_LOADER_READ_FILE},
};

TEST_CHILD(matches_without_and_with_gfx) {
    cog_core_builtin_register();
    cog_platform_builtin_register();
    cog_loader loader;
    char tie[256] = "";
    // Without gfx, core's "*" takes every one of them.
    for (size_t i = 0; i < COUNT(of_each_pattern); i++) {
        CHECK(cog_match_loader(of_each_pattern[i].id, &loader, tie, sizeof tie));
        CHECK(loader.fn == cog_data_load);
    }
    // gfx registered: its own loader each, reading its file, and an image's or a font's traits.
    cog_gfx_builtin_register();
    for (size_t i = 0; i < COUNT(of_each_pattern); i++) {
        CHECK(cog_match_loader(of_each_pattern[i].id, &loader, tie, sizeof tie));
        CHECK(loader.fn != cog_data_load);
        CHECK_EQ_UINT(of_each_pattern[i].flags, loader.flags);
    }
    CHECK_EQ_STR("", tie);
}

TEST(a_composition_without_gfx_has_none_of_its_loaders_and_registering_gfx_registers_one_for_each_of_its_patterns) {
    struct test_child child;
    SPAWN(matches_without_and_with_gfx, &child);
    check_child(&child);
}

// ---- the loaders reaching gfx through the registry

// Each kind loaded, its create seen by the counting gfx.
static void loading_through_a_counting_gfx(void) {
    serve(files, false);
    gfx_api->texture_get(checker_id);
    gfx_api->texture_get(quadrants_id);
    gfx_api->shader_get(fill_id);
    gfx_api->font_get(lato_id);
    gfx_api->buffer_get(quarter_id);
    CHECK(settle(loaded, COUNT(loaded)));
    for (size_t i = 0; i < COUNT(loaded); i++)
        CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(loaded[i]));
    CHECK_EQ_INT(2, TEST_GFX_CALLS(texture_create_image));
    CHECK_EQ_INT(1, TEST_GFX_CALLS(shader_create));
    CHECK_EQ_INT(1, TEST_GFX_CALLS(font_create));
    CHECK_EQ_INT(1, TEST_GFX_CALLS(buffer_create));
}

BODY(loading_through_a_counting_gfx)

TEST_CHILD(loads_through_a_counting_gfx) {
    test_compose_counting_gfx();
    run_offscreen(body_loading_through_a_counting_gfx);
}

TEST(a_gfx_wrapped_after_the_builtins_sees_each_files_create_from_gfxs_loaders) {
    struct test_child child;
    SPAWN(loads_through_a_counting_gfx, &child);
    check_child(&child);
}
