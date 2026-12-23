// Carets (api.md, Fonts; architecture.md, Graphics, Fonts): a character is a code point with the combining marks after
// it, laid out together with letter spacing after the last, and no caret place between them. Through cog/test.h, on a
// ready text of the default font, monospaced: carets at the pen between characters, a line high, on their lines;
// gfx_api->text_get_offset_at giving each place back from its caret and a line's last past its end; each line's first
// and last offsets and index, wrapped, broken at '\n', inside a word and beside an ideograph, a mark kept with its code
// point; and all at the text's origin before it is ready, while an update keeps answering on the layout drawn; a
// composition drawn and answering inserted in the text, which its info never holds. A masked text of characters the
// font lacks: a mask glyph for each, a line break's included, measured as the mask's, its carets and string the real
// string's, logging nothing. A text with markup: a caret before and after each marker, none inside it, and a composition
// set inside one drawn before it.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

// e and U+0301, its acute accent, then x.
static const char accented[] = "e\xCC\x81x";

// ---- characters, with no adapter

TEST(a_combining_mark_is_kept_on_the_code_point_before_it_but_a_control_characters) {
    const char *at = accented;
    CHECK_EQ_UINT('e', cog_gfx_next_character(&at));
    CHECK_EQ_UINT(3, at - accented);
    CHECK_EQ_UINT('x', cog_gfx_next_character(&at));
    CHECK_EQ_UINT(0, *at);
    // A mark after a line break, or starting the text, is a character of its own, keeping the marks after it.
    static const char alone[] = "\n\xCC\x81\xCC\x81y";
    at = alone;
    CHECK_EQ_UINT('\n', cog_gfx_next_character(&at));
    CHECK_EQ_UINT(0x301, cog_gfx_next_character(&at));
    CHECK_EQ_UINT(5, at - alone);
}

TEST(a_mark_is_laid_out_after_its_code_point_and_letter_spacing_follows_the_last) {
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    const cog_gfx_face *face = cog_gfx_font_get_face(font).face;
    float mark = cog_gfx_face_advance(face, cog_gfx_face_glyph_index(face, 0x301));
    cog_gfx_text_style style = {.size = 10, .letter_spacing = 0.25f, .pivot = {-0.5f, 0.5f}};
    cog_gfx_text_glyph glyphs[3], plain[2];
    CHECK_EQ_UINT(3, gfx_api->font_layout_text(font, accented, &style, glyphs, 3));
    CHECK_EQ_UINT(0, glyphs[0].byte_offset);
    CHECK_EQ_UINT(1, glyphs[1].byte_offset);
    CHECK_EQ_UINT(3, glyphs[2].byte_offset);
    // x stands where it would after e alone, moved by the mark's advance, the missing glyph's here: spaced once.
    CHECK_EQ_UINT(2, gfx_api->font_layout_text(font, "ex", &style, plain, 2));
    CHECK(mark > 0);
    CHECK_EQ_FLOAT(plain[1].rect.x + mark * 10, glyphs[2].rect.x, 1e-4);
}

// ---- carets on a text, through cog/test.h

// The default font's advance and line height, in ems.
static float advance, line_height;

// A text of string at style with the default font, once READY.
static cog_gfx_text ready_text(const char *string, const cog_gfx_text_style *style) {
    cog_gfx_text text =
        gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), string, style);
    while (gfx_api->text_get_state(text) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) break;
    test_check(gfx_api->text_get_state(text) == COG_RESOURCE_READY, __FILE__, __LINE__, "the text is READY");
    return text;
}

// Size 10, its block's top left on the origin, and max_width that of five characters: "one two six" wraps after each
// word, its lines "one ", "two " and "six".
static cog_gfx_text_style three_lines(void) {
    return (cog_gfx_text_style){.size = 10, .max_width = 5 * advance * 10, .pivot = {-0.5f, 0.5f}};
}
static const char words[] = "one two six";

