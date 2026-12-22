// Icons in a text with markup (api.md, Fonts; architecture.md, Graphics, Fonts, Markup): sprites named by
// gfx_api->icon_register, in a font of ascent 1.02, descent 0.3 and no line gap. With no adapter: an icon as tall as
// the font's line and as wide as its sprite's shape, at any line_height, moving no line; broken as a Latin letter and
// counted in every measure, kerned with nothing; its own sprite given at its marker's offset; on whole design pixels in
// a pixel font; and shown as written, logged once for each string and reason, where its name is unknown or removed, its
// sprite is gone or it lies in another atlas than the text's first. Through cog/test.h: a text PENDING while its icon's
// sprite decodes, an updated one keeping its layout; carets before and after an icon, none inside it; and a name
// registered again by a job while another measures it, each measure whole. Each test names icons of its own, which the
// program keeps.

#include "core/builtin/core.h"
#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/images.h"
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

// The block's top left on the origin.
static const cog_gfx_text_style marked = {.size = 10, .pivot = {-0.5f, 0.5f}, .markup = true};

static cog_gfx_font default_font(void) {
    return gfx_api->font_get("cog:fonts/default");
}

// How far each of the default font's characters advances, and its lines' height, at size 10.
static float char_width(void) {
    const cog_gfx_face *face = cog_gfx_font_get_face(default_font()).face;
    return cog_gfx_face_advance(face, cog_gfx_face_glyph_index(face, '5')) * 10;
}

static float line_height(void) {
    return gfx_api->font_get_metrics(default_font()).line_height * 10;
}

static cog_gfx_atlas make_atlas(void) {
    return gfx_api->atlas_create(core_api->new_resource_id(),
                                 &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 128});
}

static cog_gfx_sprite make_sprite(cog_gfx_atlas atlas, int32_t w, int32_t h) {
    static const uint8_t pixels[32 * 32 * 4];
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, (cog_bytes){pixels, (size_t)(w * h * 4)},
                                 (cog_size){w, h}, nullptr);
}

// The info of string at style, by a text made of it; its string is not kept.
static cog_gfx_text_info measure(const char *string, const cog_gfx_text_style *style) {
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), default_font(), string, style);
    cog_gfx_text_info info = gfx_api->text_get_info(text);
    gfx_api->text_destroy(text);
    return info;
}

static uint32_t lay(const char *string, const cog_gfx_text_style *style, cog_gfx_text_glyph glyphs[64]) {
    return gfx_api->font_layout_text(default_font(), string, style, glyphs, 64);
}

#define CHECK_RECT(ex, ey, ew, eh, r)                                                                                  \
    do {                                                                                                               \
        CHECK_EQ_FLOAT(ex, (r).x, 1e-4);                                                                               \
        CHECK_EQ_FLOAT(ey, (r).y, 1e-4);                                                                               \
        CHECK_EQ_FLOAT(ew, (r).w, 1e-4);                                                                               \
        CHECK_EQ_FLOAT(eh, (r).h, 1e-4);                                                                               \
    } while (0)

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

