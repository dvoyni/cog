// Text nodes (api.md, scene and Fonts; architecture.md, Scene, Text, and Graphics, Fonts): the text material kept per
// font, font 0 and a stale font, in this process; then, in a child stepping an offscreen cog_test_run, "Hello" drawn
// under a pixel-perfect camera: white inside the stem of its H, the clear colour outside its block, and its ink
// spanning its measured width centred on the node.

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

#include <string.h>

static const unsigned char jetbrains_mono[] = {
#embed "../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};

static const cog_gfx_text_style size_32 = {.size = 32};

// ---- the text material, font 0 and a stale font, with no device

TEST(two_text_nodes_of_one_font_have_the_same_material_and_a_node_of_another_font_another) {
    cog_scene world = cog_scene_create();
    cog_gfx_font font = cog_gfx_font_get("cog:fonts/default");
    cog_gfx_font other = cog_gfx_font_create(cog_new_resource_id(), COG_BYTES(jetbrains_mono), nullptr);
    cog_node first = cog_node_create(world, (cog_node){}), second = cog_node_create(world, (cog_node){}),
             third = cog_node_create(world, (cog_node){});
    cog_node_set_text(first, font, "Hello", &size_32);
    cog_node_set_text(second, font, "world", &size_32);
    cog_node_set_text(third, other, "Hello", &size_32);
    CHECK(cog_node_get_material(first).id != 0);
    CHECK_EQ_UINT(cog_node_get_material(first).id, cog_node_get_material(second).id);
    CHECK(cog_node_get_material(third).id != 0);
    CHECK(cog_node_get_material(third).id != cog_node_get_material(first).id);
    CHECK(cog_node_get_mesh(first).id != 0);
    CHECK(cog_node_get_mesh(first).id != cog_node_get_mesh(second).id);
    cog_gfx_font_destroy(other);
    cog_scene_destroy(world);
}

TEST(set_text_ignores_font_0_silently_and_with_a_stale_font_logs_it_and_changes_nothing) {
    EXPECT_ERROR("is stale");
    cog_scene world = cog_scene_create();
    cog_node node = cog_node_create(world, (cog_node){});
    cog_node_set_text(node, (cog_gfx_font){}, "Hello", &size_32);
    CHECK_EQ_UINT(0, cog_node_get_mesh(node).id);
    CHECK_EQ_UINT(0, cog_node_get_material(node).id);
    cog_node_set_text(node, cog_gfx_font_get("cog:fonts/default"), "Hello", &size_32);
    cog_mesh mesh = cog_node_get_mesh(node);
    cog_material material = cog_node_get_material(node);
    CHECK(mesh.id && material.id);
    cog_gfx_font stale = cog_gfx_font_create(cog_new_resource_id(), COG_BYTES(jetbrains_mono), nullptr);
    cog_gfx_font_destroy(stale);
    cog_node_set_text(node, stale, "world", &size_32);
    CHECK(strstr(cog_get_last_error(), "cog_node_set_text: ") && strstr(cog_get_last_error(), "is stale"));
    CHECK_EQ_UINT(mesh.id, cog_node_get_mesh(node).id);
    CHECK_EQ_UINT(material.id, cog_node_get_material(node).id);
    cog_scene_destroy(world);
}

#if TARGET_OS_OSX

// ---- "Hello" drawn

// The default font is rasterized at 32 pixels to the em, so at size 32 the coverage of glyph, padded as its SDF is,
// lies pixel for pixel on its rect. The world position of the middle of the first run of pixels at least half covered
// on the row a quarter of the way down its box: for an H, the middle of its left stem, above its crossbar.
static cog_vec2 first_stroke(cog_gfx_font font, uint32_t codepoint, cog_rect rect) {
    cog_gfx_font_face how = cog_gfx_font_get_face(font);
    cog_gfx_glyph_raster raster = cog_gfx_face_coverage(how.face, cog_gfx_face_glyph_index(how.face, codepoint),
                                                        how.raster_size, cog_gfx_sdf_padding(how.spread));
    int32_t row = raster.size.h / 4, first = 0;
    const uint8_t *line = raster.pixels + (size_t)row * (size_t)raster.size.w;
    while (first < raster.size.w && line[first] < 128) first++;
    int32_t last = first;
    while (last + 1 < raster.size.w && line[last + 1] >= 128) last++;
    cog_free(raster.pixels);
    return (cog_vec2){rect.x + (float)(first + last + 1) / 2, rect.y + rect.h - (float)row - 0.5f};
}

static void drawing_hello(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = cog_gfx_font_get("cog:fonts/default");
    cog_node_set_text(cog_node_create(scene, (cog_node){}), font, "Hello", &size_32);
    // Settled once every glyph and the text shader are ready.
    cog_gfx_text_glyph glyphs[5];
    CHECK_EQ_UINT(5, cog_gfx_font_layout_text(font, "Hello", &size_32, glyphs, 5));
    for (int i = 0; i < 5; i++)
        while (state_of(glyphs[i].sprite.id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    CHECK(settle_shader(cog_gfx_shader_get("cog:shaders/text")));
    CHECK_EQ_FLOAT(32, cog_gfx_font_get_face(font).raster_size, 0);

    cog_vec2 stem = first_stroke(font, 'H', glyphs[0].rect), measured = cog_gfx_font_measure_text(font, "Hello", &size_32);
    PROBE({AT(stem.x, stem.y), WHITE, 8}, {AT(0, measured.y / 2 + 4), BLUE}, {AT(0, -measured.y / 2 - 4), BLUE});

    // The ink's columns, over the whole target.
    CHECK(probe_step_until_read(__FILE__, __LINE__));
    cog_bytes data = cog_gfx_readback_get_data(probe.readback);
    CHECK_EQ_UINT((size_t)target_width * target_height * 4, data.size);
    static const uint8_t blue[4] = BLUE;
    int32_t left = target_width, right = -1;
    for (int32_t y = 0; y < target_height; y++)
        for (int32_t x = 0; x < target_width; x++)
            if (memcmp((const uint8_t *)data.ptr + ((size_t)y * target_width + (size_t)x) * 4, blue, 4) != 0) {
                if (x < left) left = x;
                if (x > right) right = x;
            }
    cog_gfx_readback_close(probe.readback);
    probe = (typeof(probe)){};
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

#endif