static void check_carets_between_glyphs(void) {
    cog_gfx_text_style style = three_lines();
    cog_gfx_text text = ready_text(words, &style);
    // Place by place: 4 on each line, a trailing space's included, and the text's end on the last.
    for (uint32_t offset = 0; offset <= 11; offset++) {
        uint32_t line = offset / 4, column = offset % 4;
        cog_rect caret = gfx_api->text_get_caret(text, offset);
        CHECK_EQ_FLOAT((float)column * advance * 10, caret.x, 1e-4);
        CHECK_EQ_FLOAT(-(float)(line + 1) * line_height * 10, caret.y, 1e-4);
        CHECK_EQ_FLOAT(0, caret.w, 0);
        CHECK_EQ_FLOAT(line_height * 10, caret.h, 1e-4);
    }
    // Past the end is the end.
    cog_rect end = gfx_api->text_get_caret(text, 11), past = gfx_api->text_get_caret(text, 1000);
    CHECK(!memcmp(&end, &past, sizeof end));
    // Centred on the origin, they move with the block.
    cog_gfx_text_style centred = style;
    centred.pivot = (cog_vec2){};
    cog_gfx_text moved = ready_text(words, &centred);
    cog_rect first = gfx_api->text_get_caret(moved, 0);
    CHECK_EQ_FLOAT(-style.max_width / 2, first.x, 1e-4);
    CHECK_EQ_FLOAT(1.5f * line_height * 10 - line_height * 10, first.y, 1e-4);
    gfx_api->text_destroy(moved);
    gfx_api->text_destroy(text);
}

static void check_offsets_round_trip(void) {
    cog_gfx_text_style style = three_lines();
    cog_gfx_text text = ready_text(words, &style);
    for (uint32_t offset = 0; offset <= 11; offset++) {
        cog_rect caret = gfx_api->text_get_caret(text, offset);
        CHECK_EQ_UINT(offset, gfx_api->text_get_offset_at(text, (cog_vec2){caret.x, caret.y + caret.h / 2}));
        // A little either side of it is still nearest it.
        float nudge = advance * 10 / 3;
        CHECK_EQ_UINT(offset, gfx_api->text_get_offset_at(text, (cog_vec2){caret.x - nudge, caret.y + 1}));
        CHECK_EQ_UINT(offset, gfx_api->text_get_offset_at(text, (cog_vec2){caret.x + nudge, caret.y + caret.h - 1}));
    }
    // Past a line's end is its end: before its trailing space, and the text's end on the last.
    float height = line_height * 10;
    CHECK_EQ_UINT(3, gfx_api->text_get_offset_at(text, (cog_vec2){1000, -height / 2}));
    CHECK_EQ_UINT(7, gfx_api->text_get_offset_at(text, (cog_vec2){1000, -1.5f * height}));
    CHECK_EQ_UINT(11, gfx_api->text_get_offset_at(text, (cog_vec2){1000, -2.5f * height}));
    // Before a line's start is its start; above the block is its first line, below it its last.
    CHECK_EQ_UINT(4, gfx_api->text_get_offset_at(text, (cog_vec2){-1000, -1.5f * height}));
    CHECK_EQ_UINT(1, gfx_api->text_get_offset_at(text, (cog_vec2){advance * 10, 1000}));
    CHECK_EQ_UINT(9, gfx_api->text_get_offset_at(text, (cog_vec2){advance * 10, -1000}));
    gfx_api->text_destroy(text);
}

