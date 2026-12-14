// Text layout (api.md, Fonts; architecture.md, Graphics, Fonts): kerning and letter spacing, lines broken at line
// breaks and at spaces within max_width, aligned within the block, spaced by line_height and placed by the pivot, a
// pixel font's glyphs on whole design pixels throughout, and each glyph's sprite, place and byte offset; through gfx.h
// with no adapter, and through cog_test.h, the same from a job as from the update, right after the font's create. The
// test fonts are vendor/test_fonts/'s: Lato kerns.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

static const unsigned char lato[] = {
#embed "../../vendor/test_fonts/Lato-Subset.ttf"
};
static const unsigned char proggy_clean[] = {
#embed "../../vendor/test_fonts/ProggyClean.ttf"
};
static const unsigned char noto_sans_sc[] = {
#embed "../../vendor/test_fonts/NotoSansSC-Subset.otf"
};

static cog_gfx_font font_of(const unsigned char *file, size_t size, cog_gfx_font_rendering rendering) {
    cog_gfx_font font = cog_gfx_font_create(cog_new_resource_id(), (cog_bytes){file, size},
                                            &(cog_gfx_font_desc){.rendering = rendering});
    test_check(cog_gfx_font_get_state(font) == COG_RESOURCE_READY, __FILE__, __LINE__, "the font is READY");
    return font;
}

#define FONT(file, rendering) font_of(file, sizeof file, rendering)

// How far codepoint's glyph advances in font's own face, in ems.
static float advance_of(cog_gfx_font font, uint32_t codepoint) {
    const cog_gfx_face *face = cog_gfx_font_get_face(font).face;
    return cog_gfx_face_advance(face, cog_gfx_face_glyph_index(face, codepoint));
}

// The block's top left on the origin, so a glyph's place is from there whatever the block's size.
static const cog_vec2 top_left = {-0.5f, 0.5f};

// text laid out into glyphs, an array.
#define LAY(font, text, style, glyphs) cog_gfx_font_layout_text(font, text, style, glyphs, sizeof glyphs / sizeof *glyphs)

// Whether count glyphs of a and b have the same sprites at the same places.
static bool same_places(const cog_gfx_text_glyph *a, const cog_gfx_text_glyph *b, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        const cog_rect *p = &a[i].rect, *q = &b[i].rect;
        if (a[i].sprite.id != b[i].sprite.id || fabsf(p->x - q->x) > 1e-4f || fabsf(p->y - q->y) > 1e-4f ||
            fabsf(p->w - q->w) > 1e-4f || fabsf(p->h - q->h) > 1e-4f)
            return false;
    }
    return true;
}

// ---- kerning and letter spacing, with no adapter

TEST(av_is_narrower_than_its_two_advances_by_the_fonts_kerning) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    const cog_gfx_face *face = cog_gfx_font_get_face(font).face;
    uint32_t a = cog_gfx_face_glyph_index(face, 'A'), v = cog_gfx_face_glyph_index(face, 'V');
    // Lato's GPOS closes AV up by 108 units of its 2000.
    float kern = cog_gfx_face_kern(face, a, v);
    CHECK_EQ_FLOAT(-108.0 / 2000, kern, 1e-6);
    CHECK_EQ_FLOAT(0, cog_gfx_face_kern(face, a, a), 0);
    CHECK_EQ_FLOAT(0, cog_gfx_face_kern(face, a, cog_gfx_face_glyph_count(face)), 0);
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    cog_vec2 size = cog_gfx_font_measure_text(font, "AV", &style);
    CHECK_EQ_FLOAT((advance_of(font, 'A') + advance_of(font, 'V') + kern) * 10, size.x, 1e-4);
    // V drawn kern closer to A than its advance alone puts it.
    cog_gfx_text_glyph glyphs[2];
    CHECK_EQ_UINT(2, LAY(font, "AV", &style, glyphs));
    cog_gfx_font_char alone = cog_gfx_font_place_char(font, 'V', (cog_vec2){advance_of(font, 'A'), 0}, "test");
    CHECK_EQ_FLOAT((alone.rect.x + kern) * 10, glyphs[1].rect.x, 1e-4);
    // JetBrains Mono, monospaced, kerns nothing.
    cog_gfx_font mono = cog_gfx_font_get("cog:fonts/default");
    const cog_gfx_face *mono_face = cog_gfx_font_get_face(mono).face;
    CHECK_EQ_FLOAT(0, cog_gfx_face_kern(mono_face, cog_gfx_face_glyph_index(mono_face, 'A'),
                                        cog_gfx_face_glyph_index(mono_face, 'V')), 0);
    cog_gfx_font_destroy(font);
}

