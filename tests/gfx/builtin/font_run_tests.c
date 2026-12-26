// Font runs in a text with markup (api.md, Fonts; architecture.md, Graphics, Fonts, Markup): letters from a font named
// by gfx_api->font_register, in a text of another. With no adapter: a character both fonts have in the run's form
// inside it and in the text's after it; a run left open, switched again and closed; the same letters from the same
// fonts wherever a line breaks; what the run's font lacks from its fallbacks, then the text's font and its own; every
// glyph in the text's font's atlas; the line, its baseline and an icon as they are outside the run, one name both an
// icon's and a font's; kerned within one font alone; on whole design pixels in a pixel font; its marker as written,
// logged once, where its name is unknown or its font is gone; and a text already made measured at once as a name is
// registered, again or no more, or its font goes. Through cog/test.h: carets where the letters are, a marker standing
// for the character after it, or for the text's end; a composition beside one; and what a text draws as its run's font
// loads, fails to load or to be read, goes and loads again. Each test names fonts of its own, which the program keeps.

#include "core/builtin/core.h"
#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/served.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

static const unsigned char lato[] = {
#embed "../../../vendor/test_fonts/Lato-Subset.ttf"
};
static const unsigned char noto_sans_sc[] = {
#embed "../../../vendor/test_fonts/NotoSansSC-Subset.otf"
};
static const unsigned char symbols[] = {
#embed "../../../vendor/test_fonts/NotoSansSymbols2-Subset.ttf"
};

// The block's top left on the origin.
static const cog_gfx_text_style marked = {.size = 10, .pivot = {-0.5f, 0.5f}, .markup = true};

static cog_gfx_font default_font_get(void) {
    return gfx_api->font_get("cog:fonts/default");
}

#define FONT(file) gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(file), nullptr)

// Noto Sans SC with its glyphs twice as large, for another form of each character: half the units to the em, a 16-bit
// number 18 bytes into the head table, which the table directory gives the offset of.
static cog_gfx_font make_large_noto(void) {
    static unsigned char file[sizeof noto_sans_sc];
    memcpy(file, noto_sans_sc, sizeof file);
    const unsigned char *entry = file + 12;
    while (memcmp(entry, "head", 4)) entry += 16;
    size_t at = ((size_t)entry[8] << 24 | (size_t)entry[9] << 16 | (size_t)entry[10] << 8 | entry[11]) + 18;
    int units = (file[at] << 8 | file[at + 1]) / 2;
    file[at] = (unsigned char)(units >> 8);
    file[at + 1] = (unsigned char)units;
    return FONT(file);
}

static cog_gfx_sprite make_sprite(void) {
    static const uint8_t pixels[8 * 8 * 4];
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 64});
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){8, 8}, nullptr);
}

static cog_gfx_text make_text(cog_gfx_font font, const char *string) {
    return gfx_api->text_create(core_api->new_resource_id(), font, string, &marked);
}

// The info of string in font, by a text made of it; its string is not kept.
static cog_gfx_text_info measure(cog_gfx_font font, const char *string) {
    cog_gfx_text text = make_text(font, string);
    cog_gfx_text_info info = gfx_api->text_get_info(text);
    gfx_api->text_destroy(text);
    return info;
}

// codepoint in a run of run in font's text.
static cog_gfx_font_char place(cog_gfx_font font, cog_gfx_font run, uint32_t codepoint) {
    cog_gfx_font_object *held = cog_gfx_font_hold(font, "test");
    if (!held) return (cog_gfx_font_char){};
    cog_gfx_font_char placed = cog_gfx_font_place_char(held, run, codepoint, (cog_vec2){}, "test");
    cog_gfx_font_drop(held);
    return placed;
}

// How far codepoint advances in font's own face, at size 10.
static float advance_get(cog_gfx_font font, uint32_t codepoint) {
    const cog_gfx_face *face = cog_gfx_font_get_face(font).face;
    return cog_gfx_face_advance(face, cog_gfx_face_glyph_index(face, codepoint)) * 10;
}

// A character a text shows: the font it comes from, and its offset.
typedef struct shown {
    uint32_t codepoint;
    cog_gfx_font from;
    uint32_t offset;
} shown;