static void check_no_place_inside_a_character(void) {
    cog_gfx_text_style style = {.size = 10, .pivot = {-0.5f, 0.5f}};
    cog_gfx_text text = ready_text(accented, &style);
    // Offsets inside e and its mark stand for e's start.
    cog_rect at_e = gfx_api->text_get_caret(text, 0);
    for (uint32_t offset = 1; offset <= 2; offset++) {
        cog_rect inside = gfx_api->text_get_caret(text, offset);
        CHECK(!memcmp(&at_e, &inside, sizeof at_e));
    }
    // Across the line, every point gives e's start, x's, or the end.
    cog_rect at_x = gfx_api->text_get_caret(text, 3), end = gfx_api->text_get_caret(text, 4);
    CHECK(at_x.x > at_e.x && end.x > at_x.x);
    for (float at = -10; at < end.x + 10; at += 0.25f) {
        uint32_t offset = gfx_api->text_get_offset_at(text, (cog_vec2){at, -5});
        CHECK(offset == 0 || offset == 3 || offset == 4);
    }
    CHECK_EQ_UINT(3, gfx_api->text_get_offset_at(text, (cog_vec2){at_x.x, -5}));
    cog_gfx_text_line line = gfx_api->text_get_line(text, 1);
    CHECK_EQ_UINT(0, line.first);
    CHECK_EQ_UINT(4, line.last);
    gfx_api->text_destroy(text);
}

// Checks text's line holding offset.
static bool line_is(cog_gfx_text text, uint32_t offset, uint32_t first, uint32_t last, uint32_t index) {
    cog_gfx_text_line line = gfx_api->text_get_line(text, offset);
    return line.first == first && line.last == last && line.index == index;
}

static void check_lines(void) {
    cog_gfx_text_style style = three_lines();
    cog_gfx_text text = ready_text(words, &style);
    for (uint32_t offset = 0; offset <= 11; offset++)
        CHECK(line_is(text, offset, offset / 4 * 4, offset / 4 * 4 + 3, offset / 4));
    CHECK(line_is(text, 1000, 8, 11, 2));
    // Two spaces a wrap leaves: the line's last is before the second.
    cog_gfx_text spaced = ready_text("one  two", &style);
    CHECK(line_is(spaced, 0, 0, 4, 0));
    CHECK(line_is(spaced, 5, 5, 8, 1));
    gfx_api->text_destroy(spaced);
    // Broken at '\n': a line's last is its line break, and one the text ends with starts an empty last line.
    cog_gfx_text_style unwrapped = {.size = 10, .pivot = {-0.5f, 0.5f}};
    cog_gfx_text broken = ready_text("ab\ncd\n", &unwrapped);
    for (uint32_t offset = 0; offset <= 2; offset++) CHECK(line_is(broken, offset, 0, 2, 0));
    for (uint32_t offset = 3; offset <= 5; offset++) CHECK(line_is(broken, offset, 3, 5, 1));
    CHECK(line_is(broken, 6, 6, 6, 2));
    cog_rect empty = gfx_api->text_get_caret(broken, 6);
    CHECK_EQ_FLOAT(0, empty.x, 1e-4);
    CHECK_EQ_FLOAT(-3 * line_height * 10, empty.y, 1e-4);
    CHECK_EQ_FLOAT(2 * advance * 10, gfx_api->text_get_caret(broken, 2).x, 1e-4);
    // Right aligned, an empty line's caret stands at the block's right.
    cog_gfx_text_style right = unwrapped;
    right.align = COG_GFX_TEXT_ALIGN_RIGHT;
    cog_gfx_text aligned = ready_text("abc\n", &right);
    CHECK_EQ_FLOAT(3 * advance * 10, gfx_api->text_get_caret(aligned, 4).x, 1e-4);
    CHECK_EQ_FLOAT(0, gfx_api->text_get_caret(aligned, 0).x, 1e-4);
    gfx_api->text_destroy(aligned);
    gfx_api->text_destroy(broken);
    gfx_api->text_destroy(text);
}

// Checks text's caret at offset, on line at column, size 10, and that a point on it gives offset back.
static void check_caret(cog_gfx_text text, uint32_t offset, uint32_t line, uint32_t column) {
    cog_rect caret = gfx_api->text_get_caret(text, offset);
    CHECK_EQ_FLOAT((float)column * advance * 10, caret.x, 1e-4);
    CHECK_EQ_FLOAT(-(float)(line + 1) * line_height * 10, caret.y, 1e-4);
    CHECK_EQ_UINT(offset, gfx_api->text_get_offset_at(text, (cog_vec2){caret.x, caret.y + caret.h / 2}));
}

