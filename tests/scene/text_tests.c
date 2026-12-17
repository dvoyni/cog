// Text nodes (api.md, scene and Fonts; architecture.md, Scene, Text, and Graphics, Fonts): NULL text and style, and
// the colour and outline calls given 0, a stale node, a node with no text and a background job's item, in this
// process; then, each in a child stepping an offscreen cog_test_run under a pixel-perfect camera: "Hello" drawn; a
// wrapped, aligned and pivoted text where layout places it; the glyph mesh built once per change and freed with its
// node; a fresh font with fallbacks appearing whole, and a font whose id still loads; the SDF, bitmap and pixel
// renderings; colour and outline; and a custom text material.

#include "core/core.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "gfx/resources.h"
#include "offscreen.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const unsigned char jetbrains_mono[] = {
#embed "../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};
static const unsigned char proggy_clean[] = {
#embed "../../vendor/test_fonts/ProggyClean.ttf"
};
static const unsigned char noto_sans_sc[] = {
#embed "../../vendor/test_fonts/NotoSansSC-Subset.otf"
};

static const cog_gfx_text_style size_32 = {.size = 32};

// A new font of file, in rendering at raster_size, 0 for its default.
static cog_gfx_font font_of(cog_bytes file, cog_gfx_font_rendering rendering, float raster_size) {
    return cog_gfx_font_create(cog_new_resource_id(), file,
                               &(cog_gfx_font_desc){.rendering = rendering, .raster_size = raster_size});
}

#define FONT(file, rendering, raster_size) font_of(COG_BYTES(file), rendering, raster_size)

// ---- refusals, with no device

TEST(set_text_given_a_null_text_or_style_does_nothing_and_logs_it) {
    EXPECT_ERROR("cog_legacy_node_set_text: text is NULL");
    EXPECT_ERROR("cog_legacy_node_set_text: style is NULL");
    cog_scene world = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(world, (cog_legacy_node){});
    cog_gfx_font font = cog_gfx_font_get("cog:fonts/default");
    cog_legacy_node_set_text(node, font, nullptr, &size_32);
    CHECK(strstr(cog_get_last_error(), "cog_legacy_node_set_text: text is NULL"));
    cog_legacy_node_set_text(node, font, "Hello", nullptr);
    CHECK(strstr(cog_get_last_error(), "cog_legacy_node_set_text: style is NULL"));
    // Neither made it a text node.
    CHECK(!cog_scene_node_carries(node, COG_SCENE_MESH));
    cog_scene_destroy(world);
}

TEST(text_colour_and_outline_ignore_node_0_silently_and_log_a_stale_node_and_one_with_no_text) {
    EXPECT_ERROR("cog_legacy_node_set_text_color: node 0x");
    EXPECT_ERROR("cog_legacy_node_set_text_outline: node 0x");
    cog_scene world = cog_scene_create(cog_world_create());
    cog_legacy_node plain = cog_legacy_node_create(world, (cog_legacy_node){});
    cog_legacy_node_set_text_color(plain, (cog_color){255, 0, 0, 255});
    CHECK(strstr(cog_get_last_error(), "has no text"));
    cog_legacy_node_set_text_outline(plain, (cog_color){255, 0, 0, 255}, 0.1f);
    CHECK(strstr(cog_get_last_error(), "has no text"));
    CHECK_EQ_UINT(0, cog_scene_node_instance_data(plain).size);
    // Node 0 leaves the last error as it was.
    char last[256];
    snprintf(last, sizeof last, "%s", cog_get_last_error());
    cog_legacy_node_set_text_color((cog_legacy_node){}, (cog_color){255, 0, 0, 255});
    cog_legacy_node_set_text_outline((cog_legacy_node){}, (cog_color){255, 0, 0, 255}, 0.1f);
    CHECK_EQ_STR(last, cog_get_last_error());
    cog_legacy_node stale = cog_legacy_node_create(world, (cog_legacy_node){});
    cog_legacy_node_destroy(stale);
    cog_legacy_node_set_text_color(stale, (cog_color){255, 0, 0, 255});
    CHECK(strstr(cog_get_last_error(), "is stale"));
    cog_legacy_node_set_text_outline(stale, (cog_color){255, 0, 0, 255}, 0.1f);
    CHECK(strstr(cog_get_last_error(), "is stale"));
    cog_scene_destroy(world);
}

static bool colour_text(void *payload, uint32_t) {
    cog_legacy_node node = *(cog_legacy_node *)payload;
    cog_legacy_node_set_text_color(node, (cog_color){255, 0, 0, 255});
    cog_legacy_node_set_text_outline(node, (cog_color){0, 255, 0, 255}, 0.1f);
    return true;
}