TEST(an_icon_is_as_tall_as_the_fonts_line_and_as_wide_as_its_shape_at_any_line_height_and_moves_no_line) {
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite square = make_sprite(atlas, 16, 16), wide = make_sprite(atlas, 16, 8);
    gfx_api->icon_register("shape/square", square);
    gfx_api->icon_register("shape/wide", wide);
    const float advance = char_width(), high = line_height();
    CHECK_EQ_FLOAT(advance + high, measure("5\\i{shape/square}", &marked).size.x, 1e-4);
    CHECK_EQ_FLOAT(advance + 2 * high, measure("5\\i{shape/wide}", &marked).size.x, 1e-4);
    for (float times = 0.5f; times <= 2; times *= 2) {
        cog_gfx_text_style style = marked;
        style.line_height = times;
        cog_gfx_text_glyph glyphs[64], plain[64];
        CHECK_EQ_UINT(4, lay("5\\i{shape/square}g\n\\i{shape/wide}", &style, glyphs));
        CHECK_EQ_UINT(3, lay("5g\ng", &style, plain));
        // The letters stand on the baselines they had, and the icons' own sprites fill the font's line around them,
        // centred in their lines.
        CHECK_EQ_FLOAT(plain[0].rect.y, glyphs[0].rect.y, 1e-4);
        CHECK_EQ_FLOAT(plain[1].rect.y, glyphs[2].rect.y, 1e-4);
        CHECK(glyphs[1].sprite.id == square.id && glyphs[3].sprite.id == wide.id);
        CHECK_RECT(advance, -high * times / 2 - high / 2, high, high, glyphs[1].rect);
        CHECK_RECT(0, -high * times * 3 / 2 - high / 2, 2 * high, high, glyphs[3].rect);
        CHECK_EQ_UINT(1, glyphs[1].byte_offset);
        CHECK_EQ_UINT(17, glyphs[2].byte_offset);
        cog_gfx_text_info info = measure("5\\i{shape/square}g\n\\i{shape/wide}", &style), as = measure("5g\ng", &style);
        CHECK_EQ_FLOAT(as.size.y, info.size.y, 1e-4);
        CHECK_EQ_FLOAT(as.baseline, info.baseline, 1e-4);
    }
    // Spaced as any character, a mark after it kept on it.
    cog_gfx_text_style spaced = marked;
    spaced.letter_spacing = 0.5f;
    CHECK_EQ_FLOAT(advance + high + 10, measure("5\\i{shape/square}", &spaced).size.x, 1e-4);
    CHECK_EQ_FLOAT(high + advance + 5, measure("\\i{shape/square}\u0301", &spaced).size.x, 1e-4);
}

TEST(an_icon_is_never_parted_from_a_letter_and_breaks_at_a_space_and_beside_an_ideograph) {
    gfx_api->icon_register("break/food", make_sprite(make_atlas(), 8, 8));
    const float advance = char_width(), high = line_height();
    static const struct {
        const char *string;
        float letters, icons; // the room a line has, too little for the whole
        uint32_t starts;      // the glyph the second line starts with
        float widest_letters, widest_icons;
    } cases[] = {
        // Room for "aa 5" alone, so "5" goes on with its icon.
        {"aa 5\\i{break/food}", 4, 0, 3, 1, 1},
        {"\\i{break/food} Food", 4, 0, 2, 4, 0},
        {"\\i{break/food}を", 0, 1, 1, 0, 1},
        {"を\\i{break/food}\\i{break/food}", 0, 2, 1, 0, 2},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_gfx_text_style style = marked;
        style.max_width = cases[i].letters * advance + cases[i].icons * high + 0.01f;
        cog_gfx_text_glyph glyphs[64];
        uint32_t count = lay(cases[i].string, &style, glyphs);
        cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), default_font(), cases[i].string, &style);
        cog_gfx_text_info info = gfx_api->text_get_info(text);
        CHECK_EQ_FLOAT(2 * high, info.size.y, 1e-3);
        for (uint32_t g = 0; g < count; g++) {
            float middle = glyphs[g].rect.y + glyphs[g].rect.h / 2;
            CHECK((middle < -high) == (g >= cases[i].starts));
        }
        // Its widest word fits what it is said to, with none parted.
        float widest = cases[i].widest_letters * advance + cases[i].widest_icons * high;
        CHECK_EQ_FLOAT(widest, info.word_width, 1e-3);
        style.max_width = info.word_width;
        gfx_api->text_update(text, nullptr, &style);
        CHECK_EQ_FLOAT(2 * high, gfx_api->text_get_info(text).size.y, 1e-3);
        gfx_api->text_destroy(text);
    }
    // A word too wide for a line breaks beside an icon as between any characters.
    cog_gfx_text_style style = marked;
    style.max_width = advance + high + 0.01f;
    cog_gfx_text_info info = measure("5\\i{break/food}5\\i{break/food}", &style);
    CHECK_EQ_FLOAT(2 * high, info.size.y, 1e-3);
    CHECK_EQ_FLOAT(2 * (advance + high), info.unwrapped_size.x, 1e-3);
    CHECK_EQ_FLOAT(info.unwrapped_size.x, info.word_width, 1e-3);
}

