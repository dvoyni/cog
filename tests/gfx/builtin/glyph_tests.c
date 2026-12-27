// Glyphs in every rendering, fallbacks and preloading (api.md, Fonts; architecture.md, Graphics, Fonts): bitmap
// glyphs against stb_truetype's own coverage, a pixel font's hard edges and whole design pixels, fallbacks chained
// into the atlas of the font in use and refused where they would close a cycle, a no-break space from a font with a
// space alone, and glyphs preloaded; through gfx.h's cog_gfx_font_place_char, the per-character step of layout, and
// through gfx_api->font_layout_text. The test fonts are vendor/test_fonts/'s. Engine tests run in a child each.

#include "core/builtin/core.h"
#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/resources.h"
#include "run.h"
#include "test.h"

#include <math.h>

// A copy of stb_truetype of the test's own, to check cog's rasters against.
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "../../../vendor/stb/stb_truetype.h"

static const unsigned char jetbrains_mono[] = {
#embed "../../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};
static const unsigned char proggy_clean[] = {
#embed "../../../vendor/test_fonts/ProggyClean.ttf"
};
static const unsigned char lato[] = {
#embed "../../../vendor/test_fonts/Lato-Subset.ttf"
};
static const unsigned char noto_sans_sc[] = {
#embed "../../../vendor/test_fonts/NotoSansSC-Subset.otf"
};
static const unsigned char noto_sans_symbols[] = {
#embed "../../../vendor/test_fonts/NotoSansSymbols2-Subset.ttf"
};

// The characters the test fonts hold: 日 and 本 only in the CJK one, ♞ only in the symbol one, and ก in none.
constexpr uint32_t ri = 0x65E5, ben = 0x672C, knight = 0x265E, ko_kai = 0x0E01;

// How atlas's sprites are sampled, read as a renderer reads it: cog_gfx_atlas_filter over the object core gives for
// gfx's atlas type.
static cog_gfx_filter atlas_filter(cog_gfx_atlas atlas) {
    const cog_resource_type *type = gfx_api->resource_type(COG_GFX_RESOURCE_ATLAS);
    return cog_gfx_atlas_filter(core_api->resource_object(atlas.id, type, "atlas_filter", nullptr, nullptr));
}

static cog_gfx_font font_of(const unsigned char *file, size_t size, cog_gfx_font_rendering rendering,
                            float raster_size) {
    cog_gfx_font font = gfx_api->font_create(core_api->new_resource_id(), (cog_bytes){file, size},
                                             &(cog_gfx_font_desc){.rendering = rendering, .raster_size = raster_size});
    test_check(gfx_api->font_get_state(font) == COG_RESOURCE_READY, __FILE__, __LINE__, "the font is READY");
    return font;
}

#define FONT(file, rendering, raster_size) font_of(file, sizeof file, rendering, raster_size)

// codepoint placed at pen by font in a run of run, a test's call: all 0 where font cannot be held.
static cog_gfx_font_char place_in(cog_gfx_font font, cog_gfx_font run, uint32_t codepoint, cog_vec2 pen) {
    cog_gfx_font_object *held = cog_gfx_font_hold(font, "test");
    if (!held) return (cog_gfx_font_char){};
    cog_gfx_font_char placed = cog_gfx_font_place_char(held, run, codepoint, pen, "test");
    cog_gfx_font_drop(held);
    return placed;
}

// codepoint placed at pen by font, a test's call.
static cog_gfx_font_char place(cog_gfx_font font, uint32_t codepoint, cog_vec2 pen) {
    return place_in(font, (cog_gfx_font){}, codepoint, pen);
}

// ---- renderings, with no adapter

TEST(bitmap_and_pixel_fonts_rasterize_at_16_pixels_per_em_by_default_and_sdf_ones_at_48) {
    cog_gfx_font bitmap = FONT(jetbrains_mono, COG_GFX_FONT_BITMAP, 0);
    cog_gfx_font pixel = FONT(proggy_clean, COG_GFX_FONT_PIXEL, 0);
    cog_gfx_font sdf = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 0);
    cog_gfx_font_face face = cog_gfx_font_get_face(bitmap);
    CHECK_EQ_INT(COG_GFX_FONT_BITMAP, face.rendering);
    CHECK_EQ_FLOAT(16, face.raster_size, 0);
    CHECK_EQ_FLOAT(0, face.spread, 0);
    face = cog_gfx_font_get_face(pixel);
    CHECK_EQ_INT(COG_GFX_FONT_PIXEL, face.rendering);
    CHECK_EQ_FLOAT(16, face.raster_size, 0);
    face = cog_gfx_font_get_face(sdf);
    CHECK_EQ_INT(COG_GFX_FONT_SDF, face.rendering);
    CHECK_EQ_FLOAT(48, face.raster_size, 0);
    // The atlases: a pixel font's sampled NEAREST, the others' LINEAR.
    CHECK_EQ_INT(COG_GFX_FILTER_NEAREST, atlas_filter(gfx_api->font_get_atlas(pixel)));
    CHECK_EQ_INT(COG_GFX_FILTER_LINEAR, atlas_filter(gfx_api->font_get_atlas(bitmap)));
    CHECK_EQ_INT(COG_GFX_FILTER_LINEAR, atlas_filter(gfx_api->font_get_atlas(sdf)));
    gfx_api->font_destroy(bitmap);
    gfx_api->font_destroy(pixel);
    gfx_api->font_destroy(sdf);
}

