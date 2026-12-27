// Fonts: the distance transform of a known edge, the SDF of "O" from "cog:fonts/default" against its coverage, the
// default font's metrics against its own tables, files that are not fonts, creates refused with why, a destroyed
// font, the default font registered before and after gfx, and not at all, stb_truetype allocating through a core wrapped
// first, and a glyph asked for from the update, rasterized by a
// background job item into the font's R8 atlas (api.md, Fonts; architecture.md, Graphics, Fonts). Engine tests run in a
// child each.

#include "core/builtin/core.h"
#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"
#include "allocations.h"
#include "gfx/images.h"
#include "gfx/resources.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static const unsigned char jetbrains_mono[] = {
#embed "../../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};

static const char default_id[] = "cog:fonts/default";

// ---- the distance transform, with no adapter

TEST(the_sdf_of_a_straight_edge_gives_each_pixel_its_distance_to_it_to_the_spread_and_clamps_beyond) {
    // A raster twice the SDF's size, inside left of its 10th column, so the edge lies 5 SDF pixels from the left.
    constexpr int32_t w = 12, h = 2;
    constexpr float spread = 4;
    uint8_t coverage[2 * w * 2 * h], sdf[w * h];
    for (int32_t y = 0; y < 2 * h; y++)
        for (int32_t x = 0; x < 2 * w; x++) coverage[y * 2 * w + x] = x < 10 ? 255 : 0;
    cog_gfx_sdf_from_coverage(coverage, (cog_size){w, h}, spread, sdf);
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            // From the pixel's centre, positive outside.
            float distance = (float)x + 0.5f - 5;
            float value = 128 - distance * 128 / spread;
            int expected = value <= 0 ? 0 : value >= 255 ? 255 : (int)(value + 0.5f);
            CHECK_EQ_INT(expected, sdf[y * w + x]);
        }
    }
}

TEST(a_raster_with_nothing_inside_gives_an_sdf_all_outside) {
    uint8_t coverage[4 * 4] = {}, sdf[2 * 2];
    cog_gfx_sdf_from_coverage(coverage, (cog_size){2, 2}, 4, sdf);
    for (int i = 0; i < 4; i++) CHECK_EQ_INT(0, sdf[i]);
}

// ---- the vendored libraries allocating through core, with no adapter

// stb_truetype's outlines and edges, beside the coverage's pixels, which cog allocates itself.
TEST_CHILD(rasterizes_through_a_counting_core) {
    test_compose_counting_core();
    char why[128];
    cog_gfx_face *face = cog_gfx_face_open((cog_bytes){jetbrains_mono, sizeof jetbrains_mono}, why, sizeof why);
    CHECK(face);
    int64_t opened = test_allocations.allocs;
    cog_gfx_glyph_raster raster = cog_gfx_face_coverage(face, cog_gfx_face_glyph_index(face, 'O'), 64, 1);
    CHECK(raster.pixels);
    CHECK(test_allocations.allocs - opened > 1);
    core_api->free(raster.pixels);
    cog_gfx_face_close(face);
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST(a_core_wrapped_first_sees_stb_truetype_allocate_and_free_through_it) {
    struct test_child child;
    SPAWN(rasterizes_through_a_counting_core, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- "cog:fonts/default", with no adapter

TEST(the_default_font_is_there_with_nothing_loaded_ready_with_its_raster_size_and_cannot_be_destroyed) {
    EXPECT_ERROR("gfx_api->font_destroy: \"cog:fonts/default\"");
    cog_gfx_font font = gfx_api->font_get(default_id);
    CHECK(font.id != 0);
    CHECK_EQ_UINT(core_api->resource_id(default_id).id, font.id);
    CHECK_EQ_UINT(font.id, gfx_api->font_get(default_id).id);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->font_get_state(font));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(default_id));
    CHECK(gfx_api->font_get_atlas(font).id != 0);
    cog_gfx_font_face face = cog_gfx_font_get_face(font);
    CHECK(face.face != nullptr);
    CHECK_EQ_FLOAT(32, face.raster_size, 0);
    CHECK_EQ_FLOAT(4, face.spread, 0);
    gfx_api->font_destroy(font);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->font_get_state(font));
}