// A word too wide for its line, broken between characters: "abcdefgh" at three characters' width is "abc", "def" and
// "gh", and "abe" with e's accent at three is "ab" and the accented e, its mark kept with it.
static void check_a_break_inside_a_word(void) {
    cog_gfx_text_style style = {.size = 10, .max_width = 3 * advance * 10, .pivot = {-0.5f, 0.5f}};
    cog_gfx_text text = ready_text("abcdefgh", &style);
    float height = line_height * 10;
    // A broken line's last is after its last character: the offset the next starts at, whose caret is there.
    CHECK(line_is(text, 0, 0, 3, 0));
    CHECK(line_is(text, 3, 3, 6, 1));
    CHECK(line_is(text, 6, 6, 8, 2));
    for (uint32_t offset = 0; offset <= 8; offset++) {
        uint32_t line = offset / 3, column = offset % 3;
        if (offset == 8) line = 2, column = 2;
        check_caret(text, offset, line, column);
    }
    // Past a broken line's end gives the next line's first.
    CHECK_EQ_UINT(3, gfx_api->text_get_offset_at(text, (cog_vec2){1000, -height / 2}));
    CHECK_EQ_UINT(6, gfx_api->text_get_offset_at(text, (cog_vec2){1000, -1.5f * height}));
    gfx_api->text_destroy(text);

    // e and its mark, too wide after "ab", go on to the next line together, with no caret place between them.
    static const char broken_mark[] = "abe\xCC\x81";
    cog_gfx_text accent = ready_text(broken_mark, &style);
    CHECK(line_is(accent, 0, 0, 2, 0));
    CHECK(line_is(accent, 2, 2, 5, 1));
    CHECK(line_is(accent, 3, 2, 5, 1));
    for (float at = -10; at < 4 * advance * 10; at += 0.25f) {
        uint32_t offset = gfx_api->text_get_offset_at(accent, (cog_vec2){at, -1.5f * height});
        CHECK(offset == 2 || offset == 5);
    }
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(4, gfx_api->font_layout_text(gfx_api->font_get("cog:fonts/default"), broken_mark, &style, glyphs, 4));
    CHECK_EQ_UINT(3, glyphs[3].byte_offset);
    CHECK(glyphs[3].rect.y < -height && glyphs[3].rect.x < 2 * advance * 10);
    gfx_api->text_destroy(accent);
}

// "中文a。b" at three characters' width: "中文a" would leave its full stop to start a line, so "a。b", with no break
// in it, goes on to the next whole, and the line it leaves ends as one broken inside a word does.
static void check_a_break_beside_an_ideograph(void) {
    cog_gfx_text_style style = {.size = 10, .max_width = 3 * advance * 10, .pivot = {-0.5f, 0.5f}};
    cog_gfx_text text = ready_text("中文a。b", &style);
    static const uint32_t offsets[] = {0, 3, 6, 7, 10, 11};
    CHECK(line_is(text, 0, 0, 6, 0));
    CHECK(line_is(text, 3, 0, 6, 0));
    CHECK(line_is(text, 6, 6, 11, 1));
    for (uint32_t i = 0; i < 6; i++) check_caret(text, offsets[i], i < 2 ? 0 : 1, i < 2 ? i : i - 2);
    // Past the first line's end gives the next line's first.
    CHECK_EQ_UINT(6, gfx_api->text_get_offset_at(text, (cog_vec2){1000, -line_height * 10 / 2}));
    gfx_api->text_destroy(text);
}