// Checks that string in font shows count characters, each its font's own form, in font's atlas and at its offset.
static void check_shown(cog_gfx_font font, const char *string, const shown *characters, uint32_t count) {
    cog_gfx_text_glyph glyphs[32];
    CHECK_EQ_UINT(count, gfx_api->font_layout_text(font, string, &marked, glyphs, 32));
    for (uint32_t i = 0; i < count; i++) {
        cog_gfx_font_char placed = place(font, characters[i].from, characters[i].codepoint);
        CHECK_EQ_UINT(characters[i].from.id, placed.font.id);
        CHECK(placed.sprite.id != 0);
        CHECK_EQ_UINT(placed.sprite.id, glyphs[i].sprite.id);
        CHECK_EQ_UINT(gfx_api->font_get_atlas(font).id, gfx_api->sprite_get_info(placed.sprite).atlas.id);
        CHECK_EQ_UINT(characters[i].offset, glyphs[i].byte_offset);
    }
}

#define CHECK_SHOWN(font, string, ...)                                                                                 \
    check_shown(font, string, (const shown[]){__VA_ARGS__}, sizeof(const shown[]){__VA_ARGS__} / sizeof(shown))

// The errors logged, counted instead of written, and the last of them.
static struct {
    int count;
    char message[256];
} heard;

static void hear(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    heard.count++;
    snprintf(heard.message, sizeof heard.message, "%s", message);
}

static void start_hearing(void) {
    cog_forget_logged_errors();
    heard.count = 0;
    core_api->on_log(hear, nullptr);
}

// ---- laid out, with no adapter

TEST(a_character_both_fonts_have_shows_the_runs_form_in_it_and_the_texts_after_it_from_the_texts_one_atlas) {
    cog_gfx_font noto = FONT(noto_sans_sc), large = make_large_noto();
    gfx_api->font_register("form/large", large);
    CHECK_SHOWN(noto, "日\\l{form/large}日\\l{}日", {0x65E5, noto, 0}, {0x65E5, large, 3}, {0x65E5, noto, 20});
    CHECK(place(noto, noto, 0x65E5).sprite.id != place(noto, large, 0x65E5).sprite.id);
    // An em, two of the run's font, and an em; the line and its baseline are the text's font's.
    cog_gfx_text_info info = measure(noto, "日\\l{form/large}日\\l{}日"), plain = measure(noto, "日日日");
    CHECK_EQ_FLOAT(40, info.size.x, 1e-3);
    CHECK_EQ_FLOAT(30, plain.size.x, 1e-3);
    CHECK_EQ_FLOAT(plain.size.y, info.size.y, 0);
    CHECK_EQ_FLOAT(plain.baseline, info.baseline, 0);
    CHECK(gfx_api->font_get_metrics(large).line_height > 1.5f * gfx_api->font_get_metrics(noto).line_height);
}

TEST(a_run_left_open_lasts_to_the_end_another_switches_again_and_an_empty_one_or_a_second_name_changes_nothing_else) {
    cog_gfx_font own = default_font_get(), other = FONT(lato), large = make_large_noto();
    gfx_api->font_register("switch/lato", other);
    gfx_api->font_register("switch/large", large);
    CHECK_SHOWN(own, "a\\l{switch/lato}bc", {'a', own, 0}, {'b', other, 1}, {'c', other, 17});
    CHECK_SHOWN(own, "\\l{switch/lato}a\\l{switch/large}日\\l{switch/lato}b\\l{}\\l{}c", {'a', other, 0},
                {0x65E5, large, 16}, {'b', other, 35}, {'c', own, 51});
    // Runs' markers in a row are the last's, and one that is as written changes no font.
    CHECK_SHOWN(own, "\\l{switch/large}\\l{switch/lato}a\\l{}", {'a', other, 0});
    start_hearing();
    CHECK_SHOWN(own, "\\l{switch/lato}a\\l{?}b", {'a', other, 0}, {'\\', other, 16}, {'l', other, 17}, {'{', other, 18},
                {'?', other, 19}, {'}', other, 20}, {'b', other, 21});
    core_api->on_log(nullptr, nullptr);
    // Nothing but a run's marker is an empty text, a line high.
    cog_gfx_text_info info = measure(own, "\\l{switch/lato}");
    CHECK_EQ_FLOAT(0, info.size.x, 0);
    CHECK_EQ_FLOAT(gfx_api->font_get_metrics(own).line_height * 10, info.size.y, 1e-4);
}