// Checks how's raster of each of text's characters against stb_truetype's own coverage at its raster size, the same
// bytes in the same box, thresholded at half where threshold.
static void check_coverage(const unsigned char *file, cog_gfx_font_face how, const char *text, bool threshold) {
    stbtt_fontinfo info;
    CHECK(stbtt_InitFont(&info, file, 0));
    float scale = stbtt_ScaleForMappingEmToPixels(&info, how.raster_size);
    for (const char *c = text; *c; c++) {
        uint32_t glyph = cog_gfx_face_glyph_index(how.face, (unsigned char)*c);
        CHECK_EQ_INT(stbtt_FindGlyphIndex(&info, *c), (int)glyph);
        int w, h, x, y;
        unsigned char *expected = stbtt_GetGlyphBitmap(&info, scale, scale, (int)glyph, &w, &h, &x, &y);
        cog_gfx_glyph_raster raster = cog_gfx_font_face_raster(how, glyph);
        cog_gfx_glyph_raster box = cog_gfx_font_face_box(how, glyph);
        CHECK_EQ_INT(w, raster.size.w);
        CHECK_EQ_INT(h, raster.size.h);
        CHECK_EQ_INT(x, raster.x);
        CHECK_EQ_INT(y, raster.y);
        CHECK(box.size.w == w && box.size.h == h && box.x == x && box.y == y && !box.pixels);
        bool same = raster.pixels != nullptr;
        for (int i = 0; same && i < w * h; i++)
            same = raster.pixels[i] == (threshold ? expected[i] >= 128 ? 255 : 0 : expected[i]);
        CHECK(same);
        core_api->free(raster.pixels);
        stbtt_FreeBitmap(expected, nullptr);
    }
}

TEST(a_bitmap_glyph_is_stb_truetypes_coverage_at_its_raster_size_unpadded) {
    for (float size = 16; size <= 40; size += 24) {
        cog_gfx_font font = FONT(jetbrains_mono, COG_GFX_FONT_BITMAP, size == 16 ? 0 : size);
        cog_gfx_font_face how = cog_gfx_font_get_face(font);
        check_coverage(jetbrains_mono, how, "Ag@&q", false);
        // Its coverage is antialiased: soft pixels where an edge crosses one.
        cog_gfx_glyph_raster o = cog_gfx_font_face_raster(how, cog_gfx_face_glyph_index(how.face, 'O'));
        uint32_t soft = 0;
        for (int32_t i = 0; i < o.size.w * o.size.h; i++) soft += o.pixels[i] != 0 && o.pixels[i] != 255;
        CHECK(soft > 0);
        core_api->free(o.pixels);
        gfx_api->font_destroy(font);
    }
}

TEST(proggyclean_as_a_pixel_font_at_16_pixels_per_em_has_no_soft_pixel_and_holds_only_0_and_255) {
    cog_gfx_font font = FONT(proggy_clean, COG_GFX_FONT_PIXEL, 16);
    cog_gfx_font_face how = cog_gfx_font_get_face(font);
    char printable[0x7F - 0x21 + 1] = {};
    for (char c = 0x21; c < 0x7F; c++) printable[c - 0x21] = c;
    // Its coverage, before any threshold, is already hard: the pen and the baseline sit on whole pixels.
    for (const char *c = printable; *c; c++) {
        uint32_t glyph = cog_gfx_face_glyph_index(how.face, (unsigned char)*c);
        cog_gfx_glyph_raster coverage = cog_gfx_face_coverage(how.face, glyph, 16, 0);
        cog_gfx_glyph_raster raster = cog_gfx_font_face_raster(how, glyph);
        CHECK(coverage.pixels != nullptr && raster.pixels != nullptr);
        bool hard = true, same = true;
        for (int32_t i = 0; i < raster.size.w * raster.size.h; i++) {
            hard &= coverage.pixels[i] == 0 || coverage.pixels[i] == 255;
            same &= raster.pixels[i] == coverage.pixels[i];
        }
        CHECK(hard && same);
        core_api->free(coverage.pixels);
        core_api->free(raster.pixels);
    }
    check_coverage(proggy_clean, how, printable, true);
    gfx_api->font_destroy(font);
}