TEST(an_icon_kerns_with_neither_letter_beside_it) {
    cog_gfx_font font = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(lato), nullptr);
    gfx_api->icon_register("kern", make_sprite(make_atlas(), 8, 8));
    const cog_gfx_face *face = cog_gfx_font_get_face(font).face;
    uint32_t a = cog_gfx_face_glyph_index(face, 'A'), v = cog_gfx_face_glyph_index(face, 'V');
    CHECK(cog_gfx_face_kern(face, a, v) < 0);
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, "A\\i{kern}V", &marked);
    float ems = cog_gfx_face_advance(face, a) + gfx_api->font_get_metrics(font).line_height +
                cog_gfx_face_advance(face, v);
    CHECK_EQ_FLOAT(ems * 10, gfx_api->text_get_info(text).size.x, 1e-3);
    gfx_api->text_destroy(text);
    gfx_api->font_destroy(font);
}

TEST(in_a_pixel_font_an_icon_stands_on_whole_design_pixels) {
    // Its line is 13 of its 16 pixels to the em, so an icon of this shape is 8.67 wide, laid out as 9.
    cog_gfx_font font = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(proggy_clean),
                                             &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_PIXEL});
    gfx_api->icon_register("pixel", make_sprite(make_atlas(), 2, 3));
    cog_gfx_text_style style = {.size = 16, .line_height = 1.37f, .letter_spacing = 0.13f, .pivot = {0.13f, -0.29f},
                                .markup = true};
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(4, gfx_api->font_layout_text(font, "a\\i{pixel}\n\\i{pixel}b", &style, glyphs, 4));
    CHECK(glyphs[1].sprite.id == glyphs[2].sprite.id);
    for (int i = 1; i < 3; i++) {
        const cog_rect *r = &glyphs[i].rect;
        CHECK(r->x == roundf(r->x) && r->y == roundf(r->y));
        CHECK_EQ_FLOAT(9, r->w, 0);
        CHECK_EQ_FLOAT(13, r->h, 0);
    }
    gfx_api->font_destroy(font);
}