TEST(wherever_a_line_breaks_each_letter_comes_from_the_font_it_has_unbroken) {
    gfx_api->font_register("wrap/lato", FONT(lato));
    static const char *const strings[] = {
        "ab\\l{wrap/lato}cd ef ghi\\l{}jk lm",
        "aaa \\l{wrap/lato}bbb\\l{}ccc",
        "one two\\l{wrap/lato}\\l{?}three\\l{}four",
        "one two \\l{wrap/lato}\\l{?}three",
        "\\l{wrap/lato}a 日b\\l{}日c\\l{wrap/lato}日日\\nd",
    };
    start_hearing();
    for (size_t s = 0; s < sizeof strings / sizeof *strings; s++) {
        cog_gfx_text_glyph whole[64], wrapped[64];
        uint32_t count = gfx_api->font_layout_text(default_font_get(), strings[s], &marked, whole, 64);
        CHECK(count > 8);
        float width = measure(default_font_get(), strings[s]).size.x;
        for (float max_width = 1; max_width < width + 1; max_width += 0.5f) {
            cog_gfx_text_style style = marked;
            style.max_width = max_width;
            CHECK_EQ_UINT(count, gfx_api->font_layout_text(default_font_get(), strings[s], &style, wrapped, 64));
            for (uint32_t i = 0; i < count; i++) {
                CHECK_EQ_UINT(whole[i].sprite.id, wrapped[i].sprite.id);
                CHECK_EQ_UINT(whole[i].byte_offset, wrapped[i].byte_offset);
                CHECK_EQ_FLOAT(whole[i].rect.w, wrapped[i].rect.w, 1e-4);
            }
        }
    }
    core_api->on_log(nullptr, nullptr);
}

TEST(what_the_runs_font_lacks_comes_from_its_fallbacks_then_the_texts_font_and_its_own_and_last_the_texts_missing_glyph) {
    cog_gfx_font own = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(lato), nullptr);
    cog_gfx_font own_fallback = FONT(symbols), run = FONT(noto_sans_sc), run_fallback = FONT(symbols);
    gfx_api->font_register("lack", run);
    gfx_api->font_set_fallback(own, own_fallback);
    CHECK_SHOWN(own, "\\l{lack}日a♞", {0x65E5, run, 0}, {'a', own, 11}, {0x265E, own_fallback, 12});
    // The run's font's own fallback comes first.
    gfx_api->font_set_fallback(run, run_fallback);
    CHECK_SHOWN(own, "\\l{lack}日a♞\\l{}♞", {0x65E5, run, 0}, {'a', own, 11}, {0x265E, run_fallback, 12},
                {0x265E, own_fallback, 15});
    // None has Hangul.
    cog_gfx_text_glyph glyph;
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(own, "\\l{lack}한", &marked, &glyph, 1));
    CHECK_EQ_UINT(cog_gfx_font_glyph(own, 0).id, glyph.sprite.id);
    CHECK(glyph.sprite.id != place(own, run, 0x65E5).sprite.id);
}

TEST(an_icon_in_a_run_is_as_large_as_outside_it_and_one_name_is_both_a_fonts_and_an_icons) {
    cog_gfx_font own = default_font_get();
    cog_gfx_sprite sprite = make_sprite();
    gfx_api->font_register("both", make_large_noto());
    gfx_api->icon_register("both", sprite);
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(3, gfx_api->font_layout_text(own, "\\i{both}\\l{both}\\i{both}日", &marked, glyphs, 4));
    CHECK(glyphs[0].sprite.id == sprite.id && glyphs[1].sprite.id == sprite.id);
    const float high = gfx_api->font_get_metrics(own).line_height * 10;
    for (int i = 0; i < 2; i++) {
        CHECK_EQ_FLOAT((float)i * high, glyphs[i].rect.x, 1e-4);
        CHECK_EQ_FLOAT(-high, glyphs[i].rect.y, 1e-4);
        CHECK_EQ_FLOAT(high, glyphs[i].rect.w, 1e-4);
        CHECK_EQ_FLOAT(high, glyphs[i].rect.h, 1e-4);
    }
    CHECK_EQ_FLOAT(2 * high + 20, measure(own, "\\i{both}\\l{both}\\i{both}日").size.x, 1e-3);
    // Each is removed alone.
    start_hearing();
    gfx_api->font_register("both", (cog_gfx_font){});
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(own, "\\i{both}", &marked, glyphs, 4));
    CHECK_EQ_INT(0, heard.count);
    core_api->on_log(nullptr, nullptr);
}