TEST(a_pixel_font_of_soft_outlines_thresholds_their_coverage_at_half) {
    cog_gfx_font font = FONT(jetbrains_mono, COG_GFX_FONT_PIXEL, 13);
    check_coverage(jetbrains_mono, cog_gfx_font_get_face(font), "Ag@&qO", true);
    gfx_api->font_destroy(font);
}

// Whether value, in ems, lies on a whole design pixel of a font of raster_size drawn at size: a whole number of
// size / raster_size.
static bool on_design_pixel(float value, float raster_size, float size) {
    float pixels = value * size / (size / raster_size);
    return fabsf(pixels - roundf(pixels)) < 1e-4f;
}

TEST(a_pixel_fonts_pens_baselines_and_glyphs_land_on_whole_design_pixels_at_one_two_and_three_times_its_size) {
    cog_gfx_font pixel = FONT(proggy_clean, COG_GFX_FONT_PIXEL, 16);
    cog_gfx_font sdf = FONT(proggy_clean, COG_GFX_FONT_SDF, 16);
    static const char text[] = "Pixel fonts: crisp {at} whole 1x2x3!";
    // A line laid out from a pen off the design pixels, its next pen where the last character's advance takes it.
    cog_vec2 pen = {0.37f, -1.23f}, sdf_pen = pen;
    for (const char *c = text; *c; c++) {
        cog_gfx_font_char placed = place(pixel, (unsigned char)*c, pen);
        CHECK(placed.font.id == pixel.id);
        for (float times = 1; times <= 3; times++) {
            float size = 16 * times;
            CHECK(on_design_pixel(placed.pen.x, 16, size) && on_design_pixel(placed.pen.y, 16, size));
            CHECK(on_design_pixel(placed.advance, 16, size));
            CHECK(on_design_pixel(placed.rect.x, 16, size) && on_design_pixel(placed.rect.y, 16, size));
            CHECK(on_design_pixel(placed.rect.w, 16, size));
            CHECK(on_design_pixel(placed.rect.h, 16, size));
        }
        // Moved to the nearest design pixel, never further.
        CHECK(fabsf(placed.pen.x - pen.x) <= 0.5f / 16 && fabsf(placed.pen.y - pen.y) <= 0.5f / 16);
        pen = (cog_vec2){placed.pen.x + placed.advance, pen.y};
        // An SDF font of the same file keeps the pen as given.
        cog_gfx_font_char smooth = place(sdf, (unsigned char)*c, sdf_pen);
        CHECK(smooth.pen.x == sdf_pen.x && smooth.pen.y == sdf_pen.y);
        sdf_pen.x += smooth.advance;
    }
    gfx_api->font_destroy(pixel);
    gfx_api->font_destroy(sdf);
}

TEST(a_placed_character_gives_its_glyphs_sprite_advance_and_box_and_a_space_its_advance_alone) {
    cog_gfx_font font = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 0);
    cog_gfx_font_face how = cog_gfx_font_get_face(font);
    uint32_t a = cog_gfx_face_glyph_index(how.face, 'A');
    cog_gfx_font_char placed = place(font, 'A', (cog_vec2){2, -1});
    CHECK_EQ_UINT(font.id, placed.font.id);
    CHECK_EQ_UINT(a, placed.glyph);
    CHECK_EQ_UINT(cog_gfx_font_glyph(font, a).id, placed.sprite.id);
    // JetBrains Mono advances 600 units of 1000.
    CHECK_EQ_FLOAT(0.6, placed.advance, 1e-6);
    cog_gfx_glyph_raster box = cog_gfx_font_face_box(how, a);
    CHECK_EQ_FLOAT(2 + box.x / 48.0, placed.rect.x, 1e-5);
    CHECK_EQ_FLOAT(-1 - (box.y + box.size.h) / 48.0, placed.rect.y, 1e-5);
    CHECK_EQ_FLOAT(box.size.w / 48.0, placed.rect.w, 1e-5);
    CHECK_EQ_FLOAT(box.size.h / 48.0, placed.rect.h, 1e-5);
    cog_gfx_font_char space = place(font, ' ', (cog_vec2){2, -1});
    CHECK_EQ_UINT(0, space.sprite.id);
    CHECK(space.glyph != 0);
    CHECK(space.rect.x == 2 && space.rect.y == -1 && space.rect.w == 0.6f && space.rect.h == 0);
    gfx_api->font_destroy(font);
}