TEST(letter_spacing_widens_each_advance_by_that_many_ems) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style plain = {.size = 10, .pivot = top_left}, spaced = plain;
    spaced.letter_spacing = 0.25f;
    cog_vec2 narrow = cog_gfx_font_measure_text(font, "AV A", &plain), wide = cog_gfx_font_measure_text(font, "AV A", &spaced);
    CHECK_EQ_FLOAT(narrow.x + 4 * 0.25 * 10, wide.x, 1e-4);
    CHECK_EQ_FLOAT(narrow.y, wide.y, 0);
    cog_gfx_text_glyph close[4], apart[4];
    CHECK_EQ_UINT(4, LAY(font, "AV A", &plain, close));
    CHECK_EQ_UINT(4, LAY(font, "AV A", &spaced, apart));
    for (uint32_t i = 0; i < 4; i++) CHECK_EQ_FLOAT(close[i].rect.x + (float)i * 0.25f * 10, apart[i].rect.x, 1e-4);
    cog_gfx_font_destroy(font);
}

// ---- lines, with no adapter

TEST(with_max_width_lines_break_at_spaces_as_they_would_at_line_breaks) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    float one_two = cog_gfx_font_measure_text(font, "one two", &style).x;
    cog_gfx_text_style wrapped = style;
    wrapped.max_width = one_two + 1;
    // A block max_width wide and two lines high, whose glyphs are where a line break after the space puts them.
    cog_vec2 size = cog_gfx_font_measure_text(font, "one two three", &wrapped);
    float line_height = cog_gfx_font_get_metrics(font).line_height * 10;
    CHECK_EQ_FLOAT(one_two + 1, size.x, 0);
    CHECK_EQ_FLOAT(2 * line_height, size.y, 1e-4);
    cog_gfx_text_glyph wraps[13], breaks[13];
    CHECK_EQ_UINT(13, LAY(font, "one two three", &wrapped, wraps));
    CHECK_EQ_UINT(13, LAY(font, "one two \nthree", &style, breaks));
    CHECK(same_places(wraps, breaks, 13));
    // Exactly as wide as max_width, it fits.
    wrapped.max_width = one_two;
    CHECK_EQ_FLOAT(line_height, cog_gfx_font_measure_text(font, "one two", &wrapped).y, 1e-4);
    cog_gfx_font_destroy(font);
}

TEST(a_line_break_always_breaks_and_a_last_one_starts_an_empty_line) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    float line_height = cog_gfx_font_get_metrics(font).line_height * 10;
    cog_gfx_text_style style = {.size = 10, .max_width = 1000};
    CHECK_EQ_FLOAT(2 * line_height, cog_gfx_font_measure_text(font, "one\ntwo", &style).y, 1e-4);
    CHECK_EQ_FLOAT(3 * line_height, cog_gfx_font_measure_text(font, "one\n\n", &style).y, 1e-4);
    CHECK_EQ_FLOAT(line_height, cog_gfx_font_measure_text(font, "", &style).y, 1e-4);
    // Line breaks place nothing: "one\ntwo" gives six glyphs.
    cog_gfx_text_glyph glyphs[8];
    CHECK_EQ_UINT(6, LAY(font, "one\ntwo", &style, glyphs));
    CHECK_EQ_UINT(4, glyphs[3].byte_offset);
    cog_gfx_font_destroy(font);
}

TEST(a_word_wider_than_max_width_overflows_on_a_line_of_its_own_never_broken) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    float long_word = cog_gfx_font_measure_text(font, "extraordinary", &style).x;
    cog_gfx_text_style wrapped = style;
    wrapped.max_width = long_word / 2;
    static const char text[] = "a extraordinary b";
    cog_gfx_text_glyph wraps[17], breaks[17];
    CHECK_EQ_UINT(17, LAY(font, text, &wrapped, wraps));
    CHECK_EQ_UINT(17, LAY(font, "a \nextraordinary \nb", &style, breaks));
    CHECK(same_places(wraps, breaks, 17));
    // The block stays max_width wide, the word reaching past it.
    cog_vec2 size = cog_gfx_font_measure_text(font, text, &wrapped);
    CHECK_EQ_FLOAT(long_word / 2, size.x, 0);
    CHECK_EQ_FLOAT(3 * cog_gfx_font_get_metrics(font).line_height * 10, size.y, 1e-4);
    CHECK(wraps[14].rect.x + wraps[14].rect.w > long_word / 2);
    // Alone, it keeps its first line.
    CHECK_EQ_FLOAT(cog_gfx_font_get_metrics(font).line_height * 10,
                   cog_gfx_font_measure_text(font, "extraordinary", &wrapped).y, 1e-4);
    cog_gfx_font_destroy(font);
}