TEST(two_letters_of_a_runs_font_kern_and_two_of_two_fonts_do_not) {
    cog_gfx_font own = default_font_get(), run = FONT(lato);
    gfx_api->font_register("kern", run);
    const cog_gfx_face *face = cog_gfx_font_get_face(run).face;
    float kern = cog_gfx_face_kern(face, cog_gfx_face_glyph_index(face, 'A'), cog_gfx_face_glyph_index(face, 'V')) * 10;
    CHECK(kern < 0);
    const float a = advance_get(run, 'A'), v = advance_get(run, 'V');
    CHECK_EQ_FLOAT(a + v + kern, measure(own, "\\l{kern}AV").size.x, 1e-3);
    CHECK_EQ_FLOAT(a + v + kern, measure(own, "\\l{kern}A\\l{kern}V").size.x, 1e-3);
    CHECK_EQ_FLOAT(a + advance_get(own, 'V'), measure(own, "\\l{kern}A\\l{}V").size.x, 1e-3);
    // A mark is the letter's before it, from the run's font or, as here, for want of it from the text's.
    CHECK_EQ_FLOAT(a + place(own, run, 0x301).advance * 10, measure(own, "\\l{kern}A\u0301").size.x, 1e-3);
}

TEST(a_run_in_a_pixel_font_is_on_whole_design_pixels) {
    cog_gfx_font own = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(lato),
                                            &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_PIXEL});
    gfx_api->font_register("pixel", make_large_noto());
    cog_gfx_text_style style = {.size = 16, .letter_spacing = 0.13f, .pivot = {0.13f, -0.29f}, .markup = true};
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(4, gfx_api->font_layout_text(own, "A\\l{pixel}日本\\l{}V", &style, glyphs, 4));
    for (int i = 0; i < 4; i++) {
        const cog_rect *r = &glyphs[i].rect;
        CHECK(r->x == roundf(r->x) && r->y == roundf(r->y) && r->w == roundf(r->w) && r->h == roundf(r->h));
    }
}

TEST(a_run_whose_name_is_unknown_or_whose_font_is_gone_shows_as_written_logged_once) {
    cog_gfx_font own = default_font_get(), gone = FONT(lato);
    gfx_api->font_register("gone", gone);
    gfx_api->font_destroy(gone);
    static const struct {
        const char *string, *written, *why;
    } cases[] = {
        {"\\l{gone}a\\l{}", "\\l{gone}", "its font failed or was destroyed"},
        {"\\l{gon}a", "\\l{gon}", "no font is registered under its name"},
    };
    cog_gfx_text_style plain = marked;
    plain.markup = false;
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        start_hearing();
        cog_gfx_text_glyph shown[32], written[32];
        for (int again = 0; again < 3; again++) {
            cog_forget_logged_errors();
            uint32_t count = gfx_api->font_layout_text(own, cases[i].string, &marked, shown, 32);
            CHECK_EQ_UINT(strlen(cases[i].written) + 1, count);
            gfx_api->font_layout_text(own, cases[i].string, &plain, written, 32);
            for (uint32_t g = 0; g < count; g++) CHECK_EQ_UINT(written[g].sprite.id, shown[g].sprite.id);
            measure(own, cases[i].string);
        }
        char message[256];
        snprintf(message, sizeof message, "%s shows as written, since %s, in the text \"%s\"", cases[i].written,
                 cases[i].why, cases[i].string);
        CHECK_EQ_INT(1, heard.count);
        CHECK_EQ_STR(message, heard.message);
    }
    core_api->on_log(nullptr, nullptr);
    // A stale font leaves the name as it was.
    cog_gfx_font kept = FONT(lato);
    gfx_api->font_register("gone", kept);
    start_hearing();
    gfx_api->font_register("gone", gone);
    CHECK_EQ_INT(1, heard.count);
    core_api->on_log(nullptr, nullptr);
    CHECK_SHOWN(own, "\\l{gone}a", {'a', kept, 0});
}

