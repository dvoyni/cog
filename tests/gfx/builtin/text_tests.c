// Text layout (api.md, Fonts; architecture.md, Graphics, Fonts): kerning and letter spacing, lines broken at line
// breaks and, within max_width, at spaces and beside Chinese and Japanese characters, a word too wide for its line
// broken between its characters, aligned within the block, spaced by line_height and placed by the pivot, a pixel
// font's glyphs on whole design pixels throughout, and each glyph's sprite, place and byte offset; through gfx.h with
// no adapter, and through cog/test.h, the same from a job as from the update, right after the font's create. Texts as
// resources: refused and ignored with no adapter; through cog/test.h, ready once their glyphs are uploaded, laid out as
// gfx_api->font_layout_text lays them out, kept until an update is whole, waiting for a font id still loading, and
// created and updated from a background job; measured by gfx_api->text_get_info as layout gives it, wrapped and not,
// its widest word included, its revision moved by changes alone, a NULL string or style keeping its own, and measuring
// 0 on any thread while its font id loads. A string with markup: its markers laid out, broken and measured as what they
// show, what cannot be shown as written, one error for each string, and none read under a mask or without markup. A
// no-break space a font lacks laid out as its space.
// Strings are measured through texts. The test fonts are vendor/test_fonts/'s: Lato kerns.

#include "core/builtin/core.h"
#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/resources.h"
#include "gfx/served.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

static const unsigned char lato[] = {
#embed "../../../vendor/test_fonts/Lato-Subset.ttf"
};
static const unsigned char proggy_clean[] = {
#embed "../../../vendor/test_fonts/ProggyClean.ttf"
};
static const unsigned char noto_sans_sc[] = {
#embed "../../../vendor/test_fonts/NotoSansSC-Subset.otf"
};

static cog_gfx_font font_of(const unsigned char *file, size_t size, cog_gfx_font_rendering rendering) {
    cog_gfx_font font = gfx_api->font_create(core_api->new_resource_id(), (cog_bytes){file, size},
                                             &(cog_gfx_font_desc){.rendering = rendering});
    test_check(gfx_api->font_get_state(font) == COG_RESOURCE_READY, __FILE__, __LINE__, "the font is READY");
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

// string's block at style, measured as a string is: by making a text of it.
static cog_vec2 measure(cog_gfx_font font, const char *string, const cog_gfx_text_style *style) {
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, string, style);
    cog_vec2 size = gfx_api->text_get_info(text).size;
    gfx_api->text_destroy(text);
    return size;
}

// text laid out into glyphs, an array.
#define LAY(font, text, style, glyphs) gfx_api->font_layout_text(font, text, style, glyphs, sizeof glyphs / sizeof *glyphs)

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
    cog_vec2 size = measure(font, "AV", &style);
    CHECK_EQ_FLOAT((advance_of(font, 'A') + advance_of(font, 'V') + kern) * 10, size.x, 1e-4);
    // As closely the second time, from what the font keeps.
    CHECK_EQ_FLOAT(size.x, measure(font, "AV", &style).x, 0);
    // V drawn kern closer to A than its advance alone puts it.
    cog_gfx_text_glyph glyphs[2];
    CHECK_EQ_UINT(2, LAY(font, "AV", &style, glyphs));
    cog_gfx_font_object *held = cog_gfx_font_hold(font, "test");
    cog_gfx_font_char alone =
        cog_gfx_font_place_char(held, (cog_gfx_font){}, 'V', (cog_vec2){advance_of(font, 'A'), 0}, "test");
    cog_gfx_font_drop(held);
    CHECK_EQ_FLOAT((alone.rect.x + kern) * 10, glyphs[1].rect.x, 1e-4);
    // JetBrains Mono, monospaced, kerns nothing.
    cog_gfx_font mono = gfx_api->font_get("cog:fonts/default");
    const cog_gfx_face *mono_face = cog_gfx_font_get_face(mono).face;
    CHECK_EQ_FLOAT(0, cog_gfx_face_kern(mono_face, cog_gfx_face_glyph_index(mono_face, 'A'),
                                        cog_gfx_face_glyph_index(mono_face, 'V')), 0);
    gfx_api->font_destroy(font);
}

TEST(letter_spacing_widens_each_advance_by_that_many_ems) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style plain = {.size = 10, .pivot = top_left}, spaced = plain;
    spaced.letter_spacing = 0.25f;
    cog_vec2 narrow = measure(font, "AV A", &plain), wide = measure(font, "AV A", &spaced);
    CHECK_EQ_FLOAT(narrow.x + 4 * 0.25 * 10, wide.x, 1e-4);
    CHECK_EQ_FLOAT(narrow.y, wide.y, 0);
    cog_gfx_text_glyph close[4], apart[4];
    CHECK_EQ_UINT(4, LAY(font, "AV A", &plain, close));
    CHECK_EQ_UINT(4, LAY(font, "AV A", &spaced, apart));
    for (uint32_t i = 0; i < 4; i++) CHECK_EQ_FLOAT(close[i].rect.x + (float)i * 0.25f * 10, apart[i].rect.x, 1e-4);
    gfx_api->font_destroy(font);
}

// ---- lines, with no adapter

TEST(with_max_width_lines_break_at_spaces_as_they_would_at_line_breaks) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    float one_two = measure(font, "one two", &style).x;
    cog_gfx_text_style wrapped = style;
    wrapped.max_width = one_two + 1;
    // A block max_width wide and two lines high, whose glyphs are where a line break after the space puts them.
    cog_vec2 size = measure(font, "one two three", &wrapped);
    float line_height = gfx_api->font_get_metrics(font).line_height * 10;
    CHECK_EQ_FLOAT(one_two + 1, size.x, 0);
    CHECK_EQ_FLOAT(2 * line_height, size.y, 1e-4);
    cog_gfx_text_glyph wraps[13], breaks[13];
    CHECK_EQ_UINT(13, LAY(font, "one two three", &wrapped, wraps));
    CHECK_EQ_UINT(13, LAY(font, "one two \nthree", &style, breaks));
    CHECK(same_places(wraps, breaks, 13));
    // Exactly as wide as max_width, it fits.
    wrapped.max_width = one_two;
    CHECK_EQ_FLOAT(line_height, measure(font, "one two", &wrapped).y, 1e-4);
    gfx_api->font_destroy(font);
}

TEST(a_line_break_always_breaks_and_a_last_one_starts_an_empty_line) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    float line_height = gfx_api->font_get_metrics(font).line_height * 10;
    cog_gfx_text_style style = {.size = 10, .max_width = 1000};
    CHECK_EQ_FLOAT(2 * line_height, measure(font, "one\ntwo", &style).y, 1e-4);
    CHECK_EQ_FLOAT(3 * line_height, measure(font, "one\n\n", &style).y, 1e-4);
    CHECK_EQ_FLOAT(line_height, measure(font, "", &style).y, 1e-4);
    // Line breaks place nothing: "one\ntwo" gives six glyphs.
    cog_gfx_text_glyph glyphs[8];
    CHECK_EQ_UINT(6, LAY(font, "one\ntwo", &style, glyphs));
    CHECK_EQ_UINT(4, glyphs[3].byte_offset);
    gfx_api->font_destroy(font);
}