// Where along row, of width pixels, values cross the edge between x and x + 1, by linear interpolation.
static float crossing(const uint8_t *row, int32_t x) {
    return (float)x + (float)(cog_gfx_sdf_edge - row[x]) / (float)(row[x + 1] - row[x]);
}

// Whether row's values at x and x + 1 lie on two sides of the edge.
static bool crosses(const uint8_t *row, int32_t x) {
    return (row[x] < cog_gfx_sdf_edge) != (row[x + 1] < cog_gfx_sdf_edge);
}

TEST(the_sdf_of_O_is_above_the_edge_on_its_ring_below_it_inside_and_out_and_on_it_where_coverage_crosses_half) {
    cog_gfx_font_face font = cog_gfx_font_get_face(gfx_api->font_get(default_id));
    uint32_t o = cog_gfx_face_glyph_index(font.face, 'O');
    CHECK(o != 0);
    cog_gfx_glyph_raster sdf = cog_gfx_face_sdf(font.face, o, font.raster_size, font.spread);
    cog_gfx_glyph_raster coverage =
        cog_gfx_face_coverage(font.face, o, font.raster_size, cog_gfx_sdf_padding(font.spread));
    CHECK(sdf.pixels != nullptr && coverage.pixels != nullptr);
    CHECK_EQ_INT(coverage.size.w, sdf.size.w);
    CHECK_EQ_INT(coverage.size.h, sdf.size.h);
    CHECK_EQ_INT(coverage.x, sdf.x);
    CHECK_EQ_INT(coverage.y, sdf.y);
    // The box sits above the baseline, the pen at its left, and reaches the spread beyond the outline.
    CHECK(sdf.y < -20 && sdf.x <= 0);
    int32_t w = sdf.size.w, h = sdf.size.h;
    const uint8_t *row = sdf.pixels + (h / 2) * w, *covered = coverage.pixels + (h / 2) * w;
    CHECK(row[w / 2] < cog_gfx_sdf_edge);
    CHECK(row[0] < cog_gfx_sdf_edge && row[w - 1] < cog_gfx_sdf_edge);
    for (int32_t y = 0; y < h; y++) {
        CHECK(sdf.pixels[y * w] < cog_gfx_sdf_edge && sdf.pixels[y * w + w - 1] < cog_gfx_sdf_edge);
        if (y == 0 || y == h - 1)
            for (int32_t x = 0; x < w; x++) CHECK(sdf.pixels[y * w + x] < cog_gfx_sdf_edge);
    }
    // Across the middle row: outside, the ring, the centre, the ring, outside. Where the coverage crosses half, the SDF
    // crosses the edge within half a pixel of it.
    uint32_t crossings = 0, ring = 0;
    for (int32_t x = 0; x + 1 < w; x++) {
        ring += row[x] > cog_gfx_sdf_edge;
        if (!crosses(covered, x)) continue;
        crossings++;
        float at = crossing(covered, x);
        bool near = false;
        for (int32_t s = x - 1; s <= x + 1; s++)
            if (s >= 0 && s + 1 < w && crosses(row, s)) near |= __builtin_fabsf(crossing(row, s) - at) <= 0.5f;
        CHECK(near);
    }
    CHECK_EQ_UINT(4, crossings);
    CHECK(ring >= 2);
    core_api->free(sdf.pixels);
    core_api->free(coverage.pixels);
}