TEST(text_colour_and_outline_from_a_background_job_leave_the_text_as_it_was_and_log_it) {
    EXPECT_ERROR("cog_legacy_node_set_text_color: scene and node calls do nothing in a background job");
    EXPECT_ERROR("cog_legacy_node_set_text_outline: scene and node calls do nothing in a background job");
    cog_scene world = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(world, (cog_legacy_node){});
    cog_legacy_node_set_text(node, cog_gfx_font_get("cog:fonts/default"), "Hello", &size_32);
    cog_legacy_node_set_text_color(node, (cog_color){0, 0, 255, 255});
    cog_bytes before = cog_scene_node_instance_data(node);
    CHECK_EQ_UINT(COG_TEXT_INSTANCE_SIZE, before.size);
    unsigned char kept[COG_TEXT_INSTANCE_SIZE];
    memcpy(kept, before.ptr, sizeof kept);
    cog_job job = cog_job_run(colour_text, &node, 1, COG_JOB_BACKGROUND);
    cog_job_wait(job);
    cog_job_release(job);
    CHECK(!memcmp(kept, cog_scene_node_instance_data(node).ptr, sizeof kept));
    cog_scene_destroy(world);
}

// ---- what the drawing children share

// The coverage of font's glyph for codepoint at its raster size, padded as its rendering pads it, so drawn at its raster
// size it lies pixel for pixel on its rect, its rows from its top. The default font's raster size is 32.
static cog_gfx_glyph_raster coverage_of(cog_gfx_font font, uint32_t codepoint) {
    cog_gfx_font_face how = cog_gfx_font_get_face(font);
    return cog_gfx_face_coverage(how.face, cog_gfx_face_glyph_index(how.face, codepoint), how.raster_size,
                                 how.rendering == COG_GFX_FONT_SDF ? cog_gfx_sdf_padding(how.spread) : 0);
}

// The first and last columns of the first run of pixels at least half covered on row of raster.
static void first_run(const cog_gfx_glyph_raster *raster, int32_t row, int32_t *first, int32_t *last) {
    const uint8_t *line = raster->pixels + (size_t)row * (size_t)raster->size.w;
    *first = 0;
    while (*first < raster->size.w && line[*first] < 128) ++*first;
    *last = *first;
    while (*last + 1 < raster->size.w && line[*last + 1] >= 128) ++*last;
}

// The position in the node of the middle of the first run of pixels at least half covered on the row a quarter of the
// way down glyph's box, its rect in the node at size: for an H, the middle of its left stem, above its crossbar.
static cog_vec2 first_stroke(cog_gfx_font font, uint32_t codepoint, cog_rect rect, float size) {
    cog_gfx_glyph_raster raster = coverage_of(font, codepoint);
    int32_t row = raster.size.h / 4, first, last;
    first_run(&raster, row, &first, &last);
    cog_free(raster.pixels);
    float scale = size / cog_gfx_font_get_face(font).raster_size;
    return (cog_vec2){rect.x + scale * (float)(first + last + 1) / 2, rect.y + rect.h - scale * ((float)row + 0.5f)};
}

// The target as the next render draws it, its B, G, R and A bytes row by row from its top left.
static uint8_t drawn[target_width * target_height * 4];

static bool read_target(void) {
    return read_whole_target(drawn);
}

static const uint8_t *pixel_at(int32_t x, int32_t y) {
    return pixel_in(drawn, x, y);
}

// Steps until the text shader is ready, and the text nodes have built count glyph meshes, then once more, so the next
// render draws the last.
static bool settle_text(uint64_t count) {
    if (!settle_shader(cog_gfx_shader_get("cog:shaders/text"))) return false;
    while (cog_scene_text_meshes_built() < count)
        if (!cog_test_step()) return false;
    return cog_test_step();
}

// Whether mesh is gone: its handle stale, which a use of it logs.
static bool gone(cog_mesh mesh) {
    cog_mesh_get_bounds(mesh);
    return strstr(cog_get_last_error(), "cog_mesh_get_bounds: ") && strstr(cog_get_last_error(), " is stale");
}

// ---- "Hello" drawn