// ---- fallbacks, with no adapter

// A Latin font falling back to a CJK one, which falls back to a symbol one.
static struct {
    cog_gfx_font latin, cjk, symbols;
} chain;

static void make_chain(cog_gfx_font_rendering rendering) {
    chain.latin = FONT(jetbrains_mono, rendering, 0);
    chain.cjk = FONT(noto_sans_sc, COG_GFX_FONT_SDF, 64);
    chain.symbols = FONT(noto_sans_symbols, COG_GFX_FONT_BITMAP, 0);
    gfx_api->font_set_fallback(chain.latin, chain.cjk);
    gfx_api->font_set_fallback(chain.cjk, chain.symbols);
}

static void destroy_chain(void) {
    gfx_api->font_destroy(chain.latin);
    gfx_api->font_destroy(chain.cjk);
    gfx_api->font_destroy(chain.symbols);
}

// The font each character of a text mixing the three comes from.
static const struct {
    uint32_t codepoint;
    cog_gfx_font *from;
} mixed[] = {{'K', &chain.latin}, {ri, &chain.cjk}, {knight, &chain.symbols}, {'g', &chain.latin},
             {ben, &chain.cjk}, {0x2654, &chain.symbols}};

TEST(a_text_mixing_three_scripts_comes_from_the_three_fonts_of_the_chain_into_the_first_fonts_atlas) {
    make_chain(COG_GFX_FONT_SDF);
    cog_gfx_atlas atlas = gfx_api->font_get_atlas(chain.latin);
    cog_gfx_font_face latin = cog_gfx_font_get_face(chain.latin);
    float pen = 0;
    for (size_t i = 0; i < sizeof mixed / sizeof *mixed; i++) {
        cog_gfx_font_char placed = place(chain.latin, mixed[i].codepoint, (cog_vec2){pen, 0});
        CHECK_EQ_UINT(mixed[i].from->id, placed.font.id);
        cog_gfx_font_face from = cog_gfx_font_get_face(*mixed[i].from);
        CHECK_EQ_UINT(cog_gfx_face_glyph_index(from.face, mixed[i].codepoint), placed.glyph);
        CHECK(placed.glyph != 0 && placed.sprite.id != 0);
        // In the Latin font's atlas, at its raster size and in its rendering, whatever the fallback's own.
        cog_gfx_sprite_info info = gfx_api->sprite_get_info(placed.sprite);
        CHECK_EQ_UINT(atlas.id, info.atlas.id);
        cog_gfx_font_face how = latin;
        how.face = from.face;
        cog_gfx_glyph_raster box = cog_gfx_font_face_box(how, placed.glyph);
        CHECK(box.size.w == info.size.w && box.size.h == info.size.h);
        // With the fallback's metrics: Noto's ideographs advance a whole em, JetBrains Mono's letters 0.6.
        CHECK_EQ_FLOAT(cog_gfx_face_advance(from.face, placed.glyph), placed.advance, 0);
        if (mixed[i].from == &chain.cjk) CHECK_EQ_FLOAT(1, placed.advance, 0);
        if (mixed[i].from == &chain.latin) CHECK_EQ_FLOAT(0.6, placed.advance, 1e-6);
        pen += placed.advance;
        // Kept by the fallback and its glyph: asked again, the same sprite.
        CHECK_EQ_UINT(placed.sprite.id, place(chain.latin, mixed[i].codepoint, (cog_vec2){}).sprite.id);
    }
    // The CJK font's own glyph is another sprite, in its own atlas.
    cog_gfx_sprite own = place(chain.cjk, ri, (cog_vec2){}).sprite;
    CHECK(own.id != place(chain.latin, ri, (cog_vec2){}).sprite.id);
    CHECK_EQ_UINT(gfx_api->font_get_atlas(chain.cjk).id, gfx_api->sprite_get_info(own).atlas.id);
    // The middle of the chain goes on from there: the CJK font finds the knight in the symbol one, and neither has
    // Latin letters, so its own missing glyph stands in.
    CHECK_EQ_UINT(chain.symbols.id, place(chain.cjk, knight, (cog_vec2){}).font.id);
    cog_gfx_font_char k = place(chain.cjk, 'K', (cog_vec2){});
    CHECK(k.font.id == chain.cjk.id && k.glyph == 0);
    destroy_chain();
}