TEST(a_space_draws_nothing_and_gives_no_raster_and_no_sprite) {
    cog_gfx_font font = gfx_api->font_get(default_id);
    cog_gfx_font_face face = cog_gfx_font_get_face(font);
    uint32_t space = cog_gfx_face_glyph_index(face.face, ' ');
    CHECK(space != 0);
    cog_gfx_glyph_raster box = cog_gfx_face_box(face.face, space, face.raster_size, 4);
    CHECK(box.size.w == 0 && box.size.h == 0 && box.pixels == nullptr);
    cog_gfx_glyph_raster raster = cog_gfx_face_sdf(face.face, space, face.raster_size, face.spread);
    CHECK(raster.pixels == nullptr && raster.size.w == 0 && raster.size.h == 0);
    CHECK_EQ_UINT(0, cog_gfx_font_glyph(font, space).id);
    CHECK_EQ_UINT(0, cog_gfx_font_glyph(font, cog_gfx_face_glyph_count(face.face)).id);
    CHECK_EQ_UINT(0, cog_gfx_face_glyph_index(face.face, 0x4E00));
}

// Where the table tag starts in a font file holding one font.
static const unsigned char *table(const unsigned char *file, const char *tag) {
    for (uint32_t i = 0; i < cog_gfx_be16(file + 4); i++) {
        const unsigned char *record = file + 12 + 16 * i;
        if (memcmp(record, tag, 4) == 0) return file + cog_gfx_be32(record + 8);
    }
    return nullptr;
}

TEST(the_default_fonts_metrics_are_jetbrains_monos_ascent_descent_and_line_height_from_its_hhea_table_in_ems) {
    const unsigned char *head = table(jetbrains_mono, "head"), *hhea = table(jetbrains_mono, "hhea");
    CHECK(head && hhea);
    float em = (float)cog_gfx_be16(head + 18);
    float ascent = (float)(int16_t)cog_gfx_be16(hhea + 4), descent = (float)(int16_t)cog_gfx_be16(hhea + 6);
    float gap = (float)(int16_t)cog_gfx_be16(hhea + 8);
    cog_gfx_font_metrics metrics = gfx_api->font_get_metrics(gfx_api->font_get(default_id));
    CHECK_EQ_FLOAT(ascent / em, metrics.ascent, 1e-6);
    CHECK_EQ_FLOAT(-descent / em, metrics.descent, 1e-6);
    CHECK_EQ_FLOAT((ascent - descent + gap) / em, metrics.line_height, 1e-6);
    // JetBrains Mono 2.304's own: 1020 and -300 units of 1000, with no gap.
    CHECK_EQ_FLOAT(1.02, metrics.ascent, 1e-6);
    CHECK_EQ_FLOAT(0.3, metrics.descent, 1e-6);
    CHECK_EQ_FLOAT(1.32, metrics.line_height, 1e-6);
}

// ---- files that are not fonts, creates refused, and a destroyed font

static void check_not_a_font(cog_bytes file) {
    cog_gfx_font font = gfx_api->font_create(core_api->new_resource_id(), file, nullptr);
    CHECK(font.id != 0);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->font_get_state(font));
    CHECK_EQ_UINT(0, gfx_api->font_get_atlas(font).id);
    CHECK(cog_gfx_font_get_face(font).face == nullptr);
    cog_gfx_font_metrics metrics = gfx_api->font_get_metrics(font);
    CHECK(metrics.ascent == 0 && metrics.line_height == 0);
    CHECK_EQ_UINT(0, cog_gfx_font_glyph(font, 1).id);
    gfx_api->font_destroy(font);
}

TEST(bytes_that_are_not_a_font_and_a_font_cut_short_read_failed_with_the_reason_logged) {
    // An unmanaged font's failure is logged as "font <handle>: <reason>".
    EXPECT_ERROR(": not a TrueType or OpenType font");
    EXPECT_ERROR(": its table directory runs past its end");
    static const char text[] = "these bytes are no font at all";
    check_not_a_font(COG_BYTES(text));
    check_not_a_font((cog_bytes){jetbrains_mono, 100});
}

static void check_font_refused(cog_bytes file, const cog_gfx_font_desc *desc, const char *error) {
    CHECK_EQ_UINT(0, gfx_api->font_create(core_api->new_resource_id(), file, desc).id);
    CHECK_EQ_STR(error, core_api->get_last_error());
}