TEST(trailing_spaces_widen_no_line_and_keep_their_places) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    CHECK_EQ_FLOAT(cog_gfx_font_measure_text(font, "one", &style).x,
                   cog_gfx_font_measure_text(font, "one   ", &style).x, 0);
    CHECK_EQ_FLOAT(cog_gfx_font_measure_text(font, "one\ntwo", &style).x,
                   cog_gfx_font_measure_text(font, "one   \ntwo", &style).x, 0);
    // Right-aligned and wrapped, the spaces a wrap leaves at a line's end leave it ending at max_width.
    cog_gfx_text_style right = {.size = 10, .max_width = cog_gfx_font_measure_text(font, "one two", &style).x + 1,
                                .align = COG_GFX_TEXT_ALIGN_RIGHT, .pivot = top_left};
    cog_gfx_text_glyph spaced[16], plain[12];
    CHECK_EQ_UINT(16, LAY(font, "one two    three", &right, spaced));
    CHECK_EQ_UINT(12, LAY(font, "one two\nthree", &right, plain));
    CHECK(same_places(spaced, plain, 7));
    CHECK(same_places(spaced + 11, plain + 7, 5));
    // Each space keeps its place past the line's end, an advance wide.
    float space = advance_of(font, ' ') * 10;
    CHECK_EQ_FLOAT(right.max_width, spaced[7].rect.x, 1e-3);
    for (uint32_t i = 7; i < 11; i++) {
        CHECK_EQ_UINT(0, spaced[i].sprite.id);
        if (i > 7) CHECK_EQ_FLOAT(space, spaced[i].rect.x - spaced[i - 1].rect.x, 1e-4);
        CHECK_EQ_FLOAT(space, spaced[i].rect.w, 1e-4);
        CHECK_EQ_FLOAT(0, spaced[i].rect.h, 0);
    }
    cog_gfx_font_destroy(font);
}

// ---- alignment, line height and pivot, with no adapter

TEST(a_line_a_wrap_ends_aligns_by_its_own_width_not_by_the_start_of_the_word_that_wrapped) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    // "th" of "three" fits before the wrap, and is laid out again on the next line.
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    style.max_width = cog_gfx_font_measure_text(font, "one two th", &style).x;
    for (int align = COG_GFX_TEXT_ALIGN_CENTER; align <= COG_GFX_TEXT_ALIGN_RIGHT; align++) {
        style.align = (cog_gfx_text_align)align;
        cog_gfx_text_glyph wraps[13], breaks[13];
        CHECK_EQ_UINT(13, LAY(font, "one two three", &style, wraps));
        CHECK_EQ_UINT(13, LAY(font, "one two \nthree", &style, breaks));
        CHECK(same_places(wraps, breaks, 13));
    }
    cog_gfx_font_destroy(font);
}