// word's longest start no wider than max_width at style, in bytes, at least its first character's.
static size_t fits(cog_gfx_font font, const char *word, const cog_gfx_text_style *style, float max_width) {
    char start[64];
    size_t fit = 1;
    for (size_t length = 2; length <= strlen(word); length++) {
        memcpy(start, word, length);
        start[length] = 0;
        if (measure(font, start, style).x > max_width) break;
        fit = length;
    }
    return fit;
}

TEST(a_word_wider_than_max_width_breaks_between_characters_no_line_wider_than_max_width) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    float long_word = measure(font, "extraordinary", &style).x;
    cog_gfx_text_style wrapped = style;
    wrapped.max_width = long_word / 2;
    // The word goes on to a line of its own, then breaks before each character that would end past max_width, as
    // line breaks put between its longest starts that fit; "b" fits after its last.
    char broken[64] = "a \n";
    const char *rest = "extraordinary";
    uint32_t lines = 1;
    while (*rest) {
        size_t fit = fits(font, rest, &style, wrapped.max_width);
        strncat(broken, rest, fit);
        rest += fit;
        strcat(broken, *rest ? "\n" : " b");
        lines++;
    }
    CHECK(lines >= 4);
    static const char text[] = "a extraordinary b";
    cog_gfx_text_glyph wraps[17], breaks[17];
    CHECK_EQ_UINT(17, LAY(font, text, &wrapped, wraps));
    CHECK_EQ_UINT(17, LAY(font, broken, &style, breaks));
    CHECK(same_places(wraps, breaks, 17));
    // The block is max_width wide and a line high for each, none of them wider than max_width.
    cog_vec2 size = measure(font, text, &wrapped);
    CHECK_EQ_FLOAT(long_word / 2, size.x, 0);
    CHECK_EQ_FLOAT((float)lines * gfx_api->font_get_metrics(font).line_height * 10, size.y, 1e-3);
    // Broken, it is still the widest word, whole.
    cog_gfx_text measured = gfx_api->text_create(core_api->new_resource_id(), font, text, &wrapped);
    CHECK(gfx_api->text_get_info(measured).word_width == long_word);
    gfx_api->text_destroy(measured);
    for (const char *line = broken; line;) {
        const char *end = strchr(line, '\n');
        char one[64] = {};
        memcpy(one, line, end ? (size_t)(end - line) : strlen(line));
        CHECK(measure(font, one, &style).x <= wrapped.max_width);
        line = end ? end + 1 : nullptr;
    }
    gfx_api->font_destroy(font);
}

TEST(only_a_character_wider_than_max_width_reaches_past_it_alone_on_its_line) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style style = {.size = 10, .max_width = 1, .pivot = top_left};
    cog_gfx_text_glyph glyphs[3], apart[3];
    CHECK_EQ_UINT(3, LAY(font, "WAV", &style, glyphs));
    cog_gfx_text_style plain = {.size = 10, .pivot = top_left};
    CHECK_EQ_UINT(3, LAY(font, "W\nA\nV", &plain, apart));
    CHECK(same_places(glyphs, apart, 3));
    CHECK(glyphs[0].rect.x + glyphs[0].rect.w > style.max_width);
    CHECK_EQ_FLOAT(3 * gfx_api->font_get_metrics(font).line_height * 10, measure(font, "WAV", &style).y,
                   1e-3);
    gfx_api->font_destroy(font);
}

TEST(a_string_of_ideographs_with_no_spaces_wraps_at_max_width) {
    cog_gfx_font cjk = FONT(noto_sans_sc, COG_GFX_FONT_SDF);
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    // 日本語日本語 two and a half ideographs wide breaks every two, as line breaks put there.
    float two = measure(cjk, "\xE6\x97\xA5\xE6\x9C\xAC", &style).x;
    cog_gfx_text_style wrapped = style;
    wrapped.max_width = two * 1.25f;
    cog_gfx_text_glyph wraps[6], breaks[6];
    CHECK_EQ_UINT(6, LAY(cjk, "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", &wrapped,
                         wraps));
    CHECK_EQ_UINT(6, LAY(cjk, "\xE6\x97\xA5\xE6\x9C\xAC\n\xE8\xAA\x9E\xE6\x97\xA5\n\xE6\x9C\xAC\xE8\xAA\x9E",
                         &style, breaks));
    CHECK(same_places(wraps, breaks, 6));
    gfx_api->font_destroy(cjk);
}

// string with a '|' at each place a line of it may break: where, after "a ", the line at the width of all before a
// place ends there, laid out as a line break there lays it out, and not at a break before it.
static const char *show_breaks(cog_gfx_font font, const char *string) {
    static char shown[256];
    char whole[128], start[128], broken[128];
    snprintf(whole, sizeof whole, "a %s", string);
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    size_t written = 0;
    for (const char *at = whole + 2, *next = at; *at; at = next) {
        if (at > whole + 2) {
            snprintf(start, sizeof start, "%.*s", (int)(at - whole), whole);
            snprintf(broken, sizeof broken, "%s\n%s", start, at);
            cog_gfx_text_style wrapped = style;
            wrapped.max_width = measure(font, start, &style).x;
            cog_gfx_text_glyph wraps[128], breaks[128];
            uint32_t count = LAY(font, whole, &wrapped, wraps);
            if (LAY(font, broken, &wrapped, breaks) == count && same_places(wraps, breaks, count))
                shown[written++] = '|';
        }
        cog_gfx_next_character(&next);
        memcpy(shown + written, at, (size_t)(next - at));
        written += (size_t)(next - at);
    }
    shown[written] = 0;
    return shown;
}

TEST(a_line_breaks_beside_a_chinese_or_japanese_character_but_before_no_closing_mark_and_after_no_opening_one) {
    // Characters the font lacks are laid out as its missing glyph.
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    CHECK_EQ_STR("造|成|1|点|伤|害。", show_breaks(font, "造成1点伤害。"));
    CHECK_EQ_STR("ユ|ニッ|ト|を|Denis|に", show_breaks(font, "ユニットをDenisに"));
    CHECK_EQ_STR("他|说：|“你|好”。|然|后", show_breaks(font, "他说：“你好”。然后"));
    CHECK_EQ_STR("说|明|——|没|有……|吧", show_breaks(font, "说明——没有……吧"));
    CHECK_EQ_STR("彼|は|「チョ|コ|レー|ト」|を|買っ|た", show_breaks(font, "彼は「チョコレート」を買った"));
    // Marks for vertical text, halfwidth katakana, and an ideograph past U+FFFF.
    CHECK_EQ_STR("中|︵中︶|中", show_breaks(font, "中︵中︶中"));
    CHECK_EQ_STR("ｶﾞｯ|ﾂ｡|｢ｱ｣", show_breaks(font, "ｶﾞｯﾂ｡｢ｱ｣"));
    CHECK_EQ_STR("中|𠀀|中", show_breaks(font, "中𠀀中"));
}