TEST(an_empty_file_or_a_desc_out_of_range_returns_0_and_sets_the_last_error) {
    EXPECT_ERROR("gfx_api->font_create: file is empty");
    EXPECT_ERROR("gfx_api->font_create: rendering is no cog_gfx_font_rendering");
    EXPECT_ERROR("gfx_api->font_create: raster_size is not from 0 to 8192");
    EXPECT_ERROR("gfx_api->font_create: max_outline is not from 0 to 1");
    cog_bytes font = COG_BYTES(jetbrains_mono);
    check_font_refused((cog_bytes){}, nullptr, "gfx_api->font_create: file is empty");
    check_font_refused((cog_bytes){jetbrains_mono, 0}, nullptr, "gfx_api->font_create: file is empty");
    check_font_refused(font, &(cog_gfx_font_desc){.rendering = (cog_gfx_font_rendering)3},
                       "gfx_api->font_create: rendering is no cog_gfx_font_rendering");
    check_font_refused(font, &(cog_gfx_font_desc){.raster_size = -1},
                       "gfx_api->font_create: raster_size is not from 0 to 8192");
    check_font_refused(font, &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_PIXEL, .raster_size = -16},
                       "gfx_api->font_create: raster_size is not from 0 to 8192");
    check_font_refused(font, &(cog_gfx_font_desc){.max_outline = -0.5f},
                       "gfx_api->font_create: max_outline is not from 0 to 1");
    CHECK_EQ_UINT(0, gfx_api->font_create((cog_resource){}, font, nullptr).id);
}

TEST(a_font_takes_its_raster_size_and_spread_from_its_desc_and_48_and_an_eighth_em_by_default) {
    cog_gfx_font plain = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(jetbrains_mono), nullptr);
    cog_gfx_font wide = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(jetbrains_mono),
                                             &(cog_gfx_font_desc){.raster_size = 64, .max_outline = 0.25f});
    cog_gfx_font_face face = cog_gfx_font_get_face(plain);
    CHECK_EQ_FLOAT(48, face.raster_size, 0);
    CHECK_EQ_FLOAT(6, face.spread, 0);
    face = cog_gfx_font_get_face(wide);
    CHECK_EQ_FLOAT(64, face.raster_size, 0);
    CHECK_EQ_FLOAT(16, face.spread, 0);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->font_get_state(plain));
    gfx_api->font_destroy(plain);
    gfx_api->font_destroy(wide);
}

TEST(a_destroyed_font_reads_failed_and_its_atlas_is_stale) {
    EXPECT_ERROR("gfx_api->font_get_state: resource 0x");
    EXPECT_ERROR("gfx_api->atlas_get_texture: resource 0x");
    cog_gfx_font font = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(jetbrains_mono), nullptr);
    cog_gfx_atlas atlas = gfx_api->font_get_atlas(font);
    CHECK(atlas.id != 0);
    CHECK(gfx_api->atlas_get_texture(atlas).id != 0);
    gfx_api->font_destroy(font);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->font_get_state(font));
    CHECK_EQ_UINT(0, gfx_api->atlas_get_texture(atlas).id);
    char stale[96];
    snprintf(stale, sizeof stale, "gfx_api->atlas_get_texture: resource 0x%016llx is stale",
             (unsigned long long)atlas.id);
    CHECK_EQ_STR(stale, core_api->get_last_error());
}

TEST(a_glyph_asked_for_is_placed_at_once_reading_pending_and_goes_stale_with_its_destroyed_font) {
    EXPECT_ERROR("gfx_api->sprite_get_info: resource 0x");
    cog_gfx_font font = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(jetbrains_mono), nullptr);
    cog_gfx_font_face face = cog_gfx_font_get_face(font);
    cog_gfx_sprite sprite = cog_gfx_font_glyph(font, cog_gfx_face_glyph_index(face.face, 'C'));
    CHECK(sprite.id != 0);
    // With no device, its upload waits.
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(sprite.id, &cog_gfx_sprite_resource));
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    CHECK_EQ_UINT(gfx_api->font_get_atlas(font).id, info.atlas.id);
    CHECK(info.size.w > 0 && info.uv.w > 0);
    gfx_api->font_destroy(font);
    info = gfx_api->sprite_get_info(sprite);
    CHECK(info.atlas.id == 0 && info.size.w == 0);
}