// The same characters as one line of UTF-8: K 日 ♞ g 本 ♔.
static const char mixed_text[] = "K\xE6\x97\xA5\xE2\x99\x9Eg\xE6\x9C\xAC\xE2\x99\x94";

TEST(a_text_mixing_three_scripts_lays_out_from_the_three_fonts_of_the_chain_every_glyph_in_the_first_fonts_atlas) {
    make_chain(COG_GFX_FONT_SDF);
    constexpr size_t count = sizeof mixed / sizeof *mixed;
    const cog_gfx_text_style style = {.size = 10};
    cog_gfx_text_glyph glyphs[count + 1];
    CHECK_EQ_UINT(count, gfx_api->font_layout_text(chain.latin, mixed_text, &style, glyphs, count + 1));
    cog_gfx_atlas atlas = gfx_api->font_get_atlas(chain.latin);
    float advances = 0;
    const char *at = mixed_text;
    for (size_t i = 0; i < count; i++) {
        CHECK_EQ_UINT(at - mixed_text, glyphs[i].byte_offset);
        CHECK_EQ_UINT(mixed[i].codepoint, cog_gfx_next_codepoint(&at));
        // Each glyph is the one its own font of the chain gives, kept by that font and its glyph.
        cog_gfx_font_char placed = place(chain.latin, mixed[i].codepoint, (cog_vec2){});
        CHECK_EQ_UINT(mixed[i].from->id, placed.font.id);
        CHECK(glyphs[i].sprite.id != 0);
        CHECK_EQ_UINT(placed.sprite.id, glyphs[i].sprite.id);
        CHECK_EQ_UINT(atlas.id, gfx_api->sprite_get_info(glyphs[i].sprite).atlas.id);
        advances += cog_gfx_face_advance(cog_gfx_font_get_face(*mixed[i].from).face, placed.glyph);
    }
    // The line is as wide as the advances of the three fonts, each its own.
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), chain.latin, mixed_text, &style);
    CHECK_EQ_FLOAT(advances * style.size, gfx_api->text_get_info(text).size.x, 1e-4);
    gfx_api->text_destroy(text);
    destroy_chain();
}

TEST(a_character_no_font_of_the_chain_has_is_the_first_fonts_own_missing_glyph) {
    make_chain(COG_GFX_FONT_PIXEL);
    cog_gfx_font_char placed = place(chain.latin, ko_kai, (cog_vec2){});
    CHECK_EQ_UINT(chain.latin.id, placed.font.id);
    CHECK_EQ_UINT(0, placed.glyph);
    // JetBrains Mono's missing glyph has an outline, drawn in the Latin font's atlas.
    CHECK(placed.sprite.id != 0);
    CHECK_EQ_UINT(cog_gfx_font_glyph(chain.latin, 0).id, placed.sprite.id);
    CHECK_EQ_UINT(gfx_api->font_get_atlas(chain.latin).id, gfx_api->sprite_get_info(placed.sprite).atlas.id);
    destroy_chain();
}