static void drawing_hello(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = cog_gfx_font_get("cog:fonts/default");
    cog_legacy_node_set_text(cog_legacy_node_create(scene, (cog_legacy_node){}), font, "Hello", &size_32);
    CHECK(settle_text(1));
    CHECK_EQ_FLOAT(32, cog_gfx_font_get_face(font).raster_size, 0);
    cog_gfx_text_glyph glyphs[5];
    CHECK_EQ_UINT(5, cog_gfx_font_layout_text(font, "Hello", &size_32, glyphs, 5));
    cog_vec2 stem = first_stroke(font, 'H', glyphs[0].rect, 32), measured = cog_gfx_font_measure_text(font, "Hello", &size_32);
    PROBE({AT(stem.x, stem.y), WHITE, 8}, {AT(0, measured.y / 2 + 4), BLUE}, {AT(0, -measured.y / 2 - 4), BLUE});

    // The ink's columns, over the whole target.
    CHECK(read_target());
    static const uint8_t blue[4] = BLUE;
    int32_t left = target_width, right = -1;
    for (int32_t y = 0; y < target_height; y++)
        for (int32_t x = 0; x < target_width; x++)
            if (memcmp(pixel_at(x, y), blue, 4) != 0) {
                if (x < left) left = x;
                if (x > right) right = x;
            }
    CHECK_EQ_FLOAT((float)target_width / 2 - measured.x / 2, (float)left, 2);
    CHECK_EQ_FLOAT((float)target_width / 2 + measured.x / 2, (float)(right + 1), 2);
}

BODY(drawing_hello)

TEST_CHILD(draws_hello) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_drawing_hello);
}

TEST(hello_at_size_32_draws_white_inside_its_hs_stem_the_clear_colour_outside_and_spans_its_measured_width_centred) {
    struct test_child child;
    SPAWN(draws_hello, &child);
    check_child(&child);
}

// ---- a text wrapped, aligned right and pivoted at its top right corner, drawn where layout places it

static void drawing_laid_out(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = cog_gfx_font_get("cog:fonts/default");
    static const char text[] = "HH HH HHH";
    // Pivoted so the block lies left of the node and below it: from -max_width to 0, and from 0 down.
    const cog_gfx_text_style style = {
        .size = 32, .max_width = 130, .align = COG_GFX_TEXT_ALIGN_RIGHT, .pivot = {0.5f, 0.5f}};
    cog_legacy_node_set_text(cog_legacy_node_create(scene, (cog_legacy_node){}), font, text, &style);
    CHECK(settle_text(1));
    cog_gfx_text_glyph glyphs[sizeof text];
    uint32_t count = cog_gfx_font_layout_text(font, text, &style, glyphs, sizeof text);
    CHECK_EQ_UINT(9, count);
    // "HH HH" on the first line, "HHH" on the second, its right edge where the first's is.
    float second_line = glyphs[6].rect.y, first_line = glyphs[0].rect.y;
    CHECK(second_line < first_line - 30);
    CHECK_EQ_FLOAT(glyphs[4].rect.x + glyphs[4].rect.w, glyphs[8].rect.x + glyphs[8].rect.w, 0.5f);
    probe_point points[16];
    size_t n = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (!glyphs[i].sprite.id) continue;
        cog_vec2 stem = first_stroke(font, 'H', glyphs[i].rect, 32);
        points[n++] = (probe_point){AT((int32_t)floorf(stem.x), (int32_t)floorf(stem.y)), WHITE, 8};
    }
    CHECK_EQ_UINT(7, n);
    // Left of the shorter second line, right of the block and above it: the clear colour.
    cog_vec2 measured = cog_gfx_font_measure_text(font, text, &style);
    points[n++] = (probe_point){AT((int32_t)glyphs[6].rect.x - 8, (int32_t)(second_line + glyphs[6].rect.h / 2)), BLUE};
    points[n++] = (probe_point){AT(4, -(int32_t)measured.y / 2), BLUE};
    points[n++] = (probe_point){AT(-(int32_t)measured.x / 2, 4), BLUE};
    probe_check(points, n, __FILE__, __LINE__);
}

BODY(drawing_laid_out)

TEST_CHILD(draws_laid_out) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_drawing_laid_out);
}

TEST(a_wrapped_right_aligned_text_pivoted_at_its_top_right_draws_its_glyphs_where_layout_places_them) {
    struct test_child child;
    SPAWN(draws_laid_out, &child);
    check_child(&child);
}

// ---- the glyph mesh: built once per change of text, font or style, kept with its material, freed with its node

// The errors a child logs, counted instead of written, so it checks them itself.
static uint32_t errors_logged;

static void count_errors(void *, cog_log_level level, const char *) {
    if (level >= COG_LOG_ERROR) __atomic_add_fetch(&errors_logged, 1, __ATOMIC_RELAXED);
}