static void check_before_ready(void) {
    // Text 0 answers all 0, silently.
    cog_rect none = gfx_api->text_get_caret((cog_gfx_text){}, 3);
    CHECK(!none.x && !none.y && !none.w && !none.h);
    CHECK_EQ_UINT(0, gfx_api->text_get_offset_at((cog_gfx_text){}, (cog_vec2){5, 5}));
    CHECK(line_is((cog_gfx_text){}, 3, 0, 0, 0));
    // Before its first layout, the caret is at the text's origin.
    cog_gfx_text_style style = three_lines();
    cog_gfx_text text =
        gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), words, &style);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->text_get_state(text));
    cog_rect caret = gfx_api->text_get_caret(text, 5);
    CHECK(!caret.x && !caret.y && !caret.w && !caret.h);
    CHECK_EQ_UINT(0, gfx_api->text_get_offset_at(text, (cog_vec2){1000, -1000}));
    CHECK(line_is(text, 5, 0, 0, 0));
    while (gfx_api->text_get_state(text) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK(line_is(text, 5, 4, 7, 1));
    // Updated, it answers on the layout it draws until the new one is whole.
    gfx_api->text_update(text, "one", nullptr);
    CHECK(line_is(text, 5, 4, 7, 1));
    bool settled = false;
    while (!settled) {
        cog_gfx_text_layout_drop(cog_gfx_text_hold_layout(text, "test", &settled));
        if (!settled) CHECK(platform_api->test_step());
    }
    CHECK(line_is(text, 5, 0, 3, 0));
    gfx_api->text_destroy(text);
}

// Steps until text's whole layout is of what it was last asked for.
static void settle(cog_gfx_text text) {
    bool settled = false;
    while (!settled) {
        cog_gfx_text_layout_drop(cog_gfx_text_hold_layout(text, "test", &settled));
        if (!settled) CHECK(platform_api->test_step());
    }
}

// Whether text draws what a text of shown at its style draws, glyph for glyph.
static bool draws_as(cog_gfx_text text, const char *shown) {
    cog_gfx_text_info info = gfx_api->text_get_info(text);
    cog_gfx_text same = ready_text(shown, &info.style);
    bool settled;
    const cog_gfx_text_layout *drawn = cog_gfx_text_hold_layout(text, "test", &settled),
                              *expected = cog_gfx_text_hold_layout(same, "test", &settled);
    bool equal = drawn && expected && drawn->count == expected->count &&
                 !memcmp(drawn->glyphs, expected->glyphs, drawn->count * sizeof *drawn->glyphs);
    cog_gfx_text_layout_drop(drawn);
    cog_gfx_text_layout_drop(expected);
    gfx_api->text_destroy(same);
    return equal;
}