TEST(a_font_is_registered_under_no_name_that_a_marker_cannot_hold) {
    static const struct {
        const char *name, *error;
    } refused[] = {
        {nullptr, "gfx_api->font_register: name is NULL"},
        {"", "gfx_api->font_register: name is empty"},
        {"a}b", "gfx_api->font_register: name \"a}b\" holds a }"},
    };
    for (size_t i = 0; i < sizeof refused / sizeof *refused; i++) {
        EXPECT_ERROR(refused[i].error);
        gfx_api->font_register(refused[i].name, default_font_get());
        CHECK_EQ_STR(refused[i].error, core_api->get_last_error());
    }
}

TEST(a_text_already_made_measures_a_font_registered_again_removed_or_destroyed_at_once_its_revision_moved) {
    cog_gfx_font own = default_font_get(), narrow = FONT(lato), other = FONT(lato);
    static const char string[] = "a\\l{follow/run}iii";
    start_hearing();
    cog_gfx_text text = make_text(own, string), bystander = make_text(own, "a\\l{}iii"), masked;
    cog_gfx_text_style style = marked;
    style.mask = '*';
    masked = gfx_api->text_create(core_api->new_resource_id(), own, string, &style);
    const float advance = advance_get(own, 'a'), written = (float)strlen(string) * advance;
    const float run = advance + 3 * advance_get(narrow, 'i');
    const uint64_t bystanders[] = {gfx_api->text_get_info(bystander).revision, gfx_api->text_get_info(masked).revision};
    CHECK_EQ_FLOAT(written, gfx_api->text_get_info(text).size.x, 1e-3);
    const struct {
        cog_gfx_font font;
        float width;
    } steps[] = {{narrow, run}, {own, 4 * advance}, {{}, written}, {narrow, run}, {other, run}};
    for (size_t i = 0; i < sizeof steps / sizeof *steps; i++) {
        uint64_t before = gfx_api->text_get_info(text).revision;
        gfx_api->font_register("follow/run", steps[i].font);
        cog_gfx_text_info info = gfx_api->text_get_info(text);
        CHECK(info.revision > before);
        CHECK_EQ_FLOAT(steps[i].width, info.size.x, 1e-3);
        // The same font again, and one no longer named going, change nothing.
        gfx_api->font_register("follow/run", steps[i].font);
        CHECK_EQ_UINT(info.revision, gfx_api->text_get_info(text).revision);
    }
    uint64_t before = gfx_api->text_get_info(text).revision;
    gfx_api->font_destroy(narrow);
    CHECK_EQ_UINT(before, gfx_api->text_get_info(text).revision);
    gfx_api->font_destroy(other);
    CHECK(gfx_api->text_get_info(text).revision > before);
    CHECK_EQ_FLOAT(written, gfx_api->text_get_info(text).size.x, 1e-3);
    CHECK_EQ_UINT(bystanders[0], gfx_api->text_get_info(bystander).revision);
    CHECK_EQ_UINT(bystanders[1], gfx_api->text_get_info(masked).revision);
    // Once for the unknown name, and once for the font gone.
    CHECK_EQ_INT(2, heard.count);
    core_api->on_log(nullptr, nullptr);
    gfx_api->text_destroy(text);
    gfx_api->text_destroy(bystander);
    gfx_api->text_destroy(masked);
}

// ---- on texts, through cog/test.h

static void settle(cog_gfx_text text) {
    for (bool settled = false; !settled;) {
        gfx_api->text_layout_drop(gfx_api->text_hold_layout(text, "test", &settled));
        if (!settled) CHECK(platform_api->test_step());
    }
}

// The glyphs of the layout text draws, 0 for none, with its last's sprite in *last.
static uint32_t count_drawn(cog_gfx_text text, cog_gfx_sprite *last) {
    bool settled;
    const cog_gfx_text_layout *layout = gfx_api->text_hold_layout(text, "test", &settled);
    uint32_t count = layout ? layout->count : 0;
    *last = count ? layout->glyphs[count - 1].sprite : (cog_gfx_sprite){};
    gfx_api->text_layout_drop(layout);
    return count;
}