static void rebuilding(void) {
    cog_on_log(count_errors, nullptr);
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = cog_gfx_font_get("cog:fonts/default");
    cog_gfx_font other = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 0);
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){}), second = cog_legacy_node_create(scene, (cog_legacy_node){}),
             third = cog_legacy_node_create(scene, (cog_legacy_node){});
    uint64_t built = cog_scene_text_meshes_built();
    cog_legacy_node_set_text(node, font, "Hello", &size_32);
    cog_legacy_node_set_text(second, font, "world", &size_32);
    cog_legacy_node_set_text(third, other, "Hello", &size_32);
    CHECK(settle_text(built += 3));
    cog_mesh mesh = cog_legacy_node_get_mesh(node);
    cog_material material = cog_legacy_node_get_material(node);
    CHECK(mesh.id && material.id);
    // One text material per font.
    CHECK_EQ_UINT(material.id, cog_legacy_node_get_material(second).id);
    CHECK(cog_legacy_node_get_material(third).id && cog_legacy_node_get_material(third).id != material.id);
    CHECK(cog_legacy_node_get_mesh(second).id && cog_legacy_node_get_mesh(second).id != mesh.id);

    // Frames, and the same text again, build nothing.
    for (int i = 0; i < 4; i++) CHECK(cog_test_step());
    cog_legacy_node_set_text(node, font, "Hello", &size_32);
    for (int i = 0; i < 4; i++) CHECK(cog_test_step());
    CHECK_EQ_UINT(built, cog_scene_text_meshes_built());

    // Each change of text, style or font builds it once, into the same mesh.
    cog_legacy_node_set_text(node, font, "Hello!", &size_32);
    CHECK(settle_text(++built));
    cog_legacy_node_set_text(node, font, "Hello!", &(cog_gfx_text_style){.size = 16});
    CHECK(settle_text(++built));
    cog_legacy_node_set_text(node, other, "Hello!", &(cog_gfx_text_style){.size = 16});
    CHECK(settle_text(++built));
    for (int i = 0; i < 4; i++) CHECK(cog_test_step());
    CHECK_EQ_UINT(built, cog_scene_text_meshes_built());
    CHECK_EQ_UINT(mesh.id, cog_legacy_node_get_mesh(node).id);
    CHECK_EQ_UINT(cog_legacy_node_get_material(third).id, cog_legacy_node_get_material(node).id);
    CHECK(was_drawn(node));

    // A stale font changes nothing, and logs it.
    cog_gfx_font stale = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 0);
    cog_gfx_font_destroy(stale);
    cog_legacy_node_set_text(node, stale, "world", &size_32);
    CHECK(strstr(cog_get_last_error(), "cog_legacy_node_set_text: ") && strstr(cog_get_last_error(), "is stale"));
    CHECK_EQ_UINT(1, errors_logged);
    for (int i = 0; i < 4; i++) CHECK(cog_test_step());
    CHECK_EQ_UINT(built, cog_scene_text_meshes_built());
    CHECK_EQ_UINT(mesh.id, cog_legacy_node_get_mesh(node).id);
    CHECK(was_drawn(node));

    // Freed with its node, once the node is given another mesh, and with its scene.
    cog_legacy_node_destroy(node);
    CHECK(gone(mesh));
    cog_mesh quad = cog_mesh_get("cog:meshes/quad"), of_second = cog_legacy_node_get_mesh(second);
    cog_legacy_node_set_mesh(second, quad);
    CHECK(gone(of_second));
    CHECK_EQ_UINT(quad.id, cog_legacy_node_get_mesh(second).id);
    cog_legacy_node_set_text_color(second, (cog_color){255, 0, 0, 255});
    CHECK(strstr(cog_get_last_error(), "cog_legacy_node_set_text_color: ") && strstr(cog_get_last_error(), "has no text"));
    CHECK_EQ_UINT(4, errors_logged);
    cog_mesh of_third = cog_legacy_node_get_mesh(third);
    cog_scene_destroy(scene);
    CHECK(gone(of_third));
    CHECK_EQ_UINT(5, errors_logged);
    cog_gfx_font_destroy(other);
}

BODY(rebuilding)

TEST_CHILD(rebuilds) {
    cog_scene_inspect(true);
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_rebuilding);
}

TEST(the_glyph_mesh_is_built_once_per_change_of_text_font_or_style_and_freed_with_its_node_or_for_another_mesh) {
    struct test_child child;
    SPAWN(rebuilds, &child);
    check_child(&child);
}