TEST(korean_breaks_at_its_spaces_alone_and_no_line_breaks_at_a_no_break_space) {
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    CHECK_EQ_STR("유닛(A)을 |빈 |칸에 |배치하고", show_breaks(font, "유닛(A)을 빈 칸에 배치하고"));
    CHECK_EQ_STR("well-known, |isn't |it?", show_breaks(font, "well-known, isn't it?"));
    CHECK_EQ_STR("价|格\u00A0中\u202F文", show_breaks(font, "价格\u00A0中\u202F文"));
    // A Korean word too wide for a line of its own breaks between its characters.
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    cog_gfx_text_style wrapped = style;
    wrapped.max_width = measure(font, "배치", &style).x;
    cog_gfx_text_glyph wraps[4], breaks[4];
    CHECK_EQ_UINT(4, LAY(font, "배치하고", &wrapped, wraps));
    CHECK_EQ_UINT(4, LAY(font, "배치\n하고", &wrapped, breaks));
    CHECK(same_places(wraps, breaks, 4));
}

TEST(word_width_is_the_widest_piece_no_line_breaks_and_a_text_wrapped_at_it_breaks_none) {
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    static const struct {
        const char *string, *widest, *broken;
    } cases[] = {
        {"造成1点伤害。", "害。", "造成\n1点\n伤\n害。"},
        {"ユニットをDenisに", "Denis", "ユニットを\nDenis\nに"},
        {"유닛을 배치하고", "배치하고", "유닛을 \n배치하고"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, cases[i].string, &style);
        float width = gfx_api->text_get_info(text).word_width;
        CHECK_EQ_FLOAT(measure(font, cases[i].widest, &style).x, width, 1e-4);
        cog_gfx_text_style wrapped = style;
        wrapped.max_width = width;
        cog_gfx_text_glyph wraps[32], breaks[32];
        uint32_t count = LAY(font, cases[i].string, &wrapped, wraps);
        CHECK_EQ_UINT(count, LAY(font, cases[i].broken, &wrapped, breaks));
        CHECK(same_places(wraps, breaks, count));
        // The same whatever max_width is, one that breaks its words included.
        for (float share = 0.5f; share <= 2; share *= 2) {
            wrapped.max_width = width * share;
            gfx_api->text_update(text, nullptr, &wrapped);
            CHECK_EQ_FLOAT(width, gfx_api->text_get_info(text).word_width, 1e-4);
        }
        gfx_api->text_destroy(text);
    }
}

TEST(trailing_spaces_widen_no_line_and_keep_their_places) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    CHECK_EQ_FLOAT(measure(font, "one", &style).x,
                   measure(font, "one   ", &style).x, 0);
    CHECK_EQ_FLOAT(measure(font, "one\ntwo", &style).x,
                   measure(font, "one   \ntwo", &style).x, 0);
    // Right-aligned and wrapped, the spaces a wrap leaves at a line's end leave it ending at max_width.
    cog_gfx_text_style right = {.size = 10, .max_width = measure(font, "one two", &style).x + 1,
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
    gfx_api->font_destroy(font);
}

// ---- alignment, line height and pivot, with no adapter

TEST(a_line_a_wrap_ends_aligns_by_its_own_width_not_by_the_start_of_the_word_that_wrapped) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    // "th" of "three" fits before the wrap, and is laid out again on the next line.
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    style.max_width = measure(font, "one two th", &style).x;
    for (int align = COG_GFX_TEXT_ALIGN_CENTER; align <= COG_GFX_TEXT_ALIGN_RIGHT; align++) {
        style.align = (cog_gfx_text_align)align;
        cog_gfx_text_glyph wraps[13], breaks[13];
        CHECK_EQ_UINT(13, LAY(font, "one two three", &style, wraps));
        CHECK_EQ_UINT(13, LAY(font, "one two \nthree", &style, breaks));
        CHECK(same_places(wraps, breaks, 13));
    }
    gfx_api->font_destroy(font);
}

TEST(centred_and_right_aligned_lines_sit_within_the_blocks_width) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    static const char text[] = "one\nlonger line";
    // The lines' own widths, unwrapped.
    cog_gfx_text_style unwrapped = {.size = 10};
    float widths[2] = {measure(font, "one", &unwrapped).x,
                       measure(font, "longer line", &unwrapped).x};
    for (int wraps = 0; wraps < 2; wraps++) {
        cog_gfx_text_style left = {.size = 10, .max_width = wraps ? 500 : 0, .pivot = top_left};
        cog_gfx_text_style centre = left, right = left;
        centre.align = COG_GFX_TEXT_ALIGN_CENTER;
        right.align = COG_GFX_TEXT_ALIGN_RIGHT;
        float block = measure(font, text, &left).x;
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
    gfx_api->font_destroy(font);
}

TEST(line_height_2_doubles_the_distance_between_baselines_and_the_blocks_height) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    float font_line_height = gfx_api->font_get_metrics(font).line_height * 10;
    cog_gfx_text_style single = {.size = 10, .pivot = top_left}, doubled = single;
    doubled.line_height = 2;
    cog_gfx_text_glyph near[3], far[3];
    CHECK_EQ_UINT(3, LAY(font, "A\nA\nA", &single, near));
    CHECK_EQ_UINT(3, LAY(font, "A\nA\nA", &doubled, far));
    for (int i = 1; i < 3; i++) {
        CHECK_EQ_FLOAT(-font_line_height, near[i].rect.y - near[i - 1].rect.y, 1e-4);
        CHECK_EQ_FLOAT(-2 * font_line_height, far[i].rect.y - far[i - 1].rect.y, 1e-4);
    }
    CHECK_EQ_FLOAT(3 * font_line_height, measure(font, "A\nA\nA", &single).y, 1e-4);
    CHECK_EQ_FLOAT(6 * font_line_height, measure(font, "A\nA\nA", &doubled).y, 1e-4);
    // Each line's box centres its font line: the first baseline lies half a font line lower.
    CHECK_EQ_FLOAT(near[0].rect.y - font_line_height / 2, far[0].rect.y, 1e-4);
    gfx_api->font_destroy(font);
}

TEST(pivot_0_0_centres_the_block_on_the_origin_and_0_minus_half_puts_its_bottom_centre_there) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    static const char text[] = "AV\nVA AV";
    cog_gfx_text_style corner = {.size = 10, .align = COG_GFX_TEXT_ALIGN_CENTER, .pivot = top_left};
    cog_gfx_text_style centre = corner, bottom = corner;
    centre.pivot = (cog_vec2){0, 0};
    bottom.pivot = (cog_vec2){0, -0.5f};
    cog_vec2 block = measure(font, text, &corner);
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
    CHECK(block.x == measure(font, text, &centre).x);
    CHECK(block.y == measure(font, text, &bottom).y);
    gfx_api->font_destroy(font);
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
        CHECK(on_design_pixel(measure(font, text, &style).y, 16, 48));
    }
    gfx_api->font_destroy(font);
}

// ---- glyph by glyph, with no adapter

TEST(byte_offsets_step_over_multibyte_characters_spaces_give_sprite_0_and_the_count_stops_at_max_glyphs) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_font cjk = FONT(noto_sans_sc, COG_GFX_FONT_SDF);
    gfx_api->font_set_fallback(font, cjk);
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
    CHECK_EQ_UINT(2, gfx_api->font_layout_text(font, text, &style, first, 2));
    CHECK(same_places(glyphs, first, 2));
    CHECK(first[0].byte_offset == 0 && first[1].byte_offset == 2);
    CHECK_EQ_UINT(0xABABABABu, first[2].byte_offset);
    CHECK_EQ_UINT(0, gfx_api->font_layout_text(font, text, &style, nullptr, 0));
    gfx_api->font_destroy(font);
    gfx_api->font_destroy(cjk);
}