// A loader asking for a glyph, whose sprite is the font's part, not a resource of the loader's id.
static _Atomic uint64_t glyph_from_loader;

static void ask_from_a_loader(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    cog_gfx_font font = gfx_api->font_get(default_id);
    glyph_from_loader = cog_gfx_font_glyph(font, cog_gfx_face_glyph_index(cog_gfx_font_get_face(font).face, 'B')).id;
    core_api->data_create(res, (cog_bytes){"B", 1});
}

TEST(a_glyph_asked_for_from_a_loader_is_its_fonts_and_not_refused_as_the_loaders) {
    static const char id[] = "gen/glyph";
    core_api->loader_register(id, 0, ask_from_a_loader, nullptr);
    const char *ids[] = {id};
    core_api->resources_load(ids, 1);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING) cog_job_run_background(nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
    CHECK(glyph_from_loader != 0);
    core_api->resources_unload(ids, 1);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(glyph_from_loader, &cog_gfx_sprite_resource));
    core_api->loader_register(id, 0, nullptr, nullptr);
}

TEST(every_font_call_ignores_handle_0_silently) {
    cog_gfx_font none = {};
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->font_get_state(none));
    CHECK_EQ_UINT(0, gfx_api->font_get_atlas(none).id);
    CHECK(gfx_api->font_get_metrics(none).line_height == 0);
    CHECK(cog_gfx_font_get_face(none).face == nullptr);
    CHECK_EQ_UINT(0, cog_gfx_font_glyph(none, 1).id);
    gfx_api->font_destroy(none);
}

// ---- a glyph asked for from the update, rasterized in the background and uploaded

static struct {
    cog_gfx_font font;
    uint32_t glyph;
    uint32_t asks; // how many updates are still to ask for it
    cog_gfx_sprite sprite;
    bool changed; // an ask gave a sprite other than the first's
} asking;

static void ask_for_the_glyph(void *) {
    if (!asking.asks) return;
    asking.asks--;
    cog_gfx_sprite sprite = cog_gfx_font_glyph(asking.font, asking.glyph);
    if (asking.sprite.id && sprite.id != asking.sprite.id) asking.changed = true;
    asking.sprite = sprite;
}

static void check_a_glyph_from_the_update(void) {
    asking.font = gfx_api->font_get(default_id);
    cog_gfx_font_face face = cog_gfx_font_get_face(asking.font);
    asking.glyph = cog_gfx_face_glyph_index(face.face, 'A');
    CHECK(asking.glyph != 0);
    CHECK_EQ_UINT(0, __atomic_load_n(&cog_gfx_glyphs_rasterized, __ATOMIC_ACQUIRE));
    asking.asks = 1;
    platform_api->on_update(ask_for_the_glyph, nullptr);
    CHECK(platform_api->test_step());
    CHECK(asking.sprite.id != 0);
    // Placed at once, as large as its SDF, in the font's atlas.
    cog_gfx_atlas atlas = gfx_api->font_get_atlas(asking.font);
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(asking.sprite);
    CHECK_EQ_UINT(atlas.id, info.atlas.id);
    cog_gfx_glyph_raster raster = cog_gfx_face_sdf(face.face, asking.glyph, face.raster_size, face.spread);
    CHECK_EQ_INT(raster.size.w, info.size.w);
    CHECK_EQ_INT(raster.size.h, info.size.h);
    CHECK(info.uv.w > 0);
    while (state_of(asking.sprite.id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(asking.sprite.id, &cog_gfx_sprite_resource));
    CHECK_EQ_UINT(1, __atomic_load_n(&cog_gfx_glyphs_rasterized, __ATOMIC_ACQUIRE));
    // Its pivot is the pen on the baseline: from the centre, in sprite sizes, +Y up.
    CHECK_EQ_FLOAT(-(raster.x + raster.size.w / 2.0) / raster.size.w, info.desc.pivot.x, 1e-6);
    CHECK_EQ_FLOAT((raster.y + raster.size.h / 2.0) / raster.size.h, info.desc.pivot.y, 1e-6);
    core_api->free(raster.pixels);
    // Asked again, it is the same sprite, and nothing is rasterized.
    asking.asks = 3;
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, asking.asks);
    CHECK(!asking.changed);
    CHECK_EQ_UINT(1, __atomic_load_n(&cog_gfx_glyphs_rasterized, __ATOMIC_ACQUIRE));
    // The atlas is R8, with one mip level.
    cog_gfx_texture texture = gfx_api->atlas_get_texture(atlas);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(texture));
    const cog_gfx_object *page = core_api->resource_object(texture.id, &cog_gfx_texture_resource, "test", nullptr, nullptr);
    CHECK(page != nullptr);
    CHECK_EQ_INT(COG_GFX_FORMAT_R8, page->texture.format);
    CHECK_EQ_UINT(1, wgpuTextureGetMipLevelCount(page->gpu));
    platform_api->on_update(nullptr, nullptr);
}