TEST(an_icon_that_cannot_be_shown_shows_as_written_logged_once_for_each_string_and_reason) {
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite first = make_sprite(atlas, 8, 8), gone = make_sprite(atlas, 8, 8);
    gfx_api->icon_register("one", first);
    gfx_api->icon_register("same", make_sprite(atlas, 8, 8));
    gfx_api->icon_register("other", make_sprite(make_atlas(), 8, 8));
    gfx_api->icon_register("gone", gone);
    gfx_api->sprite_destroy(gone);
    static const struct {
        const char *string, *written, *why;
        uint32_t icons; // shown before what is written
    } cases[] = {
        {"\\i{one}\\i{same}\\i{other}", "\\i{other}", "its icon is in another atlas than the text's first", 2},
        {"\\i{one}\\i{gone}", "\\i{gone}", "its icon's sprite failed or was destroyed", 1},
        {"\\i{on}", "\\i{on}", "no icon is registered under its name", 0},
        {"\\i{ones}", "\\i{ones}", "no icon is registered under its name", 0},
        {"\\i{}", "\\i{}", "no icon is registered under its name", 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        start_hearing();
        cog_gfx_text_glyph shown[64], written[64];
        cog_gfx_text_style plain = marked;
        plain.markup = false;
        for (int again = 0; again < 3; again++) {
            cog_forget_logged_errors();
            uint32_t count = lay(cases[i].string, &marked, shown), icons = cases[i].icons;
            CHECK_EQ_UINT(icons + lay(cases[i].written, &plain, written), count);
            for (uint32_t g = icons; g < count; g++) CHECK(shown[g].sprite.id == written[g - icons].sprite.id);
            CHECK_EQ_FLOAT((float)icons * line_height() + measure(cases[i].written, &plain).size.x,
                           measure(cases[i].string, &marked).size.x, 1e-3);
        }
        char message[256];
        snprintf(message, sizeof message, "%s shows as written, since %s, in the text \"%s\"", cases[i].written,
                 cases[i].why, cases[i].string);
        CHECK_EQ_INT(1, heard.count);
        CHECK_EQ_STR(message, heard.message);
    }
    // A text's icons are of the first it shows, whichever atlas that is.
    cog_gfx_text_glyph glyphs[64];
    start_hearing();
    CHECK_EQ_UINT(1, lay("\\i{other}", &marked, glyphs));
    // A name given another sprite shows it; removed, it is as one never registered, and an error of its own for a
    // string that logged another.
    gfx_api->icon_register("one", (cog_gfx_sprite){make_sprite(atlas, 16, 8).id});
    CHECK_EQ_FLOAT(2 * line_height(), measure("\\i{one}", &marked).size.x, 1e-3);
    CHECK_EQ_INT(0, heard.count);
    gfx_api->icon_register("gone", (cog_gfx_sprite){});
    CHECK_EQ_UINT(9, lay("\\i{one}\\i{gone}", &marked, glyphs));
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_UINT(9, lay("\\i{one}\\i{gone}", &marked, glyphs));
    CHECK_EQ_INT(1, heard.count);
    // An unknown name is removed silently.
    gfx_api->icon_register("gone", (cog_gfx_sprite){});
    CHECK_EQ_INT(1, heard.count);
    core_api->on_log(nullptr, nullptr);
}

TEST(a_name_that_no_marker_can_hold_and_a_stale_sprite_are_refused_and_every_name_is_found_among_many) {
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite kept = make_sprite(atlas, 8, 8), stale = make_sprite(atlas, 8, 8);
    gfx_api->sprite_destroy(stale);
    gfx_api->icon_register("kept", kept);
    static const struct {
        const char *name, *error;
    } refused[] = {
        {nullptr, "gfx_api->icon_register: name is NULL"},
        {"", "gfx_api->icon_register: name is empty"},
        {"a}b", "gfx_api->icon_register: name \"a}b\" holds a }"},
    };
    for (size_t i = 0; i < sizeof refused / sizeof *refused; i++) {
        EXPECT_ERROR(refused[i].error);
        gfx_api->icon_register(refused[i].name, kept);
        CHECK_EQ_STR(refused[i].error, core_api->get_last_error());
    }
    start_hearing();
    gfx_api->icon_register("kept", stale);
    CHECK_EQ_INT(1, heard.count);
    core_api->on_log(nullptr, nullptr);
    cog_gfx_text_glyph glyph[64];
    CHECK_EQ_UINT(1, lay("\\i{kept}", &marked, glyph));
    CHECK(glyph[0].sprite.id == kept.id);
    // Registered in no order, some removed, each other name gives its own.
    cog_gfx_sprite sprites[40];
    char name[16], string[24];
    for (int i = 0; i < 40; i++) {
        snprintf(name, sizeof name, "many/%d", i * 17 % 40);
        gfx_api->icon_register(name, sprites[i * 17 % 40] = make_sprite(atlas, 1, 1));
    }
    for (int i = 0; i < 40; i += 3) {
        snprintf(name, sizeof name, "many/%d", i);
        gfx_api->icon_register(name, (cog_gfx_sprite){});
    }
    for (int i = 0; i < 40; i++) {
        if (i % 3 == 0) continue;
        snprintf(string, sizeof string, "\\i{many/%d}", i);
        CHECK_EQ_UINT(1, lay(string, &marked, glyph));
        CHECK(glyph[0].sprite.id == sprites[i].id);
    }
}

// ---- on texts, through cog/test.h

static void settle(cog_gfx_text text) {
    for (bool settled = false; !settled;) {
        gfx_api->text_layout_drop(gfx_api->text_hold_layout(text, "test", &settled));
        if (!settled) CHECK(platform_api->test_step());
    }
}

// The glyphs of the layout text draws, 0 for none.
static uint32_t count_drawn(cog_gfx_text text) {
    bool settled;
    const cog_gfx_text_layout *layout = gfx_api->text_hold_layout(text, "test", &settled);
    uint32_t count = layout ? layout->count : 0;
    gfx_api->text_layout_drop(layout);
    return count;
}

static void check_pending(void) {
    cog_gfx_text updated = gfx_api->text_create(core_api->new_resource_id(), default_font(), "abc", &marked);
    settle(updated);
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_sprite sprite =
        gfx_api->atlas_insert_image(core_api->new_resource_id(), make_atlas(), COG_BYTES(rgba_png), nullptr);
    gfx_api->icon_register("decoding", sprite);
    cog_gfx_text created =
        gfx_api->text_create(core_api->new_resource_id(), default_font(), "5\\i{decoding}", &marked);
    gfx_api->text_update(updated, "5\\i{decoding}", nullptr);
    // Measured at once, a square, while neither draws it.
    CHECK_EQ_FLOAT(char_width() + line_height(), gfx_api->text_get_info(created).size.x, 1e-4);
    // Their other glyph is uploaded, so nothing but the icon is waited for.
    cog_gfx_text letter = gfx_api->text_create(core_api->new_resource_id(), default_font(), "5", &marked);
    settle(letter);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(sprite));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->text_get_state(created));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->text_get_state(updated));
    CHECK_EQ_UINT(3, count_drawn(updated));
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    settle(created);
    settle(updated);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(sprite));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->text_get_state(created));
    CHECK_EQ_UINT(2, count_drawn(created));
    CHECK_EQ_UINT(2, count_drawn(updated));
}