TEST(font_0_gives_an_empty_block_and_no_glyphs_silently) {
    cog_gfx_text_style style = {.size = 32, .max_width = 100};
    cog_vec2 size = measure((cog_gfx_font){}, "Hello", &style);
    CHECK(size.x == 0 && size.y == 0);
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(0, LAY((cog_gfx_font){}, "Hello", &style, glyphs));
}

TEST(a_null_text_gives_no_glyphs_and_sets_the_last_error) {
    EXPECT_ERROR("gfx_api->font_layout_text: text is NULL");
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style style = {.size = 32};
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(0, LAY(font, nullptr, &style, glyphs));
    CHECK_EQ_STR("gfx_api->font_layout_text: text is NULL", core_api->get_last_error());
    gfx_api->font_destroy(font);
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
    measured.size = measure(gfx_api->font_get("cog:fonts/default"), hello, &size_32);
    return true;
}

TEST(hello_measured_from_a_background_job_is_its_five_advances_by_the_line_height_times_its_size) {
    cog_job job = core_api->job_run(measure_in_background, nullptr, 1, COG_JOB_BACKGROUND);
    core_api->job_wait(job);
    core_api->job_release(job);
    CHECK(measured.in_background);
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    float advances = 0;
    for (const char *c = hello; *c; c++) {
        float advance = advance_of(font, (uint32_t)*c);
        CHECK(advance > 0);
        advances += advance;
    }
    CHECK_EQ_FLOAT(advances * 32, measured.size.x, 1e-4);
    CHECK_EQ_FLOAT(gfx_api->font_get_metrics(font).line_height * 32, measured.size.y, 1e-4);
}

// ---- through cog/test.h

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
    into->size = measure(both.font, text, &style);
    into->count = LAY(both.font, text, &style, into->glyphs);
}

static bool lay_out_in_job(void *payload, uint32_t) {
    lay_out(payload);
    return true;
}

// Creates the font and, right after, lays the text out from a job and from the update itself.
static void update_creating_and_laying_out(void *) {
    if (both.done) return;
    both.font = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(lato), nullptr);
    cog_job job = core_api->job_run(lay_out_in_job, &both.job, 1, COG_JOB_HIGH);
    lay_out(&both.update);
    core_api->job_wait(job);
    core_api->job_release(job);
    both.done = true;
}

static void check_laid_out(void) {
    platform_api->on_update(update_creating_and_laying_out, nullptr);
    while (!both.done) CHECK(platform_api->test_step());
    platform_api->on_update(nullptr, nullptr);
    CHECK(both.update.count > 30);
    CHECK(both.update.size.x == 24 * 6 && both.update.size.y > 0);
    CHECK(both.job.size.x == both.update.size.x && both.job.size.y == both.update.size.y);
    CHECK_EQ_UINT(both.update.count, both.job.count);
    CHECK(memcmp(both.update.glyphs, both.job.glyphs, both.update.count * sizeof *both.update.glyphs) == 0);
    gfx_api->font_destroy(both.font);
}

static int body_laying_out(void *) {
    check_laid_out();
    return 0;
}

TEST_CHILD(lays_out_from_a_job_and_the_update) {
    test_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_laying_out, nullptr));
}

TEST(a_job_lays_text_out_as_the_update_does_right_after_the_fonts_create) {
    struct test_child child;
    SPAWN(lays_out_from_a_job_and_the_update, &child);
    check_child(&child);
}

// ---- texts as resources, with no adapter

TEST(a_text_refuses_a_null_string_or_style_and_a_stale_font_and_ignores_font_and_text_0_silently) {
    EXPECT_ERROR("gfx_api->text_create: string is NULL");
    EXPECT_ERROR("gfx_api->text_create: style is NULL");
    EXPECT_ERROR("is stale");
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    CHECK_EQ_UINT(0, gfx_api->text_create(core_api->new_resource_id(), (cog_gfx_font){}, "A", &size_32).id);
    CHECK_EQ_UINT(0, gfx_api->text_create(core_api->new_resource_id(), font, nullptr, &size_32).id);
    CHECK_EQ_STR("gfx_api->text_create: string is NULL", core_api->get_last_error());
    CHECK_EQ_UINT(0, gfx_api->text_create(core_api->new_resource_id(), font, "A", nullptr).id);
    CHECK_EQ_STR("gfx_api->text_create: style is NULL", core_api->get_last_error());
    cog_gfx_font stale = FONT(lato, COG_GFX_FONT_SDF);
    gfx_api->font_destroy(stale);
    CHECK_EQ_UINT(0, gfx_api->text_create(core_api->new_resource_id(), stale, "A", &size_32).id);
    CHECK(strstr(core_api->get_last_error(), "gfx_api->text_create: ") && strstr(core_api->get_last_error(), "is stale"));
    // Text 0 is ignored silently.
    gfx_api->text_update((cog_gfx_text){}, "A", &size_32);
    gfx_api->text_destroy((cog_gfx_text){});
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->text_get_state((cog_gfx_text){}));
    cog_gfx_text_info none = gfx_api->text_get_info((cog_gfx_text){});
    CHECK(!none.font.id && !none.string && !none.revision);
    // Created, it reads PENDING with no layout until the main thread lays it out.
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, "A", &size_32);
    CHECK(text.id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->text_get_state(text));
    bool settled;
    CHECK(!cog_gfx_text_hold_layout(text, "test", &settled));
    CHECK(!settled);
    gfx_api->text_destroy(text);
    // Destroyed, it is stale.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->text_get_state(text));
    CHECK(strstr(core_api->get_last_error(), "gfx_api->text_get_state: ") && strstr(core_api->get_last_error(), "is stale"));
    gfx_api->font_destroy(font);
}

// The first baseline of string laid out by font at style, down from its block's top: where a leading space sits.
static float baseline_of(cog_gfx_font font, const char *string, cog_gfx_text_style style) {
    char spaced[64] = " ";
    strcat(spaced, string);
    style.pivot = top_left;
    cog_gfx_text_glyph glyphs[64];
    test_check(LAY(font, spaced, &style, glyphs) > 0 && !glyphs[0].sprite.id, __FILE__, __LINE__,
               "a leading space is laid out");
    return -glyphs[0].rect.y;
}