TEST(a_no_break_space_is_the_first_fonts_that_has_one_or_a_space_in_a_chain_and_in_a_run_alike) {
    constexpr uint32_t no_break_space = 0xA0;
    // The symbol font has neither, Lato a space alone, and JetBrains Mono each, a glyph of its own.
    cog_gfx_font symbol_font = FONT(noto_sans_symbols, COG_GFX_FONT_SDF, 0), lato_font = FONT(lato, COG_GFX_FONT_SDF, 0);
    cog_gfx_font mono_font = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 0);
    const cog_gfx_face *lato_face = cog_gfx_font_get_face(lato_font).face;
    const cog_gfx_face *mono_face = cog_gfx_font_get_face(mono_font).face;
    uint32_t lato_space = cog_gfx_face_glyph_index(lato_face, ' ');
    uint32_t mono_space = cog_gfx_face_glyph_index(mono_face, no_break_space);
    CHECK(mono_space != cog_gfx_face_glyph_index(mono_face, ' '));
    gfx_api->font_set_fallback(symbol_font, lato_font);
    gfx_api->font_set_fallback(lato_font, mono_font);
    const struct {
        cog_gfx_font font, run, from;
        uint32_t glyph;
    } cases[] = {
        {lato_font, {}, lato_font, lato_space},
        {symbol_font, {}, lato_font, lato_space},
        {mono_font, {}, mono_font, mono_space},
        {mono_font, lato_font, lato_font, lato_space},
        {mono_font, symbol_font, lato_font, lato_space},
        {lato_font, mono_font, mono_font, mono_space},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_gfx_font_char placed = place_in(cases[i].font, cases[i].run, no_break_space, (cog_vec2){});
        CHECK_EQ_UINT(cases[i].from.id, placed.font.id);
        CHECK_EQ_UINT(cases[i].glyph, placed.glyph);
        CHECK_EQ_UINT(0, placed.sprite.id);
    }
    gfx_api->font_destroy(symbol_font);
    gfx_api->font_destroy(lato_font);
    gfx_api->font_destroy(mono_font);
}

TEST(a_fallback_of_0_ends_the_chain_and_a_destroyed_fallback_leaves_it_its_own_taking_its_place) {
    make_chain(COG_GFX_FONT_SDF);
    gfx_api->font_destroy(chain.cjk);
    // No stale use is logged: the symbol font now follows the Latin one.
    CHECK_EQ_UINT(chain.symbols.id, place(chain.latin, knight, (cog_vec2){}).font.id);
    CHECK_EQ_UINT(chain.latin.id, place(chain.latin, ri, (cog_vec2){}).font.id);
    gfx_api->font_set_fallback(chain.latin, (cog_gfx_font){});
    CHECK_EQ_UINT(chain.latin.id, place(chain.latin, knight, (cog_vec2){}).font.id);
    // Setting one again replaces the last.
    gfx_api->font_set_fallback(chain.latin, chain.symbols);
    CHECK_EQ_UINT(chain.symbols.id, place(chain.latin, knight, (cog_vec2){}).font.id);
    gfx_api->font_destroy(chain.latin);
    gfx_api->font_destroy(chain.symbols);
}

TEST(a_fallback_closing_a_cycle_does_nothing_and_sets_the_last_error) {
    static const char error[] = "gfx_api->font_set_fallback: the fallback would close a cycle: the font is in its chain";
    EXPECT_ERROR(error);
    make_chain(COG_GFX_FONT_SDF);
    gfx_api->font_set_fallback(chain.latin, chain.latin);
    CHECK_EQ_STR(error, core_api->get_last_error());
    gfx_api->font_set_fallback(chain.symbols, chain.latin);
    gfx_api->font_set_fallback(chain.cjk, chain.latin);
    CHECK_EQ_STR(error, core_api->get_last_error());
    // The chain is as it was: the symbol font has no fallback, and the CJK one falls back to it.
    CHECK_EQ_UINT(chain.symbols.id, place(chain.symbols, 'K', (cog_vec2){}).font.id);
    CHECK_EQ_UINT(chain.symbols.id, place(chain.cjk, knight, (cog_vec2){}).font.id);
    CHECK_EQ_UINT(chain.symbols.id, place(chain.latin, knight, (cog_vec2){}).font.id);
    destroy_chain();
}

TEST(a_font_refused_by_a_handle_that_holds_one_leaves_that_ones_fallback) {
    EXPECT_ERROR("gfx_api->font_create: resource 0x");
    make_chain(COG_GFX_FONT_SDF);
    CHECK_EQ_UINT(0, gfx_api->font_create((cog_resource){chain.latin.id}, COG_BYTES(noto_sans_sc), nullptr).id);
    CHECK_EQ_UINT(chain.cjk.id, place(chain.latin, ri, (cog_vec2){}).font.id);
    CHECK_EQ_UINT(chain.latin.id, place(chain.latin, 'K', (cog_vec2){}).font.id);
    destroy_chain();
}

TEST(set_fallback_ignores_font_0_silently_and_refuses_a_stale_font_naming_it) {
    EXPECT_ERROR("gfx_api->font_set_fallback: resource 0x");
    cog_gfx_font latin = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 0);
    cog_gfx_font gone = FONT(noto_sans_sc, COG_GFX_FONT_SDF, 0);
    gfx_api->font_destroy(gone);
    gfx_api->font_set_fallback((cog_gfx_font){}, latin);
    gfx_api->font_set_fallback(latin, gone);
    CHECK_EQ_UINT(latin.id, place(latin, ri, (cog_vec2){}).font.id);
    gfx_api->font_destroy(latin);
}