// ---- a fresh font with fallbacks appears whole; a font whose id still loads draws nothing, silently, until it loads

// The characters only the CJK font holds.
static const char mixed[] = "K日本g";

static void appearing_whole(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font latin = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 32), cjk = FONT(noto_sans_sc, COG_GFX_FONT_SDF, 0);
    cog_gfx_font_set_fallback(latin, cjk);
    CHECK(settle_shader(cog_gfx_shader_get("cog:shaders/text")));
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_text(node, latin, mixed, &size_32);
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(4, cog_gfx_font_layout_text(latin, mixed, &size_32, glyphs, 4));
    CHECK_EQ_UINT(0, cog_legacy_node_get_mesh(node).id);
    // Until its last glyph is rasterized it draws nothing, and then all of it, from the frame it is whole.
    for (bool whole = false; !whole;) {
        CHECK(cog_test_step());
        whole = true;
        for (int i = 0; i < 4; i++)
            whole = whole && state_of(glyphs[i].sprite.id, &cog_gfx_sprite_resource) == COG_RESOURCE_READY;
        if (was_drawn(node)) CHECK(whole);
    }
    CHECK(cog_test_step());
    CHECK(was_drawn(node));
    cog_vec2 stem = first_stroke(latin, 'K', glyphs[0].rect, 32);
    PROBE({AT((int32_t)floorf(stem.x), (int32_t)floorf(stem.y)), WHITE, 8});
}

BODY(appearing_whole)

TEST_CHILD(appears_whole) {
    cog_scene_inspect(true);
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_appearing_whole);
}

TEST(a_text_of_a_fresh_font_draws_nothing_until_every_glyph_fallbacks_included_is_rasterized_then_all_of_it) {
    struct test_child child;
    SPAWN(appears_whole, &child);
    check_child(&child);
}

// Fonts from their files, as a game's loader makes them.
static void load_font(void *, cog_resource res, const char *, cog_bytes file, bool) {
    cog_gfx_font_create(res, file, nullptr);
}

static void loading_the_font(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    mount_held();
    cog_on_resource_request("held/*.ttf", true, load_font, nullptr);
    cog_gfx_font font = cog_gfx_font_get("held/text.ttf");
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_font_get_state(font));
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_text(node, font, "H", &size_32);
    CHECK(settle_shader(cog_gfx_shader_get("cog:shaders/text")));
    for (bool asked = false; !asked;) {
        CHECK(cog_test_step());
        CHECK(!was_drawn(node));
        cog_mutex_lock(&held.lock);
        asked = held.asked;
        cog_mutex_unlock(&held.lock);
    }
    for (int i = 0; i < 4; i++) {
        CHECK(cog_test_step());
        CHECK(!was_drawn(node));
    }
    CHECK_EQ_UINT(0, cog_legacy_node_get_mesh(node).id);
    cog_fs_complete_read(held.request, COG_FS_OK, COG_BYTES(jetbrains_mono));
    CHECK(settle_id("held/text.ttf"));
    while (!was_drawn(node)) CHECK(cog_test_step());
    cog_gfx_text_glyph glyph;
    CHECK_EQ_UINT(1, cog_gfx_font_layout_text(font, "H", &size_32, &glyph, 1));
    // An SDF font at its default 48 pixels to the em, drawn at 32.
    cog_vec2 stem = first_stroke(font, 'H', glyph.rect, 32);
    PROBE({AT((int32_t)floorf(stem.x), (int32_t)floorf(stem.y)), WHITE, 8});
}

BODY(loading_the_font)

TEST_CHILD(loads_the_font) {
    cog_scene_inspect(true);
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_loading_the_font);
}

TEST(a_text_of_a_font_whose_id_still_loads_draws_nothing_and_logs_nothing_until_it_loads_then_draws_with_no_call) {
    struct test_child child;
    SPAWN(loads_the_font, &child);
    check_child(&child);
}

// ---- the renderings

// Whether bytes are within tolerance of expected's B, G and R.
static bool near(const uint8_t *bytes, const uint8_t *expected, int tolerance) {
    for (int i = 0; i < 3; i++)
        if (abs(bytes[i] - expected[i]) > tolerance) return false;
    return true;
}