TEST(a_texts_info_gives_its_size_unwrapped_size_widest_word_and_baseline_as_layout_gives_them_wrapped_and_not) {
    cog_gfx_font lato_font = FONT(lato, COG_GFX_FONT_SDF), pixel = FONT(proggy_clean, COG_GFX_FONT_PIXEL);
    // Kerned AV inside the widest word, letter spaced and a line and a half apart; and a pixel font off its pixels.
    static const char string[] = "a AVAVAVAV b\nkerned";
    const struct {
        cog_gfx_font font;
        cog_gfx_text_style style;
    } cases[] = {
        {lato_font, {.size = 10, .line_height = 1.5f, .letter_spacing = 0.05f, .pivot = {0.3f, 0.2f}}},
        {pixel, {.size = 48, .line_height = 1.37f, .letter_spacing = 0.13f}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_gfx_font font = cases[i].font;
        cog_gfx_text_style unwrapped = cases[i].style;
        cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, string, &unwrapped);
        cog_gfx_text_info info = gfx_api->text_get_info(text);
        CHECK_EQ_UINT(font.id, info.font.id);
        CHECK(!memcmp(&unwrapped, &info.style, sizeof unwrapped));
        CHECK_EQ_STR(string, info.string);
        // Unwrapped, the size is the unwrapped size: two lines, as wide as the first.
        cog_gfx_text_glyph glyphs[32];
        cog_vec2 first_line = measure(font, "a AVAVAVAV b", &unwrapped);
        CHECK(info.size.x == first_line.x && info.size.x == info.unwrapped_size.x);
        CHECK(info.size.y == info.unwrapped_size.y);
        CHECK_EQ_FLOAT(2 * first_line.y, info.size.y, 1e-4);
        // The widest word is the word laid out alone, exactly, so a max_width of it fits it on one line.
        CHECK(info.word_width == measure(font, "AVAVAVAV", &unwrapped).x);
        CHECK(info.word_width > measure(font, "kerned", &unwrapped).x);
        CHECK(info.baseline > 0);
        CHECK(info.baseline == baseline_of(font, string, unwrapped));
        // Wrapped at the widest word: each word on a line of its own, max_width wide; the rest as before.
        cog_gfx_text_style wrapped = unwrapped;
        wrapped.max_width = info.word_width;
        gfx_api->text_update(text, nullptr, &wrapped);
        cog_gfx_text_info at_width = gfx_api->text_get_info(text);
        CHECK(at_width.size.x == wrapped.max_width);
        static const char broken[] = "a \nAVAVAVAV \nb\nkerned";
        CHECK(at_width.size.y == measure(font, broken, &unwrapped).y);
        CHECK_EQ_FLOAT(4 * first_line.y, at_width.size.y, 1e-3);
        CHECK(at_width.unwrapped_size.x == info.unwrapped_size.x && at_width.unwrapped_size.y == info.unwrapped_size.y);
        CHECK(at_width.word_width == info.word_width && at_width.baseline == info.baseline);
        cog_gfx_text_style corner = wrapped, broken_corner = unwrapped;
        corner.pivot = broken_corner.pivot = top_left;
        cog_gfx_text_glyph breaks[32];
        CHECK_EQ_UINT(18, LAY(font, string, &corner, glyphs));
        CHECK_EQ_UINT(18, LAY(font, broken, &broken_corner, breaks));
        CHECK(same_places(glyphs, breaks, 18));
        gfx_api->text_destroy(text);
    }
    gfx_api->font_destroy(lato_font);
    gfx_api->font_destroy(pixel);
}

TEST(a_texts_revision_moves_at_each_change_of_its_string_or_style_and_at_nothing_else) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style wide = {.size = 32, .max_width = 400};
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, "Hello", &size_32);
    uint64_t revision = gfx_api->text_get_info(text).revision;
    CHECK(revision != 0);
    // Asked again, and given the same string and style, whole or by NULL, it keeps its revision.
    CHECK_EQ_UINT(revision, gfx_api->text_get_info(text).revision);
    gfx_api->text_update(text, "Hello", &size_32);
    gfx_api->text_update(text, "Hello", nullptr);
    gfx_api->text_update(text, nullptr, &size_32);
    gfx_api->text_update(text, nullptr, nullptr);
    CHECK_EQ_UINT(revision, gfx_api->text_get_info(text).revision);
    // Each change of the string or the style moves it.
    gfx_api->text_update(text, "World", nullptr);
    CHECK(gfx_api->text_get_info(text).revision > revision);
    revision = gfx_api->text_get_info(text).revision;
    gfx_api->text_update(text, nullptr, &wide);
    CHECK(gfx_api->text_get_info(text).revision > revision);
    revision = gfx_api->text_get_info(text).revision;
    gfx_api->text_update(text, "Hello", &size_32);
    CHECK(gfx_api->text_get_info(text).revision > revision);
    gfx_api->text_destroy(text);
    gfx_api->font_destroy(font);
}

TEST(a_null_string_keeps_the_texts_string_and_a_null_style_its_style_and_its_own_string_may_be_given_back) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style wide = {.size = 32, .max_width = 400};
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, "Hello", &size_32);
    gfx_api->text_update(text, "Hello world", nullptr);
    cog_gfx_text_info info = gfx_api->text_get_info(text);
    CHECK_EQ_STR("Hello world", info.string);
    CHECK(!memcmp(&size_32, &info.style, sizeof size_32));
    CHECK(info.size.x == measure(font, "Hello world", &size_32).x);
    gfx_api->text_update(text, nullptr, &wide);
    info = gfx_api->text_get_info(text);
    CHECK_EQ_STR("Hello world", info.string);
    CHECK(!memcmp(&wide, &info.style, sizeof wide));
    CHECK(info.size.x == 400);
    // Its own string, or a part of it, given back is copied before the one it replaces goes.
    gfx_api->text_update(text, info.string + 6, nullptr);
    info = gfx_api->text_get_info(text);
    CHECK_EQ_STR("world", info.string);
    gfx_api->text_update(text, info.string, &size_32);
    CHECK_EQ_STR("world", gfx_api->text_get_info(text).string);
    gfx_api->text_destroy(text);
    gfx_api->font_destroy(font);
}

// ---- markup

// The errors logged, counted instead of written, and the last of them.
static struct {
    cog_mutex lock;
    int count;
    char message[256];
} heard;

static void hear(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    core_api->mutex_lock(&heard.lock);
    heard.count++;
    snprintf(heard.message, sizeof heard.message, "%s", message);
    core_api->mutex_unlock(&heard.lock);
}

// Counts from 0, core forgetting what it logged this second, which it would not log again.
static void start_hearing(void) {
    cog_forget_logged_errors();
    heard.count = 0;
    core_api->on_log(hear, nullptr);
}