// A loader creating the CJK font, whose id is set as a fallback once asked for, loaded or not.
static void load_cjk(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->font_create(res, COG_BYTES(noto_sans_sc), nullptr);
}

TEST(an_ids_font_set_as_a_fallback_gives_its_glyph_once_loaded_and_none_silently_once_unloaded) {
    static const char id[] = "gen/cjk.otf";
    core_api->loader_register(id, 0, load_cjk, nullptr);
    cog_gfx_font latin = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 0);
    cog_gfx_font cjk = gfx_api->font_get(id);
    CHECK(cjk.id != 0);
    gfx_api->font_set_fallback(latin, cjk);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING) cog_job_run_background(nullptr);
    CHECK_EQ_UINT(cjk.id, place(latin, ri, (cog_vec2){}).font.id);
    const char *ids[] = {id};
    core_api->resources_unload(ids, 1);
    CHECK_EQ_UINT(latin.id, place(latin, ri, (cog_vec2){}).font.id);
    core_api->loader_register(id, 0, nullptr, nullptr);
    gfx_api->font_destroy(latin);
}

// ---- preloading, with no adapter

TEST(preloading_a_text_asks_for_each_glyph_through_the_chain_so_layout_finds_them_placed) {
    make_chain(COG_GFX_FONT_BITMAP);
    static const char text[] = "Hi \xE6\x97\xA5\xE2\x99\x9E\n!";
    cog_gfx_atlas atlas = gfx_api->font_get_atlas(chain.latin);
    gfx_api->font_preload(chain.latin, text);
    // Each placed at once in the Latin font's atlas, pending its upload with no device.
    static const uint32_t preloaded[] = {'H', 'i', ri, knight, '!'};
    for (size_t i = 0; i < sizeof preloaded / sizeof *preloaded; i++) {
        cog_gfx_sprite sprite = place(chain.latin, preloaded[i], (cog_vec2){}).sprite;
        CHECK(sprite.id != 0);
        CHECK_EQ_UINT(atlas.id, gfx_api->sprite_get_info(sprite).atlas.id);
        CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(sprite.id, &cog_gfx_sprite_resource));
    }
    destroy_chain();
}

TEST(preload_ignores_font_0_silently_and_refuses_a_null_text) {
    EXPECT_ERROR("gfx_api->font_preload: text is NULL");
    gfx_api->font_preload((cog_gfx_font){}, "A");
    gfx_api->font_preload((cog_gfx_font){}, nullptr);
    cog_gfx_font font = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 0);
    gfx_api->font_preload(font, nullptr);
    CHECK_EQ_STR("gfx_api->font_preload: text is NULL", core_api->get_last_error());
    gfx_api->font_destroy(font);
}

TEST(preloading_malformed_utf8_asks_for_the_replacement_characters_glyph_and_goes_on) {
    cog_gfx_font font = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 0);
    // A lone continuation byte, a cut sequence, an overlong slash and a surrogate, then a letter.
    gfx_api->font_preload(font, "\x80\xE6\x97" "\xC0\xAF" "\xED\xA0\x80" "Z");
    cog_gfx_font_face how = cog_gfx_font_get_face(font);
    // JetBrains Mono's Latin-1 lacks U+FFFD, so its missing glyph stands in; and the Z after it was asked for.
    CHECK_EQ_UINT(0, cog_gfx_face_glyph_index(how.face, 0xFFFD));
    CHECK(cog_gfx_font_glyph(font, 0).id != 0);
    CHECK(cog_gfx_font_glyph(font, cog_gfx_face_glyph_index(how.face, 'Z')).id != 0);
    gfx_api->font_destroy(font);
}

// ---- through cog/test.h