static void check_carets(void) {
    gfx_api->icon_register("food", make_sprite(make_atlas(), 8, 8));
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), default_font(), "5\\i{food}", &marked);
    settle(text);
    const float advance = char_width(), high = line_height();
    for (uint32_t offset = 0; offset <= 10; offset++) {
        cog_rect caret = gfx_api->text_get_caret(text, offset);
        CHECK_EQ_FLOAT(offset < 1 ? 0 : offset < 9 ? advance : advance + high, caret.x, 1e-4);
        CHECK_EQ_FLOAT(high, caret.h, 1e-4);
    }
    CHECK_EQ_UINT(1, gfx_api->text_get_offset_at(text, (cog_vec2){advance + high * 0.45f, -1}));
    CHECK_EQ_UINT(9, gfx_api->text_get_offset_at(text, (cog_vec2){advance + high * 0.55f, -1}));
    cog_gfx_text_line line = gfx_api->text_get_line(text, 5);
    CHECK(line.first == 0 && line.last == 9);
    // A composition set inside its marker is drawn before it, and the string stays the game's.
    gfx_api->text_set_composition(text, 5, "xy");
    settle(text);
    CHECK_EQ_UINT(4, count_drawn(text));
    CHECK_EQ_FLOAT(advance * 3, gfx_api->text_get_caret(text, 3).x, 1e-4);
    CHECK_EQ_STR("5\\i{food}", gfx_api->text_get_info(text).string);
}

static struct {
    cog_gfx_sprite square, wide;
    uint32_t torn; // measures and layouts of both sprites at once, atomically
} swapped;

// One item names the other sprite again and again, and the others lay out and measure a text that shows it twice.
static bool swap_or_measure(void *, uint32_t item) {
    const float high = line_height();
    for (int i = 0; i < 500; i++) {
        if (!item) {
            gfx_api->icon_register("swapped", i % 2 ? swapped.square : swapped.wide);
            continue;
        }
        static const char string[] = "\\i{swapped}\\i{swapped}";
        cog_gfx_text_glyph glyphs[64];
        bool whole = lay(string, &marked, glyphs) == 2 && glyphs[0].sprite.id == glyphs[1].sprite.id;
        // Both fit a line as squares, and take two as they are wide.
        cog_gfx_text_style style = marked;
        style.max_width = 2.5f * high;
        cog_gfx_text_info info = measure(string, &style);
        bool wide = info.unwrapped_size.x > 3 * high;
        whole &= fabsf(info.unwrapped_size.x - (wide ? 4 : 2) * high) < 1e-3f;
        whole &= fabsf(info.size.y - (wide ? 2 : 1) * high) < 1e-3f;
        if (!whole) __atomic_add_fetch(&swapped.torn, 1, __ATOMIC_RELAXED);
    }
    return true;
}

static void check_swapped(void) {
    cog_gfx_atlas atlas = make_atlas();
    swapped.square = make_sprite(atlas, 8, 8);
    swapped.wide = make_sprite(atlas, 16, 8);
    gfx_api->icon_register("swapped", swapped.square);
    core_api->job_wait(core_api->job_run(swap_or_measure, nullptr, 3, COG_JOB_HIGH));
    CHECK_EQ_UINT(0, __atomic_load_n(&swapped.torn, __ATOMIC_RELAXED));
}

static int body_icons(void *) {
    check_pending();
    check_carets();
    check_swapped();
    return 0;
}

TEST_CHILD(icons_on_texts) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_icons, nullptr));
}

TEST(a_text_waits_for_its_icons_sprite_answers_carets_beside_it_and_measures_a_name_registered_meanwhile_whole) {
    struct test_child child;
    SPAWN(icons_on_texts, &child);
    check_child(&child);
}