TEST(a_marked_space_and_backslash_lay_out_break_and_measure_as_the_characters_they_show_at_every_width) {
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    static const struct {
        const char *string, *shows;
        bool written; // whether it holds a marker shown as written, so that it logs
    } cases[] = {
        {"5\\_gold", "5\u00A0gold", false},
        {"a\\\\b", "a\\b", false},
        {"\\\\_ \\\\\\_x", "\\_ \\\u00A0x", false},
        {"造\\_成\\\\1", "造\u00A0成\\1", false},
        // A mark after a marker is kept on it.
        {"\\\\\u0301x\\_\u0301y", "\\\u0301x\u00A0\u0301y", false},
        // A word moved to the next line, laid out again, reads its markers again before one shown as written.
        {"aa b\\_\\\\\\i{x}c", "aa b\u00A0\\\\i{x}c", true},
        // Inside a marker shown as written none is read, a line breaking inside it included.
        {"aa 5\\_\\\\b \\i{a\\_b c\\\\}\\_dd\\_e", "aa 5\u00A0\\b \\i{a\\_b c\\\\}\u00A0dd\u00A0e", true},
    };
    start_hearing();
    int written = 0;
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_gfx_text_style plain = {.size = 10, .pivot = top_left}, marked = plain;
        marked.markup = true;
        written += cases[i].written;
        // As wide as ten characters down to less than one, where every word is broken, and laid out again, as it goes.
        for (float width = 0; width < 11; width += 0.5f) {
            plain.max_width = marked.max_width = width * advance_of(font, 'a') * 10;
            cog_gfx_text_glyph shown[64], expected[64];
            uint32_t count = LAY(font, cases[i].string, &marked, shown);
            CHECK_EQ_UINT(LAY(font, cases[i].shows, &plain, expected), count);
            CHECK(same_places(shown, expected, count));
            cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, cases[i].string, &marked);
            cog_gfx_text same = gfx_api->text_create(core_api->new_resource_id(), font, cases[i].shows, &plain);
            cog_gfx_text_info info = gfx_api->text_get_info(text), as = gfx_api->text_get_info(same);
            CHECK(info.size.x == as.size.x && info.size.y == as.size.y);
            CHECK(info.unwrapped_size.x == as.unwrapped_size.x && info.word_width == as.word_width);
            CHECK_EQ_STR(cases[i].string, info.string);
            gfx_api->text_destroy(text);
            gfx_api->text_destroy(same);
        }
    }
    // Each marker is one glyph, at its own offset.
    cog_gfx_text_glyph glyphs[8];
    cog_gfx_text_style style = {.size = 10, .markup = true};
    CHECK_EQ_UINT(6, LAY(font, "5\\_gold", &style, glyphs));
    static const uint32_t offsets[] = {0, 1, 3, 4, 5, 6};
    for (uint32_t i = 0; i < 6; i++) CHECK_EQ_UINT(offsets[i], glyphs[i].byte_offset);
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_INT(written, heard.count);
}

TEST(a_no_break_space_a_font_lacks_lays_out_as_its_space_with_no_line_broken_at_it_and_nothing_logged) {
    // Lato's subset has U+0020 and no U+00A0.
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_text_style plain = {.size = 10, .pivot = top_left}, marked = plain;
    marked.markup = true;
    start_hearing();
    cog_gfx_text_glyph spaced[5], shown[5];
    CHECK_EQ_UINT(5, LAY(font, "5 000", &plain, spaced));
    CHECK_EQ_UINT(5, LAY(font, "5\u00A0000", &plain, shown));
    CHECK(shown[1].sprite.id == 0 && same_places(spaced, shown, 5));
    CHECK_EQ_UINT(5, LAY(font, "5\\_000", &marked, shown));
    CHECK(shown[1].sprite.id == 0 && same_places(spaced, shown, 5));
    float width = measure(font, "5 000", &plain).x;
    CHECK_EQ_FLOAT(width, measure(font, "5\u00A0000", &plain).x, 0);
    CHECK_EQ_FLOAT(width, measure(font, "5\\_000", &marked).x, 0);
    CHECK_EQ_STR("5\u00A0000 |gold", show_breaks(font, "5\u00A0000 gold"));
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_INT(0, heard.count);
    gfx_api->font_destroy(font);
}

TEST(what_cannot_be_shown_lays_out_as_written_each_string_logging_one_error_however_often_it_is_measured_or_laid_out) {
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    static const struct {
        const char *string, *message;
    } cases[] = {
        {"5 \\i{fod} left",
         "\\i{fod} shows as written, since no icon is registered under its name, in the text \"5 \\i{fod} left\""},
        {"\\l{ja}名",
         "\\l{ja} shows as written, since no font is registered under its name, in the text \"\\l{ja}名\""},
        {"a\\q b", "\\q shows as written, since it starts no marker, in the text \"a\\q b\""},
        {"\\i{open", "\\i{ shows as written, since it has no closing brace, in the text \"\\i{open\""},
        {"\\i:food", "\\i shows as written, since it starts no marker, in the text \"\\i:food\""},
        {"end\\", "\\ shows as written, since it starts no marker, in the text \"end\\\""},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        const char *string = cases[i].string;
        cog_gfx_text_style plain = {.size = 10, .pivot = top_left}, marked = plain;
        marked.markup = true;
        start_hearing();
        cog_gfx_text_glyph shown[32], expected[32];
        for (int again = 0; again < 3; again++) {
            cog_forget_logged_errors();
            uint32_t count = LAY(font, string, &marked, shown);
            CHECK_EQ_UINT(LAY(font, string, &plain, expected), count);
            CHECK(same_places(shown, expected, count));
            for (uint32_t g = 0; g < count; g++) CHECK_EQ_UINT(expected[g].byte_offset, shown[g].byte_offset);
            // Measured, wrapped and not, by a text.
            marked.max_width = plain.max_width = (float)again * 20;
            CHECK(measure(font, string, &marked).y == measure(font, string, &plain).y);
        }
        CHECK_EQ_INT(1, heard.count);
        CHECK_EQ_STR(cases[i].message, heard.message);
    }
    // Measuring alone logs it too, and many strings each log their own.
    start_hearing();
    cog_gfx_text_style style = {.size = 10, .markup = true};
    for (int again = 0; again < 2; again++) {
        for (int i = 0; i < 40; i++) {
            cog_forget_logged_errors();
            char string[16];
            snprintf(string, sizeof string, "%d \\i{coin}", i);
            measure(font, string, &style);
        }
        CHECK_EQ_INT(40, heard.count);
    }
    core_api->on_log(nullptr, nullptr);
}

TEST(without_markup_or_under_a_mask_no_marker_is_read_and_nothing_is_logged) {
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    static const char string[] = "\\\\ \\_{}\\i{food}\\l{}\\";
    constexpr uint32_t length = sizeof string - 1;
    start_hearing();
    cog_gfx_text_style style = {.size = 10, .pivot = top_left};
    // Every byte is a character, each advance after the one before.
    cog_gfx_text_glyph glyphs[32];
    CHECK_EQ_UINT(length, LAY(font, string, &style, glyphs));
    for (uint32_t i = 0; i < length; i++) CHECK_EQ_UINT(i, glyphs[i].byte_offset);
    CHECK_EQ_FLOAT((float)length * advance_of(font, 'a') * 10, measure(font, string, &style).x, 1e-3);
    // Under a mask markup changes nothing: a mask glyph for each.
    style.mask = '*';
    cog_gfx_text_style marked = style;
    marked.markup = true;
    cog_gfx_text_glyph masked[32];
    CHECK_EQ_UINT(length, LAY(font, string, &style, glyphs));
    CHECK_EQ_UINT(length, LAY(font, string, &marked, masked));
    CHECK(same_places(glyphs, masked, length));
    for (uint32_t i = 0; i < length; i++) {
        CHECK_EQ_UINT(glyphs[0].sprite.id, masked[i].sprite.id);
        CHECK_EQ_UINT(i, masked[i].byte_offset);
    }
    CHECK(measure(font, string, &style).x == measure(font, string, &marked).x);
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_INT(0, heard.count);
}

TEST(a_change_of_markup_moves_a_texts_revision_and_measures_it_again_and_the_styles_padding_does_not) {
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_text_style style;
    memset(&style, 0xFF, sizeof style);
    style.size = 10, style.max_width = 0, style.align = COG_GFX_TEXT_ALIGN_LEFT, style.line_height = 0;
    style.letter_spacing = 0, style.pivot = (cog_vec2){}, style.mask = 0, style.markup = false;
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, "a\\\\b", &style);
    cog_gfx_text_info plain = gfx_api->text_get_info(text);
    cog_gfx_text_style same = {.size = 10};
    gfx_api->text_update(text, nullptr, &same);
    CHECK_EQ_UINT(plain.revision, gfx_api->text_get_info(text).revision);
    same.markup = true;
    gfx_api->text_update(text, nullptr, &same);
    cog_gfx_text_info marked = gfx_api->text_get_info(text);
    CHECK(marked.revision > plain.revision);
    CHECK_EQ_FLOAT(plain.size.x * 3 / 4, marked.size.x, 1e-4);
    gfx_api->text_destroy(text);
}