TEST(centred_and_right_aligned_lines_sit_within_the_blocks_width) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    static const char text[] = "one\nlonger line";
    // The lines' own widths, unwrapped.
    cog_gfx_text_style unwrapped = {.size = 10};
    float widths[2] = {cog_gfx_font_measure_text(font, "one", &unwrapped).x,
                       cog_gfx_font_measure_text(font, "longer line", &unwrapped).x};
    for (int wraps = 0; wraps < 2; wraps++) {
        cog_gfx_text_style left = {.size = 10, .max_width = wraps ? 500 : 0, .pivot = top_left};
        cog_gfx_text_style centre = left, right = left;
        centre.align = COG_GFX_TEXT_ALIGN_CENTER;
        right.align = COG_GFX_TEXT_ALIGN_RIGHT;
        float block = cog_gfx_font_measure_text(font, text, &left).x;
        CHECK_EQ_FLOAT(wraps ? 500 : widths[1], block, 0);
        cog_gfx_text_glyph at_left[14], at_centre[14], at_right[14];
        CHECK_EQ_UINT(14, LAY(font, text, &left, at_left));
        CHECK_EQ_UINT(14, LAY(font, text, &centre, at_centre));
        CHECK_EQ_UINT(14, LAY(font, text, &right, at_right));
        // Each line moved by what the block's width leaves of it: half of it, or all of it.
        for (uint32_t i = 0; i < 14; i++) {
            float leaves = block - widths[i >= 3];
            CHECK_EQ_FLOAT(at_left[i].rect.x + leaves / 2, at_centre[i].rect.x, 1e-3);
            CHECK_EQ_FLOAT(at_left[i].rect.x + leaves, at_right[i].rect.x, 1e-3);
            CHECK_EQ_FLOAT(at_left[i].rect.y, at_right[i].rect.y, 0);
        }
    }
    cog_gfx_font_destroy(font);
}

TEST(line_height_2_doubles_the_distance_between_baselines_and_the_blocks_height) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    float font_line_height = cog_gfx_font_get_metrics(font).line_height * 10;
    cog_gfx_text_style single = {.size = 10, .pivot = top_left}, doubled = single;
    doubled.line_height = 2;
    cog_gfx_text_glyph near[3], far[3];
    CHECK_EQ_UINT(3, LAY(font, "A\nA\nA", &single, near));
    CHECK_EQ_UINT(3, LAY(font, "A\nA\nA", &doubled, far));
    for (int i = 1; i < 3; i++) {
        CHECK_EQ_FLOAT(-font_line_height, near[i].rect.y - near[i - 1].rect.y, 1e-4);
        CHECK_EQ_FLOAT(-2 * font_line_height, far[i].rect.y - far[i - 1].rect.y, 1e-4);
    }
    CHECK_EQ_FLOAT(3 * font_line_height, cog_gfx_font_measure_text(font, "A\nA\nA", &single).y, 1e-4);
    CHECK_EQ_FLOAT(6 * font_line_height, cog_gfx_font_measure_text(font, "A\nA\nA", &doubled).y, 1e-4);
    // Each line's box centres its font line: the first baseline lies half a font line lower.
    CHECK_EQ_FLOAT(near[0].rect.y - font_line_height / 2, far[0].rect.y, 1e-4);
    cog_gfx_font_destroy(font);
}

TEST(pivot_0_0_centres_the_block_on_the_origin_and_0_minus_half_puts_its_bottom_centre_there) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    static const char text[] = "AV\nVA AV";
    cog_gfx_text_style corner = {.size = 10, .align = COG_GFX_TEXT_ALIGN_CENTER, .pivot = top_left};
    cog_gfx_text_style centre = corner, bottom = corner;
    centre.pivot = (cog_vec2){0, 0};
    bottom.pivot = (cog_vec2){0, -0.5f};
    cog_vec2 block = cog_gfx_font_measure_text(font, text, &corner);
    cog_gfx_text_glyph from_corner[7], from_centre[7], from_bottom[7];
    CHECK_EQ_UINT(7, LAY(font, text, &corner, from_corner));
    CHECK_EQ_UINT(7, LAY(font, text, &centre, from_centre));
    CHECK_EQ_UINT(7, LAY(font, text, &bottom, from_bottom));
    for (uint32_t i = 0; i < 7; i++) {
        CHECK_EQ_FLOAT(from_corner[i].rect.x - block.x / 2, from_centre[i].rect.x, 1e-4);
        CHECK_EQ_FLOAT(from_corner[i].rect.y + block.y / 2, from_centre[i].rect.y, 1e-4);
        CHECK_EQ_FLOAT(from_corner[i].rect.x - block.x / 2, from_bottom[i].rect.x, 1e-4);
        CHECK_EQ_FLOAT(from_corner[i].rect.y + block.y, from_bottom[i].rect.y, 1e-4);
    }
    // The measured block is the same wherever the pivot puts it.
    CHECK(block.x == cog_gfx_font_measure_text(font, text, &centre).x);
    CHECK(block.y == cog_gfx_font_measure_text(font, text, &bottom).y);
    cog_gfx_font_destroy(font);
}