static void drawing_large_sdf(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = cog_gfx_font_get("cog:fonts/default");
    // Four times its raster size.
    const cog_gfx_text_style style = {.size = 128};
    cog_legacy_node_set_text(cog_legacy_node_create(scene, (cog_legacy_node){}), font, "H", &style);
    CHECK(settle_text(1));
    cog_gfx_text_glyph glyph;
    CHECK_EQ_UINT(1, cog_gfx_font_layout_text(font, "H", &style, &glyph, 1));
    CHECK(read_target());
    // Across the row a quarter of the way down: two stems of white, the clear colour around them, and at most two
    // pixels between at each of their four edges.
    static const uint8_t white[4] = WHITE, blue[4] = BLUE;
    int32_t y = target_height / 2 - (int32_t)(glyph.rect.y + glyph.rect.h * 3 / 4);
    int32_t stems = 0, between = 0;
    bool in_stem = false;
    for (int32_t x = target_width / 2 + (int32_t)glyph.rect.x; x < target_width / 2 + glyph.rect.x + glyph.rect.w; x++) {
        const uint8_t *p = pixel_at(x, y);
        if (near(p, white, 16)) {
            if (!in_stem) stems++;
            in_stem = true;
        } else {
            if (!near(p, blue, 16)) between++;
            in_stem = false;
        }
    }
    CHECK_EQ_INT(2, stems);
    CHECK(between <= 2 * 4);
}

BODY(drawing_large_sdf)

TEST_CHILD(draws_large_sdf) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_drawing_large_sdf);
}

TEST(sdf_text_at_four_times_its_raster_size_keeps_sharp_edges) {
    struct test_child child;
    SPAWN(draws_large_sdf, &child);
    check_child(&child);
}

static void drawing_bitmap(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_font font = FONT(jetbrains_mono, COG_GFX_FONT_BITMAP, 16);
    const cog_gfx_text_style style = {.size = 16};
    cog_gfx_text_glyph glyph;
    CHECK_EQ_UINT(1, cog_gfx_font_layout_text(font, "a", &style, &glyph, 1));
    // Moved so the glyph's quad lies on whole pixels, each texel on a pixel.
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    float x = roundf(glyph.rect.x), top = roundf(glyph.rect.y + glyph.rect.h);
    cog_legacy_node_set_position(node, (cog_vec3){x - glyph.rect.x, top - (glyph.rect.y + glyph.rect.h), 0});
    cog_legacy_node_set_text(node, font, "a", &style);
    CHECK(settle_text(1));
    CHECK(read_target());
    cog_gfx_glyph_raster raster = coverage_of(font, 'a');
    CHECK_EQ_FLOAT((float)raster.size.w, glyph.rect.w, 1e-3f);
    CHECK_EQ_FLOAT((float)raster.size.h, glyph.rect.h, 1e-3f);
    // White over black: each pixel's linear value is its texel's coverage.
    int32_t partial = 0, wrong = 0;
    for (int32_t j = 0; j < raster.size.h; j++)
        for (int32_t i = 0; i < raster.size.w; i++) {
            uint8_t coverage = raster.pixels[j * raster.size.w + i];
            if (coverage > 16 && coverage < 239) partial++;
            const uint8_t *p = pixel_at(target_width / 2 + (int32_t)x + i, target_height / 2 - (int32_t)top + j);
            if (fabsf(cog_scene_linear(p[2]) - coverage / 255.0f) > 0.02f) wrong++;
        }
    cog_free(raster.pixels);
    CHECK(partial >= 8);
    CHECK_EQ_INT(0, wrong);
    cog_gfx_font_destroy(font);
}

BODY(drawing_bitmap)

TEST_CHILD(draws_bitmap) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_drawing_bitmap);
}

TEST(bitmap_text_at_its_raster_size_shows_each_glyphs_coverage) {
    struct test_child child;
    SPAWN(draws_bitmap, &child);
    check_child(&child);
}

static void drawing_pixel(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = FONT(proggy_clean, COG_GFX_FONT_PIXEL, 16);
    // Twice its raster size.
    cog_legacy_node_set_text(cog_legacy_node_create(scene, (cog_legacy_node){}), font, "Hi, pixels!", &size_32);
    CHECK(settle_text(1));
    CHECK(read_target());
    static const uint8_t white[4] = WHITE, blue[4] = BLUE;
    int32_t text = 0, between = 0;
    for (int32_t y = 0; y < target_height; y++)
        for (int32_t x = 0; x < target_width; x++) {
            const uint8_t *p = pixel_at(x, y);
            if (near(p, white, 1)) text++;
            else if (!near(p, blue, 1)) between++;
        }
    CHECK(text > 100);
    CHECK_EQ_INT(0, between);
    cog_gfx_font_destroy(font);
}

BODY(drawing_pixel)

TEST_CHILD(draws_pixel) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_drawing_pixel);
}