static void check_carets(void) {
    cog_gfx_font own = default_font_get(), run = FONT(lato);
    gfx_api->font_register("ja", run);
    // a, then W and i in the run, then b: their carets at 0, 1, 8 and 9, and the end at 14.
    cog_gfx_text text = make_text(own, "a\\l{ja}Wi\\l{}b");
    settle(text);
    const float a = advance_get(own, 'a'), w = advance_get(run, 'W'), i = advance_get(run, 'i');
    const float high = gfx_api->font_get_metrics(own).line_height * 10;
    const float kern = measure(own, "\\l{ja}Wi").size.x - w - i;
    const struct {
        uint32_t offset;
        float x;
    } places[] = {{0, 0}, {1, a}, {8, a + w + kern}, {9, a + w + kern + i}, {14, 2 * a + w + kern + i}};
    for (uint32_t offset = 0, at = 0; offset <= 16; offset++) {
        while (at + 1 < 5 && places[at + 1].offset <= offset) at++;
        cog_rect caret = gfx_api->text_get_caret(text, offset);
        CHECK_EQ_FLOAT(places[at].x, caret.x, 1e-3);
        CHECK_EQ_FLOAT(high, caret.h, 1e-4);
        CHECK_EQ_UINT(places[at].offset, gfx_api->text_get_offset_at(text, (cog_vec2){places[at].x, -1}));
    }
    // A run at the string's end has no place but the end, which every offset in its last marker stands for.
    gfx_api->text_update(text, "a\\l{ja}b\\l{}", nullptr);
    settle(text);
    const float end = a + advance_get(run, 'b');
    for (uint32_t offset = 0; offset <= 13; offset++)
        CHECK_EQ_FLOAT(offset < 1 ? 0 : offset < 8 ? a : end, gfx_api->text_get_caret(text, offset).x, 1e-3);
    CHECK_EQ_UINT(12, gfx_api->text_get_offset_at(text, (cog_vec2){end, -1}));
    cog_gfx_text_line line = gfx_api->text_get_line(text, 9);
    CHECK(line.first == 0 && line.last == 12 && line.index == 0);
    // A composition there is after the run, and one in the run's first character is before its marker.
    cog_gfx_sprite last;
    gfx_api->text_set_composition(text, 9, "W");
    settle(text);
    CHECK_EQ_UINT(3, count_drawn(text, &last));
    CHECK_EQ_UINT(place(own, own, 'W').sprite.id, last.id);
    gfx_api->text_set_composition(text, 4, "W");
    settle(text);
    CHECK_EQ_UINT(3, count_drawn(text, &last));
    CHECK_EQ_UINT(place(own, run, 'b').sprite.id, last.id);
    CHECK_EQ_FLOAT(2 * a, gfx_api->text_get_caret(text, 2).x, 1e-3);
    gfx_api->text_destroy(text);
}

static const struct file font_files[] = {BINARY("runs/lato.ttf", lato), {"runs/broken.ttf", "no font"}, {}};