static int body_a_glyph_from_the_update(void *) {
    check_a_glyph_from_the_update();
    return 0;
}

TEST_CHILD(asks_for_a_glyph_from_the_update) {
    test_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_a_glyph_from_the_update, nullptr));
}

TEST(a_glyph_asked_for_in_the_update_is_rasterized_in_the_background_uploaded_and_asked_again_is_the_same) {
    struct test_child child;
    SPAWN(asks_for_a_glyph_from_the_update, &child);
    check_child(&child);
}


// ---- the default font registered or not, over headless gfx

static cog_resource_state settle_text_in(cog_gfx_font font) {
    cog_gfx_text text =
        gfx_api->text_create(core_api->new_resource_id(), font, "Hi", &(cog_gfx_text_style){.size = 1});
    while (gfx_api->text_get_state(text) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) break;
    return gfx_api->text_get_state(text);
}

static void register_headless_gfx(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    test_get_apis();
}

static void making_text_in_the_default_font(void) {
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_text_in(gfx_api->font_get(default_id)));
}

static int body_making_text_in_the_default_font(void *) {
    making_text_in_the_default_font();
    return 0;
}

TEST_CHILD(registers_the_default_font_first) {
    cog_gfx_default_font_register();
    register_headless_gfx();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_making_text_in_the_default_font, nullptr));
}

TEST(the_default_font_registered_before_every_plugin_makes_text) {
    struct test_child child;
    SPAWN(registers_the_default_font_first, &child);
    check_child(&child);
}

static void making_text_in_another_font(void) {
    cog_gfx_font own = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(jetbrains_mono), nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_text_in(own));
    fputs("asking\n", stderr);
    for (int i = 0; i < 2; i++)
        CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->font_get_state(gfx_api->font_get(default_id)));
}

static int body_making_text_in_another_font(void *) {
    making_text_in_another_font();
    return 0;
}

TEST_CHILD(registers_no_default_font) {
    register_headless_gfx();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_making_text_in_another_font, nullptr));
}

TEST(the_default_font_not_registered_fails_logged_once_with_the_call_only_where_it_is_asked_for) {
    struct test_child child;
    SPAWN(registers_no_default_font, &child);
    CHECK_EQ_STR("asking\n"
                 "ERROR: \"cog:fonts/default\": font: it is not registered: call cog_gfx_default_font_register\n",
                 after_version(&child));
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(registers_the_default_font_late) {
    register_headless_gfx();
    cog_gfx_font font = gfx_api->font_get(default_id);
    cog_gfx_default_font_register();
    CHECK_EQ_STR("cog_gfx_default_font_register: \"cog:fonts/default\" was asked for before, and failed",
                 core_api->get_last_error());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->font_get_state(font));
}

TEST(the_default_font_registered_once_it_was_asked_for_is_refused_and_stays_failed) {
    struct test_child child;
    SPAWN(registers_the_default_font_late, &child);
    CHECK_EQ_INT(0, child.exit_code);
}