TEST(pixel_text_at_twice_its_raster_size_has_no_pixels_between_text_and_background) {
    struct test_child child;
    SPAWN(draws_pixel, &child);
    check_child(&child);
}

// ---- colour and outline

// Where the H of font's text drawn at its raster size, its rect rect, is probed, on the row a quarter of the way
// down: its left stem's middle, about 2 pixels left of the stem, and the middle of the gap between its stems, gap
// pixels wide.
typedef struct h_points {
    int32_t stem[2], outside[2], gap[2];
    int32_t gap_width;
} h_points;

static h_points h_points_of(cog_gfx_font font, cog_rect rect) {
    cog_gfx_glyph_raster raster = coverage_of(font, 'H');
    int32_t row = raster.size.h / 4, first, last, second = 0;
    first_run(&raster, row, &first, &last);
    const uint8_t *line = raster.pixels + (size_t)row * (size_t)raster.size.w;
    for (second = last + 1; second < raster.size.w && line[second] < 128;) second++;
    cog_free(raster.pixels);
    float y = rect.y + rect.h - (float)row - 0.5f;
    return (h_points){
        {AT((int32_t)floorf(rect.x + (float)(first + last + 1) / 2), (int32_t)floorf(y))},
        {AT((int32_t)floorf(rect.x + (float)first - 1.5f), (int32_t)floorf(y))},
        {AT((int32_t)floorf(rect.x + (float)(last + second + 1) / 2), (int32_t)floorf(y))},
        second - last - 1,
    };
}

#define AT_POINT(p) (p)[0], (p)[1]

static void colouring(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    // At 64 pixels to the em, its widest outline 1/16 em, 4 pixels.
    cog_gfx_font font = cog_gfx_font_create(cog_new_resource_id(), COG_BYTES(jetbrains_mono),
                                            &(cog_gfx_font_desc){.raster_size = 64, .max_outline = 1.0f / 16});
    const cog_gfx_text_style size_64 = {.size = 64};
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_text(node, font, "H", &size_64);
    CHECK(settle_text(1));
    cog_gfx_text_glyph glyph;
    CHECK_EQ_UINT(1, cog_gfx_font_layout_text(font, "H", &size_64, &glyph, 1));
    h_points h = h_points_of(font, glyph.rect);
    // The gap's middle lies 2 pixels past the SDF's reach.
    CHECK((float)h.gap_width / 2 >= cog_gfx_font_get_face(font).spread + 2);
    PROBE({AT_POINT(h.stem), WHITE, 8}, {AT_POINT(h.outside), BLUE, 8}, {AT_POINT(h.gap), BLUE});
    // The colour multiplies it, and a change of text keeps it.
    cog_legacy_node_set_text_color(node, (cog_color){255, 0, 0, 255});
    PROBE({AT_POINT(h.stem), RED, 8}, {AT_POINT(h.outside), BLUE, 8});
    cog_legacy_node_set_text(node, font, "H ", &size_64);
    CHECK(settle_text(2));
    PROBE({AT_POINT(h.stem), RED, 8});
    cog_legacy_node_set_text(node, font, "H", &size_64);
    CHECK(settle_text(3));
    // An outline of the font's widest reaches 2 pixels out and not the gap's middle; one wider is clamped to it.
    cog_legacy_node_set_text_outline(node, (cog_color){0, 255, 0, 255}, 1.0f / 16);
    PROBE({AT_POINT(h.stem), RED, 8}, {AT_POINT(h.outside), GREEN, 8}, {AT_POINT(h.gap), BLUE});
    cog_legacy_node_set_text_outline(node, (cog_color){0, 255, 0, 255}, 1);
    PROBE({AT_POINT(h.stem), RED, 8}, {AT_POINT(h.outside), GREEN, 8}, {AT_POINT(h.gap), BLUE});
    cog_legacy_node_set_text_outline(node, (cog_color){0, 255, 0, 255}, 0);
    PROBE({AT_POINT(h.stem), RED, 8}, {AT_POINT(h.outside), BLUE, 8}, {AT_POINT(h.gap), BLUE});

    // On a bitmap font at its raster size, an outline changes nothing.
    cog_gfx_font bitmap = FONT(jetbrains_mono, COG_GFX_FONT_BITMAP, 64);
    cog_legacy_node_set_text(node, bitmap, "H", &size_64);
    CHECK(settle_text(4));
    CHECK_EQ_UINT(1, cog_gfx_font_layout_text(bitmap, "H", &size_64, &glyph, 1));
    h = h_points_of(bitmap, glyph.rect);
    cog_legacy_node_set_text_outline(node, (cog_color){0, 255, 0, 255}, 1.0f / 16);
    PROBE({AT_POINT(h.stem), RED, 8}, {AT_POINT(h.outside), BLUE, 8}, {AT_POINT(h.gap), BLUE});
}