// ---- texts as resources, through cog/test.h

static const unsigned char noto_sans_sc_for_texts[] = {
#embed "../../../vendor/test_fonts/NotoSansSC-Subset.otf"
};

// Whether every glyph of layout drawing one reads READY.
static bool glyphs_ready(const cog_gfx_text_layout *layout) {
    for (uint32_t i = 0; i < layout->count; i++) {
        cog_gfx_sprite sprite = layout->glyphs[i].sprite;
        if (sprite.id && gfx_api->sprite_get_state(sprite) != COG_RESOURCE_READY) return false;
    }
    return true;
}

// Checks text's whole layout, held, against gfx_api->font_layout_text's for font, string and style: the same glyphs,
// in the same places, of the generation given.
static void check_layout(cog_gfx_text text, cog_gfx_font font, const char *string, const cog_gfx_text_style *style,
                         uint64_t generation) {
    bool settled;
    const cog_gfx_text_layout *layout = cog_gfx_text_hold_layout(text, "test", &settled);
    CHECK(layout != nullptr);
    cog_gfx_text_glyph expected[64];
    uint32_t count = LAY(font, string, style, expected);
    bool same = layout->count == count && layout->font.id == font.id && layout->generation == generation &&
                !memcmp(layout->glyphs, expected, count * sizeof *expected);
    cog_gfx_text_layout_drop(layout);
    CHECK(same);
    CHECK(count > 0);
}

// The text laid out first, and the update after, which needs glyphs of its own: the CJK ones from the fallback.
static const char first[] = "Kerned AV", second[] = "VA \xE6\x97\xA5\xE6\x9C\xAC wrapped";
static const cog_gfx_text_style first_style = {.size = 24},
                                second_style = {.size = 20, .max_width = 80, .align = COG_GFX_TEXT_ALIGN_RIGHT};

static void check_ready_and_updated(void) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_font cjk = FONT(noto_sans_sc_for_texts, COG_GFX_FONT_SDF);
    gfx_api->font_set_fallback(font, cjk);
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, first, &first_style);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->text_get_state(text));
    // READY once every glyph is uploaded, and never before.
    while (gfx_api->text_get_state(text) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->text_get_state(text));
    bool settled;
    const cog_gfx_text_layout *layout = cog_gfx_text_hold_layout(text, "test", &settled);
    CHECK(layout && settled && glyphs_ready(layout));
    cog_gfx_text_layout_drop(layout);
    check_layout(text, font, first, &first_style, 1);

    // Updated, it keeps the layout before, READY, until the new one is whole, its glyphs every one uploaded.
    gfx_api->text_update(text, second, &second_style);
    for (settled = false; !settled;) {
        layout = cog_gfx_text_hold_layout(text, "test", &settled);
        CHECK(layout != nullptr);
        bool kept = layout->generation == 1 && !settled, whole = layout->generation == 2 && glyphs_ready(layout);
        cog_gfx_text_layout_drop(layout);
        CHECK(kept || whole);
        CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->text_get_state(text));
        if (!settled) CHECK(platform_api->test_step());
    }
    check_layout(text, font, second, &second_style, 2);
    // The same string and style again lay out nothing more.
    gfx_api->text_update(text, second, &second_style);
    layout = cog_gfx_text_hold_layout(text, "test", &settled);
    CHECK(layout && settled && layout->generation == 2);
    cog_gfx_text_layout_drop(layout);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    check_layout(text, font, second, &second_style, 2);
    gfx_api->text_destroy(text);
    gfx_api->font_destroy(font);
    gfx_api->font_destroy(cjk);
}

static int body_ready_and_updated(void *) {
    check_ready_and_updated();
    return 0;
}

TEST_CHILD(texts_ready_and_update) {
    test_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0,
                 cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_ready_and_updated, nullptr));
}

TEST(a_text_reads_ready_once_its_glyphs_are_uploaded_laid_out_as_layout_text_lays_it_out_and_keeps_it_until_an_update_is_whole) {
    struct test_child child;
    SPAWN(texts_ready_and_update, &child);
    check_child(&child);
}

// Steps until text's layout is whole.
static void settle_layout(cog_gfx_text text) {
    bool settled = false;
    while (!settled) {
        cog_gfx_text_layout_drop(cog_gfx_text_hold_layout(text, "test", &settled));
        if (!settled) CHECK(platform_api->test_step());
    }
}

// Whether each glyph of layout holds its sprite's place in its atlas, one that draws nothing none.
static bool holds_places(const cog_gfx_text_layout *layout) {
    for (uint32_t i = 0; i < layout->count; i++) {
        cog_gfx_sprite sprite = layout->glyphs[i].sprite;
        cog_gfx_sprite_info info = {};
        if (sprite.id) info = gfx_api->sprite_get_info(sprite);
        cog_gfx_glyph_place place = layout->glyph_places[i];
        if (memcmp(&place.uv, &info.uv, sizeof place.uv) || place.layer != info.layer) return false;
        if (sprite.id && !place.uv.w) return false;
    }
    return true;
}

static void check_holding_places(void) {
    cog_gfx_font font = FONT(lato, COG_GFX_FONT_SDF), cjk = FONT(noto_sans_sc_for_texts, COG_GFX_FONT_SDF);
    gfx_api->font_set_fallback(font, cjk);
    // The first has its glyphs, a fallback's among them, uploaded, and the second is laid out over them.
    cog_gfx_text before = gfx_api->text_create(core_api->new_resource_id(), font, second, &second_style);
    settle_layout(before);
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, second, &second_style);
    settle_layout(text);
    bool settled;
    const cog_gfx_text_layout *layout = cog_gfx_text_hold_layout(text, "test", &settled);
    CHECK(layout && layout->count && holds_places(layout));
    CHECK(!cog_gfx_text_layout_pending(layout));
    // A loss takes the glyphs, not their places: pending until each is back, which on one thread may be the same step.
    uint64_t losses = cog_gfx_losses_get();
    platform_api->test_lose_device();
    while (cog_gfx_losses_get() == losses) CHECK(platform_api->test_step());
    while (!glyphs_ready(layout)) {
        CHECK(cog_gfx_text_layout_pending(layout));
        CHECK(platform_api->test_step());
    }
    CHECK(!cog_gfx_text_layout_pending(layout));
    CHECK(glyphs_ready(layout) && holds_places(layout));
    cog_gfx_text_layout_drop(layout);
}

static int body_holding_places(void *) {
    check_holding_places();
    return 0;
}

TEST_CHILD(texts_hold_places) {
    test_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_holding_places, nullptr));
}

TEST(a_text_over_uploaded_glyphs_holds_their_places_and_is_pending_again_after_a_loss_until_they_are_back) {
    struct test_child child;
    SPAWN(texts_hold_places, &child);
    check_child(&child);
}