// "ab cd", one line at five characters' width, with "xy" composed after "ab": shown as "abxy cd", "abxy " on the first
// line and "cd" pushed to the second.
static void check_composition(void) {
    cog_gfx_text_style style = {.size = 10, .max_width = 5 * advance * 10, .pivot = {-0.5f, 0.5f}};
    cog_gfx_text text = ready_text("ab cd", &style);
    cog_gfx_text_info before = gfx_api->text_get_info(text);
    float height = line_height * 10;
    gfx_api->text_set_composition(text, 2, "xy");
    settle(text);
    // Drawn where it is inserted, the rest pushed along and wrapped.
    CHECK(draws_as(text, "abxy cd"));
    // The caret calls answer on the text as shown: inside the composition too.
    for (uint32_t offset = 0; offset <= 7; offset++) {
        uint32_t line = offset < 5 ? 0 : 1, column = offset < 5 ? offset : offset - 5;
        cog_rect caret = gfx_api->text_get_caret(text, offset);
        CHECK_EQ_FLOAT((float)column * advance * 10, caret.x, 1e-4);
        CHECK_EQ_FLOAT(-(float)(line + 1) * height, caret.y, 1e-4);
        CHECK_EQ_UINT(offset, gfx_api->text_get_offset_at(text, (cog_vec2){caret.x, caret.y + caret.h / 2}));
    }
    CHECK(line_is(text, 3, 0, 4, 0));
    CHECK(line_is(text, 6, 5, 7, 1));
    // Its info never holds it, nor measures it, nor moves for it.
    cog_gfx_text_info info = gfx_api->text_get_info(text);
    CHECK(!strcmp("ab cd", info.string));
    CHECK_EQ_FLOAT(before.size.y, info.size.y, 0);
    CHECK_EQ_FLOAT(height, info.size.y, 1e-4);
    CHECK_EQ_UINT(before.revision, info.revision);
    // An update keeps it, at its offset.
    gfx_api->text_update(text, "abc", nullptr);
    settle(text);
    CHECK(draws_as(text, "abxyc"));
    CHECK(!strcmp("abc", gfx_api->text_get_info(text).string));
    // Cleared, the layout is the string's own again; "" clears it as NULL does.
    gfx_api->text_set_composition(text, 2, nullptr);
    settle(text);
    CHECK(draws_as(text, "abc"));
    CHECK(line_is(text, 0, 0, 3, 0));
    gfx_api->text_set_composition(text, 1, "q");
    settle(text);
    CHECK(draws_as(text, "aqbc"));
    gfx_api->text_set_composition(text, 1, "");
    settle(text);
    CHECK(draws_as(text, "abc"));
    gfx_api->text_destroy(text);

    // An offset inside a character stands for its start, and one past the end for the end.
    cog_gfx_text_style unwrapped = {.size = 10, .pivot = {-0.5f, 0.5f}};
    cog_gfx_text accent = ready_text(accented, &unwrapped);
    gfx_api->text_set_composition(accent, 1, "z");
    settle(accent);
    CHECK(draws_as(accent, "ze\xCC\x81x"));
    gfx_api->text_set_composition(accent, 1000, "z");
    settle(accent);
    CHECK(draws_as(accent, "e\xCC\x81xz"));
    gfx_api->text_destroy(accent);
}

// "5\_\\g" with markup: four characters, at offsets 0, 1, 3 and 5, and the end at 6.
static void check_markers(void) {
    cog_gfx_text_style style = {.size = 10, .pivot = {-0.5f, 0.5f}, .markup = true};
    cog_gfx_text text = ready_text("5\\_\\\\g", &style);
    static const uint32_t starts[] = {0, 1, 3, 5, 6};
    for (uint32_t offset = 0; offset <= 6; offset++) {
        uint32_t column = 0;
        while (column < 4 && starts[column + 1] <= offset) column++;
        cog_rect caret = gfx_api->text_get_caret(text, offset);
        CHECK_EQ_FLOAT((float)column * advance * 10, caret.x, 1e-4);
        CHECK_EQ_UINT(starts[column], gfx_api->text_get_offset_at(text, (cog_vec2){caret.x, caret.y + caret.h / 2}));
        CHECK(line_is(text, offset, 0, 6, 0));
    }
    // A composition set inside one goes before it, as inside any character, and is read with the string.
    gfx_api->text_set_composition(text, 2, "x\\\\");
    settle(text);
    CHECK(draws_as(text, "5x\\\\\\_\\\\g"));
    CHECK_EQ_STR("5\\_\\\\g", gfx_api->text_get_info(text).string);
    gfx_api->text_destroy(text);
    // Broken beside one, the line ends where the marker starts.
    style.max_width = 2 * advance * 10;
    text = ready_text("ab\\_cd", &style);
    CHECK(line_is(text, 1, 0, 2, 0));
    CHECK(line_is(text, 3, 2, 5, 1));
    gfx_api->text_destroy(text);
}

static int body_carets(void *) {
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    const cog_gfx_face *face = cog_gfx_font_get_face(font).face;
    advance = cog_gfx_face_advance(face, cog_gfx_face_glyph_index(face, 'o'));
    line_height = gfx_api->font_get_metrics(font).line_height;
    check_before_ready();
    check_carets_between_glyphs();
    check_offsets_round_trip();
    check_no_place_inside_a_character();
    check_lines();
    check_a_break_inside_a_word();
    check_a_break_beside_an_ideograph();
    check_composition();
    check_markers();
    return 0;
}