BODY(colouring)

TEST_CHILD(colours) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_colouring);
}

TEST(the_text_colour_multiplies_it_and_an_outline_surrounds_sdf_glyphs_clamped_to_max_outline_and_not_bitmap_ones) {
    struct test_child child;
    SPAWN(colours, &child);
    check_child(&child);
}

// ---- a custom text material

// cog:shaders/text's glyphs, drawn in the tint after CogText.
static const char tinted_text_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/text\n"
    "struct Tinted { text: CogText, tint: vec4f }\n"
    "@group(0) @binding(2) var<storage> instances: array<Tinted>;\n"
    "@group(1) @binding(0) var atlas_texture: texture_2d_array<f32>;\n"
    "@group(1) @binding(1) var atlas_sampler: sampler;\n"
    "struct Glyph {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) uv: vec2f,\n"
    "    @location(1) @interpolate(flat) page: u32,\n"
    "    @location(2) @interpolate(flat) instance: u32,\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f, @location(2) uv: vec2f,\n"
    "                    @location(7) page: u32) -> Glyph {\n"
    "    return Glyph(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), uv, page, i);\n"
    "}\n"
    "@fragment fn fs_color(g: Glyph) -> @location(0) vec4f {\n"
    "    let sample = textureSample(atlas_texture, atlas_sampler, g.uv, g.page).r;\n"
    "    let t = instances[cog_slot(g.instance)];\n"
    "    return vec4f(t.tint.rgb, cog_text_color(t.text, sample).a);\n"
    "}\n";

static void drawing_custom(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = cog_gfx_font_get("cog:fonts/default");
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), tinted_text_wgsl, nullptr, 0);
    cog_material custom = cog_material_create(
        cog_new_resource_id(), &(cog_material_desc){.shader = shader,
                                                    .blend = COG_GFX_BLEND_ALPHA,
                                                    .instance_component = cog_scene_legacy_instance_component(COG_TEXT_INSTANCE_SIZE + 16)});
    cog_material_set_binding(custom, "atlas_texture",
                             (cog_gfx_bind){.texture = cog_gfx_atlas_get_texture(cog_gfx_font_get_atlas(font))});
    cog_material_set_binding(custom, "atlas_sampler",
                             (cog_gfx_bind){.sampler = cog_gfx_sampler_create(
                                                 cog_new_resource_id(),
                                                 &(cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_LINEAR,
                                                                         .address = COG_GFX_ADDRESS_CLAMP})});
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_material(node, custom);
    cog_legacy_node_set_text(node, font, "H", &size_32);
    const float green[4] = {0, 1, 0, 1};
    cog_legacy_node_set_material_instance_data(node, COG_TEXT_INSTANCE_SIZE, COG_BYTES(green));
    CHECK(settle_shader(shader));
    CHECK(settle_text(1));
    CHECK_EQ_UINT(custom.id, cog_legacy_node_get_material(node).id);
    cog_gfx_text_glyph glyphs[2];
    CHECK_EQ_UINT(1, cog_gfx_font_layout_text(font, "H", &size_32, glyphs, 1));
    h_points h = h_points_of(font, glyphs[0].rect);
    PROBE({AT_POINT(h.stem), GREEN, 8}, {AT_POINT(h.gap), BLUE});
    // A change of text keeps the material and its fields.
    cog_legacy_node_set_text(node, font, "HH", &size_32);
    CHECK(settle_text(2));
    CHECK_EQ_UINT(custom.id, cog_legacy_node_get_material(node).id);
    CHECK_EQ_UINT(2, cog_gfx_font_layout_text(font, "HH", &size_32, glyphs, 2));
    h_points first = h_points_of(font, glyphs[0].rect), second = h_points_of(font, glyphs[1].rect);
    PROBE({AT_POINT(first.stem), GREEN, 8}, {AT_POINT(second.stem), GREEN, 8}, {AT_POINT(second.gap), BLUE});
}

BODY(drawing_custom)

TEST_CHILD(draws_custom) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_drawing_custom);
}

TEST(a_custom_text_material_is_kept_through_set_text_and_its_fields_after_cogtext_draw_and_survive_a_change_of_text) {
    struct test_child child;
    SPAWN(draws_custom, &child);
    check_child(&child);
}