// A text drawn, measured, wrapped anew and made again logs its string's mistake once, and another string its own.
static void check_logged_once(void) {
    start_hearing();
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_text_style style = {.size = 10, .markup = true};
    for (int again = 0; again < 2; again++) {
        cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, "a \\i{fod} b", &style);
        for (int width = 0; width < 3; width++) {
            cog_gfx_text_style wrapped = style;
            wrapped.max_width = (float)width * 20;
            gfx_api->text_update(text, nullptr, &wrapped);
            cog_forget_logged_errors();
            settle_layout(text);
            cog_forget_logged_errors();
            gfx_api->text_get_info(text);
        }
        CHECK_EQ_INT(1 + again, heard.count);
        gfx_api->text_update(text, again ? "c \\i{fod}" : "b \\i{fod}", nullptr);
        settle_layout(text);
        CHECK_EQ_INT(2 + again, heard.count);
        gfx_api->text_destroy(text);
    }
    core_api->on_log(nullptr, nullptr);
}

static int body_logged_once(void *) {
    check_logged_once();
    return 0;
}

TEST_CHILD(texts_log_once) {
    test_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_logged_once, nullptr));
}

TEST(a_text_drawn_measured_wrapped_and_made_again_logs_its_strings_mistake_once) {
    struct test_child child;
    SPAWN(texts_log_once, &child);
    check_child(&child);
}

// A text's info read by a background job's item, and whether it ran as one.
static struct {
    cog_gfx_text text;
    cog_gfx_text_info info;
    bool in_background;
} read_info;

static bool read_info_in_background(void *, uint32_t) {
    read_info.in_background = cog_job_in_background_item();
    read_info.info = gfx_api->text_get_info(read_info.text);
    return true;
}

// text's info, read from a background job.
static cog_gfx_text_info info_from_a_job(cog_gfx_text text) {
    read_info.text = text;
    read_info.in_background = false;
    run_job(read_info_in_background, nullptr, 1);
    test_check(read_info.in_background, __FILE__, __LINE__, "the job's item ran in the background");
    return read_info.info;
}

// Whether info holds the string and style asked for, and measures nothing.
static bool measures_nothing(cog_gfx_text_info info) {
    return !strcmp(info.string, first) && !memcmp(&info.style, &first_style, sizeof first_style) && info.revision &&
           !info.size.x && !info.size.y && !info.unwrapped_size.x && !info.unwrapped_size.y && !info.word_width &&
           !info.baseline;
}

static void check_font_loading(void) {
    serve(FILES(BINARY("fonts/lato.ttf", lato)), true);
    cog_gfx_font font = gfx_api->font_get("fonts/lato.ttf");
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->font_get_state(font));
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, first, &first_style);
    CHECK(text.id != 0);
    // Pending, with no error, while the font's file is held, measuring 0 on any thread.
    while (!held_count()) CHECK(platform_api->test_step());
    for (int i = 0; i < 4; i++) {
        CHECK(platform_api->test_step());
        CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->text_get_state(text));
        CHECK(measures_nothing(gfx_api->text_get_info(text)));
        CHECK(measures_nothing(info_from_a_job(text)));
    }
    answer_held();
    while (gfx_api->font_get_state(font) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    // Measured once the font is READY, before the text is laid out, the same on any thread.
    cog_gfx_text_info from_a_job = info_from_a_job(text), here = gfx_api->text_get_info(text);
    CHECK(here.size.x > 0 && here.size.y > 0 && here.word_width > 0 && here.baseline > 0);
    CHECK(from_a_job.size.x == here.size.x && from_a_job.size.y == here.size.y &&
          from_a_job.unwrapped_size.x == here.unwrapped_size.x &&
          from_a_job.unwrapped_size.y == here.unwrapped_size.y && from_a_job.word_width == here.word_width && from_a_job.baseline == here.baseline &&
          from_a_job.revision == here.revision && from_a_job.string == here.string);
    cog_vec2 measured = measure(font, first, &first_style);
    CHECK(here.size.x == measured.x && here.size.y == measured.y);
    while (gfx_api->text_get_state(text) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->font_get_state(font));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->text_get_state(text));
    check_layout(text, font, first, &first_style, 1);
    gfx_api->text_destroy(text);
}

static int body_font_loading(void *) {
    check_font_loading();
    return 0;
}

TEST_CHILD(texts_wait_for_their_font) {
    test_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_font_loading, nullptr));
}

TEST(a_text_over_a_font_id_still_loading_is_no_error_measures_0_on_any_thread_and_reads_ready_and_measured_after_it_loads) {
    struct test_child child;
    SPAWN(texts_wait_for_their_font, &child);
    check_child(&child);
}

// What a background job's items asked of a text, and whether they ran as background items.
static struct {
    cog_gfx_font font;
    cog_gfx_text text;
    bool in_background;
} asked;

static bool create_in_background(void *, uint32_t) {
    asked.in_background = cog_job_in_background_item();
    asked.text = gfx_api->text_create(core_api->new_resource_id(), asked.font, first, &first_style);
    return true;
}

static bool update_in_background(void *, uint32_t) {
    asked.in_background = cog_job_in_background_item();
    gfx_api->text_update(asked.text, second, &second_style);
    return true;
}

// Whether text's whole layout is of the generation given, and whether it is settled.
static bool held_generation(cog_gfx_text text, uint64_t generation, bool *settled) {
    const cog_gfx_text_layout *layout = cog_gfx_text_hold_layout(text, "test", settled);
    bool same = layout ? layout->generation == generation : generation == 0;
    cog_gfx_text_layout_drop(layout);
    return same;
}

static void check_from_a_job(void) {
    asked.font = FONT(lato, COG_GFX_FONT_SDF);
    cog_gfx_font cjk = FONT(noto_sans_sc_for_texts, COG_GFX_FONT_SDF);
    gfx_api->font_set_fallback(asked.font, cjk);
    // Created from a job, it waits for the main thread, which lays it out at the next step.
    run_job(create_in_background, nullptr, 1);
    CHECK(asked.in_background && asked.text.id);
    bool settled;
    CHECK(held_generation(asked.text, 0, &settled));
    CHECK(!settled);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->text_get_state(asked.text));
    while (gfx_api->text_get_state(asked.text) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    check_layout(asked.text, asked.font, first, &first_style, 1);
    // Updated from a job, it keeps its layout until the main thread has laid out the new one and made it whole.
    asked.in_background = false;
    run_job(update_in_background, nullptr, 1);
    CHECK(asked.in_background);
    CHECK(held_generation(asked.text, 1, &settled));
    CHECK(!settled);
    while (!settled) {
        CHECK(platform_api->test_step());
        held_generation(asked.text, 2, &settled);
    }
    check_layout(asked.text, asked.font, second, &second_style, 2);
    gfx_api->text_destroy(asked.text);
    gfx_api->font_destroy(asked.font);
    gfx_api->font_destroy(cjk);
}

static int body_from_a_job(void *) {
    check_from_a_job();
    return 0;
}

TEST_CHILD(texts_from_a_job) {
    test_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_from_a_job, nullptr));
}

TEST(a_text_created_and_updated_from_a_background_job_is_laid_out_on_the_main_thread) {
    struct test_child child;
    SPAWN(texts_from_a_job, &child);
    check_child(&child);
}