// Whether value, in the units of size, lies on a whole design pixel of a font of raster_size: a whole number of
// size / raster_size.
static bool on_design_pixel(float value, float raster_size, float size) {
    float pixels = value / (size / raster_size);
    return fabsf(pixels - roundf(pixels)) < 1e-3f;
}

TEST(a_pixel_fonts_glyphs_stay_on_whole_design_pixels_through_alignment_wrapping_spacing_and_pivot) {
    cog_gfx_font font = FONT(proggy_clean, COG_GFX_FONT_PIXEL);
    static const char text[] = "Pixel fonts stay crisp, wrapped at\nany width and aligned anyhow";
    cog_gfx_text_glyph glyphs[sizeof text];
    for (int align = COG_GFX_TEXT_ALIGN_LEFT; align <= COG_GFX_TEXT_ALIGN_RIGHT; align++) {
        // Three times its 16 pixels to the em, off whole pixels wherever a style could put it.
        cog_gfx_text_style style = {.size = 48, .max_width = 48 * 7.3f, .align = (cog_gfx_text_align)align,
                                    .line_height = 1.37f, .letter_spacing = 0.13f, .pivot = {0.13f, -0.29f}};
        uint32_t count = LAY(font, text, &style, glyphs);
        CHECK(count > 50);
        bool whole = true;
        for (uint32_t i = 0; i < count; i++) {
            const cog_rect *r = &glyphs[i].rect;
            whole &= on_design_pixel(r->x, 16, 48) && on_design_pixel(r->y, 16, 48) && on_design_pixel(r->w, 16, 48) &&
                     on_design_pixel(r->h, 16, 48);
        }
        CHECK(whole);
        CHECK(on_design_pixel(cog_gfx_font_measure_text(font, text, &style).y, 16, 48));
    }
    cog_gfx_font_destroy(font);
}

// ---- glyph by glyph, with no adapter

TEST(byte_offsets_step_over_multibyte_characters_spaces_give_sprite_0_and_the_count_stops_at_max_glyphs) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_font cjk = FONT(noto_sans_sc, COG_GFX_FONT_SDF);
    cog_gfx_font_set_fallback(font, cjk);
    static const char text[] = "\xC3\xA9\xE6\x97\xA5 x";   // é日 x
    cog_gfx_text_style style = {.size = 10};
    cog_gfx_text_glyph glyphs[8];
    CHECK_EQ_UINT(4, LAY(font, text, &style, glyphs));
    static const uint32_t offsets[] = {0, 2, 5, 6};
    for (uint32_t i = 0; i < 4; i++) CHECK_EQ_UINT(offsets[i], glyphs[i].byte_offset);
    CHECK(glyphs[0].sprite.id && glyphs[1].sprite.id && glyphs[3].sprite.id);
    CHECK_EQ_UINT(0, glyphs[2].sprite.id);
    CHECK_EQ_FLOAT(advance_of(font, ' ') * 10, glyphs[2].rect.w, 1e-4);
    CHECK_EQ_FLOAT(0, glyphs[2].rect.h, 0);
    // At most max_glyphs, the first of them, the rest of the array untouched.
    cog_gfx_text_glyph first[4];
    memset(first, 0xAB, sizeof first);
    CHECK_EQ_UINT(2, cog_gfx_font_layout_text(font, text, &style, first, 2));
    CHECK(same_places(glyphs, first, 2));
    CHECK(first[0].byte_offset == 0 && first[1].byte_offset == 2);
    CHECK_EQ_UINT(0xABABABABu, first[2].byte_offset);
    CHECK_EQ_UINT(0, cog_gfx_font_layout_text(font, text, &style, nullptr, 0));
    cog_gfx_font_destroy(font);
    cog_gfx_font_destroy(cjk);
}

TEST(font_0_gives_an_empty_block_and_no_glyphs_silently) {
    cog_gfx_text_style style = {.size = 32, .max_width = 100};
    cog_vec2 size = cog_gfx_font_measure_text((cog_gfx_font){}, "Hello", &style);
    CHECK(size.x == 0 && size.y == 0);
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(0, LAY((cog_gfx_font){}, "Hello", &style, glyphs));
}