// Steps until every sprite of sprites reads READY, with no limit: the glyphs rasterize in the background and upload.
static void step_until_ready(const cog_gfx_sprite *sprites, size_t count) {
    for (size_t i = 0; i < count; i++)
        while (state_of(sprites[i].id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    for (size_t i = 0; i < count; i++) CHECK_EQ_INT(COG_RESOURCE_READY, state_of(sprites[i].id, &cog_gfx_sprite_resource));
}

static void check_preloaded(void) {
    make_chain(COG_GFX_FONT_SDF);
    static const char text[] = "Mixed \xE6\x97\xA5\xE6\x9C\xAC \xE2\x99\x9E!";
    // Its nine glyphs, the spaces drawing none: M i x e d, 日 本, ♞ !
    constexpr size_t count = 9;
    CHECK_EQ_UINT(0, __atomic_load_n(&cog_gfx_glyphs_rasterized, __ATOMIC_ACQUIRE));
    gfx_api->font_preload(chain.latin, text);
    // Nothing else asks for them: preloading alone rasterizes every glyph.
    while (__atomic_load_n(&cog_gfx_glyphs_rasterized, __ATOMIC_ACQUIRE) < count) CHECK(platform_api->test_step());
    // Laid out, every sprite reads READY once its upload lands.
    cog_gfx_text_glyph glyphs[16];
    uint32_t laid_out = gfx_api->font_layout_text(chain.latin, text, &(cog_gfx_text_style){.size = 1}, glyphs, 16);
    CHECK_EQ_UINT(count + 2, laid_out);
    cog_gfx_sprite sprites[16];
    size_t drawn = 0;
    for (uint32_t i = 0; i < laid_out; i++)
        if (glyphs[i].sprite.id) sprites[drawn++] = glyphs[i].sprite;
    CHECK_EQ_UINT(count, drawn);
    step_until_ready(sprites, drawn);
    // Laid out after, none is rasterized again.
    CHECK_EQ_UINT(count, __atomic_load_n(&cog_gfx_glyphs_rasterized, __ATOMIC_ACQUIRE));
    destroy_chain();
}

static int body_preloaded(void *) {
    check_preloaded();
    return 0;
}

TEST_CHILD(preloads_a_text) {
    test_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_preloaded, nullptr));
}

TEST(after_preloading_a_text_and_a_few_steps_every_glyph_sprite_of_it_reads_ready) {
    struct test_child child;
    SPAWN(preloads_a_text, &child);
    check_child(&child);
}

static void check_pixel_and_bitmap_atlases(void) {
    cog_gfx_font fonts[2] = {FONT(proggy_clean, COG_GFX_FONT_PIXEL, 0), FONT(jetbrains_mono, COG_GFX_FONT_BITMAP, 0)};
    CHECK_EQ_INT(COG_GFX_FILTER_NEAREST, atlas_filter(gfx_api->font_get_atlas(fonts[0])));
    CHECK_EQ_INT(COG_GFX_FILTER_LINEAR, atlas_filter(gfx_api->font_get_atlas(fonts[1])));
    cog_gfx_sprite sprites[2];
    for (int i = 0; i < 2; i++) sprites[i] = place(fonts[i], '&', (cog_vec2){}).sprite;
    step_until_ready(sprites, 2);
    for (int i = 0; i < 2; i++) {
        // Rasterized at 16 pixels per em, the default: the sprite is the glyph's box at that size, unpadded.
        cog_gfx_font_face how = cog_gfx_font_get_face(fonts[i]);
        CHECK_EQ_FLOAT(16, how.raster_size, 0);
        stbtt_fontinfo info;
        CHECK(stbtt_InitFont(&info, i ? jetbrains_mono : proggy_clean, 0));
        float scale = stbtt_ScaleForMappingEmToPixels(&info, 16);
        int x0, y0, x1, y1;
        stbtt_GetCodepointBitmapBox(&info, '&', scale, scale, &x0, &y0, &x1, &y1);
        cog_gfx_sprite_info sprite = gfx_api->sprite_get_info(sprites[i]);
        CHECK_EQ_INT(x1 - x0, sprite.size.w);
        CHECK_EQ_INT(y1 - y0, sprite.size.h);
        CHECK_EQ_UINT(gfx_api->font_get_atlas(fonts[i]).id, sprite.atlas.id);
        gfx_api->font_destroy(fonts[i]);
    }
}

static int body_pixel_and_bitmap_atlases(void *) {
    check_pixel_and_bitmap_atlases();
    return 0;
}

TEST_CHILD(reads_pixel_and_bitmap_atlases) {
    test_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_pixel_and_bitmap_atlases, nullptr));
}

TEST(a_pixel_fonts_atlas_filters_nearest_and_a_bitmap_fonts_linear_both_rasterizing_at_16_pixels_per_em_by_default) {
    struct test_child child;
    SPAWN(reads_pixel_and_bitmap_atlases, &child);
    check_child(&child);
}