// Fonts by id, their files still read: one that loads, one whose file is not there and one that is no font.
static void check_loading(void) {
    static const char *const ids[] = {"runs/lato.ttf", "runs/missing.ttf", "runs/broken.ttf"};
    serve(font_files, true);
    cog_gfx_font own = default_font_get(), fonts[3];
    cog_gfx_text texts[3], updated = make_text(own, "ab");
    static const char *const strings[] = {"a\\l{id/0}i", "a\\l{id/1}i", "a\\l{id/2}i"};
    char name[8];
    settle(updated);
    for (int i = 0; i < 3; i++) {
        fonts[i] = gfx_api->font_get(ids[i]);
        snprintf(name, sizeof name, "id/%d", i);
        gfx_api->font_register(name, fonts[i]);
        texts[i] = make_text(own, strings[i]);
    }
    gfx_api->text_update(updated, strings[0], nullptr);
    // Every letter they may show in the text's own font is drawn, so only their runs' fonts are waited for.
    cog_gfx_text letters = make_text(own, "ai\\\\l{d/012}");
    settle(letters);
    while (held_count() < 3) CHECK(platform_api->test_step());
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    const float a = advance_get(own, 'a');
    uint64_t revisions[3];
    cog_gfx_sprite last;
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->text_get_state(texts[i]));
        CHECK_EQ_FLOAT(2 * a, gfx_api->text_get_info(texts[i]).size.x, 1e-3);
        revisions[i] = gfx_api->text_get_info(texts[i]).revision;
    }
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->text_get_state(updated));
    CHECK_EQ_UINT(2, count_drawn(updated, &last));
    CHECK_EQ_UINT(place(own, own, 'b').sprite.id, last.id);
    served.later = false;
    start_hearing();
    answer_held();
    for (int i = 0; i < 3; i++) {
        while (gfx_api->font_get_state(fonts[i]) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
        cog_gfx_text_info info = gfx_api->text_get_info(texts[i]);
        CHECK(info.revision > revisions[i]);
        CHECK_EQ_FLOAT(i ? 10 * a : a + advance_get(fonts[0], 'i'), info.size.x, 1e-3);
        settle(texts[i]);
        CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->text_get_state(texts[i]));
        CHECK_EQ_UINT(i ? 10 : 2, count_drawn(texts[i], &last));
        CHECK_EQ_UINT(place(own, i ? own : fonts[0], 'i').sprite.id, last.id);
    }
    settle(updated);
    CHECK_EQ_UINT(2, count_drawn(updated, &last));
    CHECK_EQ_UINT(place(own, fonts[0], 'i').sprite.id, last.id);
    // The two files, and the two texts that name them.
    CHECK_EQ_INT(4, heard.count);
    core_api->on_log(nullptr, nullptr);
    for (int i = 1; i < 3; i++) gfx_api->text_destroy(texts[i]);

    // Unloaded and loaded again, the text follows, what it drew kept until the new layout is whole.
    start_hearing();
    core_api->resources_unload(ids, 1);
    CHECK_EQ_FLOAT(10 * a, gfx_api->text_get_info(texts[0]).size.x, 1e-3);
    CHECK_EQ_UINT(2, count_drawn(texts[0], &last));
    settle(texts[0]);
    CHECK_EQ_UINT(10, count_drawn(texts[0], &last));
    CHECK_EQ_INT(1, heard.count);
    core_api->on_log(nullptr, nullptr);
    revisions[0] = gfx_api->text_get_info(texts[0]).revision;
    core_api->resources_load(ids, 1);
    // Told of it by the thread that makes it, just after it is ready.
    while (gfx_api->text_get_info(texts[0]).revision == revisions[0]) CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(a + advance_get(fonts[0], 'i'), gfx_api->text_get_info(texts[0]).size.x, 1e-3);
    settle(texts[0]);
    CHECK_EQ_UINT(2, count_drawn(texts[0], &last));
    // Nothing is laid out in frames in which nothing changed.
    uint64_t made = gfx_api->text_layouts_made();
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(made, gfx_api->text_layouts_made());
}

// A font destroyed while its run is shown, and its name registered for another.
static void check_going(void) {
    cog_gfx_font own = default_font_get(), run = FONT(lato);
    gfx_api->font_register("going", run);
    cog_gfx_text text = make_text(own, "a\\l{going}i");
    settle(text);
    cog_gfx_sprite last;
    CHECK_EQ_UINT(2, count_drawn(text, &last));
    start_hearing();
    gfx_api->font_destroy(run);
    CHECK_EQ_UINT(2, count_drawn(text, &last));
    settle(text);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->text_get_state(text));
    CHECK_EQ_UINT(11, count_drawn(text, &last));
    CHECK_EQ_INT(1, heard.count);
    core_api->on_log(nullptr, nullptr);
    gfx_api->font_register("going", own);
    settle(text);
    CHECK_EQ_UINT(2, count_drawn(text, &last));
    CHECK_EQ_UINT(place(own, own, 'i').sprite.id, last.id);
}

static int body_runs(void *) {
    check_carets();
    check_loading();
    check_going();
    return 0;
}

TEST_CHILD(runs_on_texts) {
    test_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_runs, nullptr));
}

TEST(a_text_answers_carets_beside_its_runs_and_draws_what_their_fonts_become_as_they_load_fail_and_go) {
    struct test_child child;
    SPAWN(runs_on_texts, &child);
    check_child(&child);
}