TEST(a_null_text_gives_an_empty_block_and_no_glyphs_and_sets_the_last_error) {
    EXPECT_ERROR("cog_gfx_font_measure_text: text is NULL");
    EXPECT_ERROR("cog_gfx_font_layout_text: text is NULL");
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style style = {.size = 32};
    cog_vec2 size = cog_gfx_font_measure_text(font, nullptr, &style);
    CHECK(size.x == 0 && size.y == 0);
    CHECK_EQ_STR("cog_gfx_font_measure_text: text is NULL", cog_get_last_error());
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(0, LAY(font, nullptr, &style, glyphs));
    CHECK_EQ_STR("cog_gfx_font_layout_text: text is NULL", cog_get_last_error());
    cog_gfx_font_destroy(font);
}

// ---- from a background job, with no adapter

static const char hello[] = "Hello";
static const cog_gfx_text_style size_32 = {.size = 32};

// What a background job's item measured, and whether it ran as one.
static struct {
    cog_vec2 size;
    bool in_background;
} measured;

static bool measure_in_background(void *, uint32_t) {
    measured.in_background = cog_job_in_background_item();
    measured.size = cog_gfx_font_measure_text(cog_gfx_font_get("cog:fonts/default"), hello, &size_32);
    return true;
}

TEST(hello_measured_from_a_background_job_is_its_five_advances_by_the_line_height_times_its_size) {
    cog_job job = cog_job_run(measure_in_background, nullptr, 1, COG_JOB_BACKGROUND);
    cog_job_wait(job);
    cog_job_release(job);
    CHECK(measured.in_background);
    cog_gfx_font font = cog_gfx_font_get("cog:fonts/default");
    float advances = 0;
    for (const char *c = hello; *c; c++) {
        float advance = advance_of(font, (uint32_t)*c);
        CHECK(advance > 0);
        advances += advance;
    }
    CHECK_EQ_FLOAT(advances * 32, measured.size.x, 1e-4);
    CHECK_EQ_FLOAT(cog_gfx_font_get_metrics(font).line_height * 32, measured.size.y, 1e-4);
}

// ---- through cog_test.h

// A text laid out in full: its block and its glyphs.
typedef struct laid_out {
    cog_vec2 size;
    uint32_t count;
    cog_gfx_text_glyph glyphs[64];
} laid_out;

static struct {
    cog_gfx_font font;
    laid_out update, job;
    bool done;
} both;

static void lay_out(laid_out *into) {
    static const char text[] = "Kerned AV text, wrapped\nand centred: \xC3\xA9t\xC3\xA9 VA";
    cog_gfx_text_style style = {.size = 24, .max_width = 24 * 6, .align = COG_GFX_TEXT_ALIGN_CENTER,
                                .line_height = 1.5f, .letter_spacing = 0.05f, .pivot = {0.25f, -0.5f}};
    into->size = cog_gfx_font_measure_text(both.font, text, &style);
    into->count = LAY(both.font, text, &style, into->glyphs);
}

static bool lay_out_in_job(void *payload, uint32_t) {
    lay_out(payload);
    return true;
}

// Creates the font and, right after, lays the text out from a job and from the update itself.
static void update_creating_and_laying_out(void *) {
    if (both.done) return;
    both.font = cog_gfx_font_create(cog_new_resource_id(), COG_BYTES(lato), nullptr);
    cog_job job = cog_job_run(lay_out_in_job, &both.job, 1, COG_JOB_HIGH);
    lay_out(&both.update);
    cog_job_wait(job);
    cog_job_release(job);
    both.done = true;
}

static void check_laid_out(void) {
    cog_on_update(update_creating_and_laying_out, nullptr);
    while (!both.done) CHECK(cog_test_step());
    cog_on_update(nullptr, nullptr);
    CHECK(both.update.count > 30);
    CHECK(both.update.size.x == 24 * 6 && both.update.size.y > 0);
    CHECK(both.job.size.x == both.update.size.x && both.job.size.y == both.update.size.y);
    CHECK_EQ_UINT(both.update.count, both.job.count);
    CHECK(memcmp(both.update.glyphs, both.job.glyphs, both.update.count * sizeof *both.update.glyphs) == 0);
    cog_gfx_font_destroy(both.font);
}

static int body_laying_out(void *) {
    check_laid_out();
    return 0;
}

TEST_CHILD(lays_out_from_a_job_and_the_update) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_laying_out, nullptr));
}

TEST(a_job_lays_text_out_as_the_update_does_right_after_the_fonts_create) {
    SKIP_IF_WEB_LACKS(1617);
    struct test_child child;
    SPAWN(lays_out_from_a_job_and_the_update, &child);
    check_child(&child);
}