TEST_CHILD(carets_on_texts) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_carets, nullptr));
}

TEST(carets_stand_between_characters_on_their_lines_round_trip_through_points_sit_at_the_origin_before_ready_and_answer_on_a_composition_shown) {
    struct test_child child;
    SPAWN(carets_on_texts, &child);
    check_child(&child);
}

// ---- a masked text, through cog/test.h

// 日 with U+0301, its acute accent, then 本, a line break and 語: four characters the default font lacks, at offsets 0,
// 5, 8 and 9, and the end at 12.
static const char hidden[] = "\xE6\x97\xA5\xCC\x81\xE6\x9C\xAC\n\xE8\xAA\x9E";

static void check_masked(void) {
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    const cog_gfx_face *face = cog_gfx_font_get_face(font).face;
    float star = cog_gfx_face_advance(face, cog_gfx_face_glyph_index(face, '*'));
    line_height = gfx_api->font_get_metrics(font).line_height;
    cog_gfx_text_style style = {.size = 10, .pivot = {-0.5f, 0.5f}, .mask = '*'};
    // One mask glyph for each character, the line break's included, on one line, at the character's offset.
    cog_gfx_text_glyph glyphs[8], mask;
    cog_gfx_text_style plain = style;
    plain.mask = 0;
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(font, "*", &plain, &mask, 1));
    CHECK_EQ_UINT(4, gfx_api->font_layout_text(font, hidden, &style, glyphs, 8));
    static const uint32_t starts[] = {0, 5, 8, 9, 12};
    for (uint32_t i = 0; i < 4; i++) {
        CHECK_EQ_UINT(mask.sprite.id, glyphs[i].sprite.id);
        CHECK_EQ_UINT(starts[i], glyphs[i].byte_offset);
        CHECK_EQ_FLOAT(mask.rect.y, glyphs[i].rect.y, 1e-4);
    }
    // Its size is the mask's, its string the real one, and it is drawn, READY, logging nothing.
    cog_gfx_text text = ready_text(hidden, &style);
    cog_gfx_text stars = ready_text("****", &plain);
    cog_gfx_text_info info = gfx_api->text_get_info(text), expected = gfx_api->text_get_info(stars);
    CHECK_EQ_FLOAT(4 * star * 10, info.size.x, 1e-4);
    CHECK_EQ_FLOAT(expected.size.x, info.size.x, 1e-4);
    CHECK_EQ_FLOAT(expected.size.y, info.size.y, 1e-4);
    CHECK_EQ_FLOAT(expected.unwrapped_size.x, info.unwrapped_size.x, 1e-4);
    CHECK_EQ_FLOAT(expected.word_width, info.word_width, 1e-4);
    CHECK_EQ_STR(hidden, info.string);
    // Its carets stand at the real string's characters, an offset inside one, its mark's included, at its start.
    for (uint32_t offset = 0; offset <= 12; offset++) {
        uint32_t column = 0;
        while (column < 4 && starts[column + 1] <= offset) column++;
        cog_rect caret = gfx_api->text_get_caret(text, offset);
        CHECK_EQ_FLOAT((float)column * star * 10, caret.x, 1e-4);
        CHECK_EQ_FLOAT(-line_height * 10, caret.y, 1e-4);
        CHECK_EQ_UINT(starts[column], gfx_api->text_get_offset_at(text, (cog_vec2){caret.x, caret.y + caret.h / 2}));
        CHECK(line_is(text, offset, 0, 12, 0));
    }
    gfx_api->text_destroy(stars);
    gfx_api->text_destroy(text);
}

static int body_masked(void *) {
    check_masked();
    return 0;
}

TEST_CHILD(masked_texts) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_masked, nullptr));
}

TEST(a_masked_text_draws_a_mask_glyph_for_each_character_logging_nothing_and_maps_its_carets_to_the_real_string) {
    struct test_child child;
    SPAWN(masked_texts, &child);
    check_child(&child);
}
