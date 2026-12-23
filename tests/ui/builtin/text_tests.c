// Text in layout, at ui's private seam (architecture.md, UI, Text in layout; Testing): a label as large as its text
// with AUTO, a wrapping one as wide as its whole line or its widest word at least and as tall as its lines at its final
// width, written as its style's max_width only where that changes, a text without COG_UI_WRAP only read, a wrapping
// text with an aspect wrapped at the narrowest width that ratio allows, searched again only once its string changes,
// and its block placed in a larger box by the element's alignment. Measured with Go's stand-in font, each character 10
// wide and a line 20 high, its baseline 15 below the line's top. Most are Go's tests at 6986f91c
// (libs/ui/wrappedtext_test.go, baseline_test.go and gridpixel_test.go), with their numbers, but where cog's rules
// changed, which each says: Go's labels were centred down their box where cog's sit at its top, and its elements were
// sized by their content where cog's need AUTO. A Chinese label, whose words are gfx's to tell, is measured by gfx.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "test.h"
#include "run.h"
#include "ui/stand_ins.h"

#include <math.h>
#include <string.h>

enum { NONE = UINT32_MAX, MOST = 16, TEXTS = 8 };

static const cog_rect screen = {0, 0, 800, 600};

// ---- the stand-in font: a text is one line of words split at spaces, wrapping between them

static struct {
    char string[256];
    cog_gfx_text_style style;
    uint64_t revision;
} texts[TEXTS];
static uint32_t text_count;
static uint32_t writes; // the stand-in updates that changed a text
static const char *arriving; // the string the next write finds in its text, as if set meanwhile, NULL for none

// How many lines string takes wrapped at width, at least one character a line: Go's lineCount.
static uint32_t line_count(const char *string, float width) {
    size_t limit = width / 10 > 1 ? (size_t)(width / 10) : 1, used = 0;
    uint32_t count = 1;
    for (const char *word = string; *word;) {
        size_t length = strcspn(word, " ");
        if (length) {
            if (used == 0)
                used = length;
            else if (used + 1 + length <= limit)
                used += 1 + length;
            else {
                count++;
                used = length;
            }
        }
        word += length;
        while (*word == ' ') word++;
    }
    return count;
}

static cog_gfx_text_info stand_in_info(cog_gfx_text text) {
    const char *string = texts[text.id - 1].string;
    const cog_gfx_text_style *style = &texts[text.id - 1].style;
    float word = 0;
    for (const char *at = string; *at;) {
        size_t length = strcspn(at, " ");
        word = fmaxf(word, (float)length * 10);
        at += length;
        while (*at == ' ') at++;
    }
    cog_vec2 whole = {(float)strlen(string) * 10, 20};
    return (cog_gfx_text_info){
        .style = *style,
        .size = style->max_width > 0 ? (cog_vec2){style->max_width, (float)line_count(string, style->max_width) * 20}
                                     : whole,
        .unwrapped_size = whole,
        .word_width = word,
        .baseline = 15,
        .revision = texts[text.id - 1].revision,
        .string = string,
    };
}

static void stand_in_update(cog_gfx_text text, const char *string, const cog_gfx_text_style *style) {
    if (arriving) {
        snprintf(texts[text.id - 1].string, sizeof texts[0].string, "%s", arriving);
        texts[text.id - 1].revision++;
        arriving = nullptr;
    }
    bool new_string = string && strcmp(string, texts[text.id - 1].string);
    bool new_style = style && memcmp(style, &texts[text.id - 1].style, sizeof *style);
    if (new_string) snprintf(texts[text.id - 1].string, sizeof texts[0].string, "%s", string);
    if (new_style) texts[text.id - 1].style = *style;
    if (new_string || new_style) {
        texts[text.id - 1].revision++;
        writes++;
    }
}

// Forgets the stand-in's texts, and its writes.
static void forget_texts(void) {
    text_count = writes = 0;
}

// A test over the stand-in font, in a child composed with gfx's text calls stood in by its own (ui/stand_ins.h), which
// ui's layout reaches through the registry.
#define STAND_IN_TEST(name)                                                                                            \
    static void body_##name(void);                                                                                     \
    TEST_CHILD(name##_child) {                                                                                         \
        test_stand_ins.text_get_info = stand_in_info;                                                                  \
        test_stand_ins.text_update = stand_in_update;                                                                  \
        test_compose_headless();                                                                                       \
        body_##name();                                                                                                 \
    }                                                                                                                  \
    TEST(name) {                                                                                                       \
        struct test_child child;                                                                                       \
        SPAWN(name##_child, &child);                                                                                   \
        check_child(&child);                                                                                           \
    }                                                                                                                  \
    static void body_##name(void)

// A stand-in text of string in style.
static cog_gfx_text text_in(const char *string, cog_gfx_text_style style) {
    uint32_t i = text_count++;
    snprintf(texts[i].string, sizeof texts[i].string, "%s", string);
    texts[i].style = style;
    texts[i].revision = 1;
    return (cog_gfx_text){i + 1};
}

// A text of exactly count characters, of words of four: Go's makeWords.
static const char *words(uint32_t count) {
    static char made[256];
    for (uint32_t i = 0; i < count; i++) made[i] = i % 5 == 4 ? ' ' : "word"[i % 5];
    made[count] = 0;
    return made;
}

// ---- trees, as layout_tests.c builds them

typedef struct tree {
    ui_item items[MOST];
    cog_ui_element elements[MOST];
    uint32_t parents[MOST];
    uint32_t count;
} tree;

static uint32_t add(tree *t, uint32_t parent, cog_ui_element element) {
    uint32_t i = t->count++;
    t->elements[i] = element;
    t->items[i] = (ui_item){.entity = {i + 1, 1}, .element = &t->elements[i], .length = 1, .baseline = -1};
    t->parents[i] = parent;
    if (parent != NONE) t->items[parent].children++;
    for (uint32_t p = parent; p != NONE; p = t->parents[p]) t->items[p].length++;
    return i;
}

// Adds an element showing a new text of string under parent, wrapping it: Go's declareWrapped, with the flags cog
// needs for its size to be its text's where element sets none.
static uint32_t add_wrapped(tree *t, uint32_t parent, const char *string, cog_ui_element element) {
    element.text = text_in(string, (cog_gfx_text_style){.size = 20});
    element.flags |= COG_UI_WRAP;
    if (!element.width) element.flags |= COG_UI_AUTO_WIDTH;
    if (!element.height) element.flags |= COG_UI_AUTO_HEIGHT;
    return add(t, parent, element);
}

static void lay_out(tree *t, uint32_t root, cog_rect area) {
    bool logged = false;
    ui_layout(&t->items[root], area, 1, &logged);
    CHECK(!logged);
}

static void check_rect(cog_rect expected, cog_rect actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
    CHECK_EQ_FLOAT(expected.w, actual.w, 0);
    CHECK_EQ_FLOAT(expected.h, actual.h, 0);
}

static const cog_ui_element column = {.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL};
static const cog_ui_element row = {.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL};

// ---- labels

// A label is as large as its line with AUTO, and as the game sets it without.
STAND_IN_TEST(layout_sizes_a_label_by_its_text_with_auto_alone) {
    tree t = {};
    uint32_t root = add(&t, NONE, column);
    uint32_t sized = add(&t, root,
                         (cog_ui_element){.text = text_in("Healing potion", (cog_gfx_text_style){.size = 20}),
                                          .flags = COG_UI_AUTO_SIZE, .padding = {1, 2, 3, 4}});
    uint32_t set = add(&t, root, (cog_ui_element){.text = text_in("Sword", (cog_gfx_text_style){.size = 20}),
                                                  .width = 30, .height = 10});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 144, 26}, t.items[sized].box.rect);
    check_rect((cog_rect){1, 2, 140, 20}, t.items[sized].text);
    check_rect((cog_rect){0, 26, 30, 10}, t.items[set].box.rect);
    // A text wider than its box lies at its start.
    check_rect((cog_rect){0, 26, 50, 20}, t.items[set].text);
    CHECK_EQ_UINT(0, writes);
}

// A sprite shows in a text's place, so the text gives no size.
STAND_IN_TEST(layout_measures_no_text_where_the_element_shows_a_sprite) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.sprite = {1}, .text = text_in("Sword", (cog_gfx_text_style){.size = 20}),
                                         .flags = COG_UI_AUTO_SIZE | COG_UI_WRAP});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 0, 0}, t.items[root].box.rect);
    CHECK_EQ_UINT(0, writes);
}

// A text without COG_UI_WRAP is only read: the max_width the game set holds, and its size is the text's at it.
STAND_IN_TEST(layout_keeps_the_games_max_width_on_a_label_without_wrap) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 60, .flags = COG_UI_AUTO_HEIGHT});
    cog_gfx_text text = text_in(words(20), (cog_gfx_text_style){.size = 20, .max_width = 100});
    uint32_t label = add(&t, root, (cog_ui_element){.text = text, .flags = COG_UI_AUTO_SIZE});
    lay_out(&t, root, screen);
    CHECK_EQ_UINT(0, writes);
    CHECK_EQ_FLOAT(100, texts[text.id - 1].style.max_width, 0);
    // Two words a line at 100, so two lines, its whole line its minimum: it sticks out of its parent.
    check_rect((cog_rect){0, 0, 100, 40}, t.items[label].box.rect);
    check_rect((cog_rect){0, 0, 60, 40}, t.items[root].box.rect);
}

// ---- wrapping

// The ticket's: a wrapping label in a box that narrows wraps again, and while nothing changes nothing is written.
STAND_IN_TEST(layout_wraps_a_label_again_as_its_box_narrows_and_writes_nothing_while_still) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 300, .flags = COG_UI_AUTO_HEIGHT});
    uint32_t label = add_wrapped(&t, root, words(50), (cog_ui_element){});
    cog_gfx_text text = t.elements[label].text;
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 300, 40}, t.items[label].box.rect);
    CHECK_EQ_FLOAT(300, texts[text.id - 1].style.max_width, 0);
    CHECK_EQ_UINT(1, writes);
    CHECK_EQ_FLOAT(300, t.items[label].wrapped, 0);
    lay_out(&t, root, screen);
    CHECK_EQ_UINT(1, writes);
    CHECK_EQ_FLOAT(-1, t.items[label].wrapped, 0);
    t.elements[root].width = 150;
    lay_out(&t, root, screen);
    CHECK_EQ_UINT(2, writes);
    CHECK_EQ_FLOAT(150, texts[text.id - 1].style.max_width, 0);
    check_rect((cog_rect){0, 0, 150, 80}, t.items[label].box.rect);
    check_rect((cog_rect){0, 0, 150, 80}, t.items[root].box.rect);
    lay_out(&t, root, screen);
    CHECK_EQ_UINT(2, writes);
}

// Go's TestACappedListIsAsWideAsItsLongestItemAndWrapsWhatIsWider: a list with a maximum width, its items stretched
// across it, is widened by its longest item and limited by its maximum, where that item wraps and the list grows.
STAND_IN_TEST(layout_widens_a_capped_list_by_its_longest_item_and_wraps_what_is_wider) {
    const struct {
        uint32_t longest;
        float width, height;
    } cases[] = {{20, 200, 20}, {50, 300, 40}, {90, 300, 60}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        forget_texts();
        tree t = {};
        cog_ui_element list = column;
        list.max_width = 300;
        list.align_x = COG_UI_STRETCH;
        uint32_t root = add(&t, NONE, list);
        uint32_t sword = add_wrapped(&t, root, "Sword", (cog_ui_element){});
        uint32_t potion = add_wrapped(&t, root, "Healing potion", (cog_ui_element){});
        uint32_t longest = add_wrapped(&t, root, words(cases[i].longest), (cog_ui_element){});
        lay_out(&t, root, screen);
        check_rect((cog_rect){0, 0, cases[i].width, 40 + cases[i].height}, t.items[root].box.rect);
        check_rect((cog_rect){0, 0, cases[i].width, 20}, t.items[sword].box.rect);
        check_rect((cog_rect){0, 20, cases[i].width, 20}, t.items[potion].box.rect);
        check_rect((cog_rect){0, 40, cases[i].width, cases[i].height}, t.items[longest].box.rect);
    }
}

// Go's TestAWrappedTooltipSizesItselfFromAMaximumWidthAlone.
STAND_IN_TEST(layout_sizes_a_wrapped_tooltip_from_a_maximum_width_alone) {
    const struct {
        uint32_t characters;
        cog_rect tooltip, text;
    } cases[] = {{9, {0, 0, 102, 32}, {6, 6, 90, 20}}, {60, {0, 0, 220, 72}, {6, 6, 208, 60}}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        forget_texts();
        tree t = {};
        cog_ui_element tooltip = column;
        tooltip.padding = (cog_insets){6, 6, 6, 6};
        tooltip.max_width = 220;
        uint32_t root = add(&t, NONE, tooltip);
        uint32_t text = add_wrapped(&t, root, words(cases[i].characters), (cog_ui_element){});
        lay_out(&t, root, screen);
        check_rect(cases[i].tooltip, t.items[root].box.rect);
        check_rect(cases[i].text, t.items[text].box.rect);
    }
}

// Go's TestARelativeCapWrapsTextAndTheElementAroundItGrows.
STAND_IN_TEST(layout_wraps_text_under_a_maximum_share_and_grows_what_is_around_it) {
    tree t = {};
    cog_ui_element capped = column;
    capped.max_width_share = 0.5f;
    uint32_t first = add(&t, NONE, capped);
    uint32_t first_text = add_wrapped(&t, first, words(50), (cog_ui_element){});
    // The column is sized from its text's whole line, and the cap applies afterwards.
    uint32_t second = add(&t, NONE, column);
    uint32_t second_text = add_wrapped(&t, second, words(50), (cog_ui_element){.max_width_share = 0.5f});
    lay_out(&t, first, (cog_rect){0, 0, 640, 360});
    lay_out(&t, second, (cog_rect){0, 0, 640, 360});
    check_rect((cog_rect){0, 0, 320, 40}, t.items[first].box.rect);
    check_rect((cog_rect){0, 0, 320, 40}, t.items[first_text].box.rect);
    check_rect((cog_rect){0, 0, 500, 40}, t.items[second].box.rect);
    check_rect((cog_rect){0, 0, 250, 40}, t.items[second_text].box.rect);
}

// Go's TestTextsShrunkInARowGrowTaller.
STAND_IN_TEST(layout_grows_texts_shrunk_in_a_row_taller) {
    tree t = {};
    cog_ui_element set = row;
    set.flags = COG_UI_AUTO_HEIGHT;
    set.width = 400;
    uint32_t root = add(&t, NONE, set);
    uint32_t first = add_wrapped(&t, root, words(50), (cog_ui_element){});
    uint32_t second = add_wrapped(&t, root, words(30), (cog_ui_element){});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 400, 60}, t.items[root].box.rect);
    check_rect((cog_rect){0, 0, 200, 60}, t.items[first].box.rect);
    check_rect((cog_rect){200, 0, 200, 40}, t.items[second].box.rect);
}

// Go's TestAHeightForWidthIsAskedOfTheContentBoxAtItsFinalWidth, but its second element, of a share of padding, which
// cog leaves out.
STAND_IN_TEST(layout_wraps_a_text_at_its_content_boxs_final_width) {
    tree t = {};
    uint32_t root = add(&t, NONE, column);
    uint32_t text = add_wrapped(&t, root, words(40), (cog_ui_element){.width = 120, .padding = {10, 5, 10, 5}});
    lay_out(&t, root, screen);
    // A content box 100 wide, two words a line.
    check_rect((cog_rect){0, 0, 120, 90}, t.items[text].box.rect);
    CHECK_EQ_FLOAT(100, texts[t.elements[text].text.id - 1].style.max_width, 0);
}

// Go's TestATextIsNotShrunkBelowTheHeightItGivesButASizeSetBeatsIt: a taller sibling gives way.
STAND_IN_TEST(layout_shrinks_no_text_below_its_height_but_a_size_set_beats_it) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.layout = COG_UI_VERTICAL, .width = 100, .height = 60});
    uint32_t text = add_wrapped(&t, root, words(20), (cog_ui_element){});
    uint32_t tall = add(&t, root, (cog_ui_element){.width = 10, .height = 100});
    uint32_t set = add_wrapped(&t, NONE, words(20), (cog_ui_element){.width = 100, .height = 10});
    lay_out(&t, root, screen);
    lay_out(&t, set, screen);
    check_rect((cog_rect){0, 0, 100, 40}, t.items[text].box.rect);
    check_rect((cog_rect){0, 40, 10, 20}, t.items[tall].box.rect);
    check_rect((cog_rect){0, 0, 100, 10}, t.items[set].box.rect);
}

// A Chinese label with no spaces, measured by gfx, shrinks into a row three characters wide and wraps there, where its
// whole sentence would stick out.
TEST_CHILD(chinese_label) {
    test_compose_headless();
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_text_style style = {.size = 20};
    cog_gfx_text three = gfx_api->text_create(core_api->new_resource_id(), font, "造成1", &style);
    cog_gfx_text label = gfx_api->text_create(core_api->new_resource_id(), font, "造成1点伤害。", &style);
    cog_vec2 size = gfx_api->text_get_info(three).size;
    CHECK(size.x > 0);
    tree t = {};
    cog_ui_element set = row;
    set.flags = COG_UI_AUTO_HEIGHT;
    set.width = size.x;
    uint32_t root = add(&t, NONE, set);
    uint32_t shrunk = add(&t, root, (cog_ui_element){.text = label, .flags = COG_UI_AUTO_SIZE | COG_UI_WRAP});
    lay_out(&t, root, screen);
    // "造成1", "点伤" and "害。", their height rounded up to a whole unit as layout rounds a text's.
    CHECK_EQ_FLOAT(size.x, t.items[shrunk].box.rect.w, 1e-3);
    CHECK_EQ_FLOAT(ceilf(3 * size.y), t.items[shrunk].box.rect.h, 1e-3);
}

TEST(layout_shrinks_a_chinese_label_below_its_whole_sentence_and_wraps_it) {
    struct test_child child;
    SPAWN(chinese_label, &child);
    check_child(&child);
}

// ---- baselines

// Go's TestABaselineIsOfTheContentBoxBelowThePadding, its text centred down its box by align_y, as Go's labels were:
// two lines in a content box 60 tall put the first line's baseline 25 below its top, and the padding 3 above that.
STAND_IN_TEST(layout_finds_a_texts_baseline_in_its_content_box_below_its_padding) {
    tree t = {};
    cog_ui_element on_baseline = row;
    on_baseline.align_y = COG_UI_BASELINE;
    uint32_t root = add(&t, NONE, on_baseline);
    uint32_t text = add_wrapped(&t, root, words(20),
                                (cog_ui_element){.width = 104, .height = 66, .padding = {2, 3, 2, 3},
                                                 .align_y = COG_UI_CENTER});
    uint32_t glyphs = add(&t, root, (cog_ui_element){.width = 10, .height = 20});
    t.items[glyphs].baseline = 15;
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 104, 66}, t.items[text].box.rect);
    check_rect((cog_rect){2, 13, 100, 40}, t.items[text].text);
    check_rect((cog_rect){104, 13, 10, 20}, t.items[glyphs].box.rect);
}

// Go's TestARowsMinimumHeightHoldsItsChildrenOnTheirBaseline: a row squeezed by its column stops where it still holds
// what sits on its baseline. Its texts sit at their tops, and Go's centred, which in boxes as tall as they are is the
// same.
STAND_IN_TEST(layout_holds_texts_on_a_squeezed_rows_baseline) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.layout = COG_UI_VERTICAL, .flags = COG_UI_AUTO_WIDTH,
                                                   .height = 120});
    cog_ui_element on_baseline = row;
    on_baseline.align_y = COG_UI_BASELINE;
    uint32_t line = add(&t, root, on_baseline);
    uint32_t first = add_wrapped(&t, line, "word", (cog_ui_element){});
    uint32_t padded = add_wrapped(&t, line, "word", (cog_ui_element){.padding = {0, 30, 0, 0}});
    uint32_t narrow = add_wrapped(&t, line, words(14), (cog_ui_element){.width = 40});
    uint32_t box = add(&t, root, (cog_ui_element){.width = 10, .height = 50});
    lay_out(&t, root, screen);
    // The baseline lies 45 down, and the third text reaches 45 below it.
    check_rect((cog_rect){0, 0, 120, 90}, t.items[line].box.rect);
    check_rect((cog_rect){0, 30, 40, 20}, t.items[first].box.rect);
    check_rect((cog_rect){40, 0, 40, 50}, t.items[padded].box.rect);
    check_rect((cog_rect){80, 30, 40, 60}, t.items[narrow].box.rect);
    check_rect((cog_rect){0, 90, 10, 30}, t.items[box].box.rect);
}

// ---- a text in a larger box

// It sits by the element's own alignment, as a child would; a wrapped block is as wide as the box.
STAND_IN_TEST(layout_places_a_text_in_a_larger_box_by_the_elements_alignment) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 400, .height = 300});
    uint32_t end = add(&t, root,
                       (cog_ui_element){.text = text_in("word", (cog_gfx_text_style){.size = 20}), .width = 200,
                                        .height = 100, .align_x = COG_UI_END, .align_y = COG_UI_CENTER});
    uint32_t wrapped =
        add_wrapped(&t, root, "word word", (cog_ui_element){.width = 200, .height = 100, .align_y = COG_UI_END});
    lay_out(&t, root, screen);
    check_rect((cog_rect){160, 40, 40, 20}, t.items[end].text);
    check_rect((cog_rect){0, 80, 200, 20}, t.items[wrapped].text);
}

// ---- wrapping to a ratio

// The ticket's: a paragraph with an aspect of 3 picks the narrowest width at least that ratio, and searches again only
// once its string changes.
STAND_IN_TEST(layout_wraps_a_paragraph_to_its_aspect_and_searches_again_only_once_its_string_changes) {
    tree t = {};
    uint32_t root = add(&t, NONE, column);
    uint32_t paragraph = add_wrapped(&t, root, words(100), (cog_ui_element){.aspect = 3});
    cog_gfx_text text = t.elements[paragraph].text;
    lay_out(&t, root, screen);
    // Five words a line at 240, four lines; at any narrower width five lines, too tall.
    check_rect((cog_rect){0, 0, 240, 80}, t.items[paragraph].box.rect);
    CHECK_EQ_FLOAT(240, texts[text.id - 1].style.max_width, 0);
    CHECK(writes > 2);
    uint32_t searched = writes;
    lay_out(&t, root, screen);
    lay_out(&t, root, screen);
    CHECK_EQ_UINT(searched, writes);
    check_rect((cog_rect){0, 0, 240, 80}, t.items[paragraph].box.rect);
    // Another string: one line of 20 characters is 200 by 20, wide enough.
    stand_in_update(text, words(20), nullptr);
    searched = writes;
    lay_out(&t, root, screen);
    CHECK(writes > searched);
    check_rect((cog_rect){0, 0, 120, 40}, t.items[paragraph].box.rect);
}

// A text whose measures change while its width is searched, as where an icon's shape arrives on another thread, is
// searched again by the next layout, and then no more.
STAND_IN_TEST(layout_searches_an_aspects_width_again_where_the_text_changed_meanwhile) {
    tree t = {};
    uint32_t root = add(&t, NONE, column);
    uint32_t paragraph = add_wrapped(&t, root, words(20), (cog_ui_element){.aspect = 3});
    arriving = words(100);
    lay_out(&t, root, screen);
    CHECK(!arriving);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 240, 80}, t.items[paragraph].box.rect);
    uint32_t searched = writes;
    lay_out(&t, root, screen);
    CHECK_EQ_UINT(searched, writes);
}

// The width it picks stays within its maximum and its room, whatever ratio that leaves it.
STAND_IN_TEST(layout_wraps_a_paragraph_to_its_aspect_within_its_maximum_and_its_room) {
    tree t = {};
    uint32_t room = add(&t, NONE, (cog_ui_element){.layout = COG_UI_VERTICAL, .width = 200, .height = 300});
    uint32_t in_room = add_wrapped(&t, room, words(100), (cog_ui_element){.aspect = 3});
    uint32_t capped = add(&t, NONE, column);
    uint32_t under_cap = add_wrapped(&t, capped, words(100), (cog_ui_element){.aspect = 3, .max_width = 220});
    lay_out(&t, room, screen);
    lay_out(&t, capped, screen);
    check_rect((cog_rect){0, 0, 200, 100}, t.items[in_room].box.rect);
    check_rect((cog_rect){0, 0, 220, 100}, t.items[under_cap].box.rect);
}

// ---- texts in wrapping layouts and grids

// Go's TestAWrappingVerticalsColumnsAreNotBrokenAgain: a wrapping vertical breaks its columns by its texts' heights
// with nothing wrapped, one line each, and not again once they wrap at its width and grow taller, so they run past its
// bottom, and nothing is written on a text before its width is final.
STAND_IN_TEST(layout_breaks_a_wrapping_verticals_columns_by_its_texts_unwrapped_and_not_again) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_WRAP, .layout = COG_UI_VERTICAL, .width = 100, .height = 50});
    uint32_t first = add_wrapped(&t, root, words(20), (cog_ui_element){});
    uint32_t second = add_wrapped(&t, root, words(20), (cog_ui_element){});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 100, 40}, t.items[first].box.rect);
    check_rect((cog_rect){0, 40, 100, 40}, t.items[second].box.rect);
    check_rect((cog_rect){0, 0, 100, 50}, t.items[root].box.rect);
    CHECK_EQ_UINT(2, writes);
}

// Go's TestAGridChoosingByAHeightCountsWhatEachChildHolds, its text not yet wrapped: three lines of 20 at its width,
// and one before it has any, so two rows of it fit in 45.
STAND_IN_TEST(layout_shapes_a_grid_by_a_height_from_its_texts_unwrapped) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_GRID, .height = 45});
    uint32_t cells[4];
    for (int i = 0; i < 4; i++) cells[i] = add_wrapped(&t, root, words(14), (cog_ui_element){.width = 40});
    lay_out(&t, root, screen);
    // Filled column by column: the second under the first, the third beside it.
    CHECK(t.items[cells[1]].box.rect.y > t.items[cells[0]].box.rect.y);
    CHECK_EQ_FLOAT(t.items[cells[0]].box.rect.x, t.items[cells[1]].box.rect.x, 0);
    CHECK_EQ_FLOAT(t.items[cells[0]].box.rect.y, t.items[cells[2]].box.rect.y, 0);
    CHECK(t.items[cells[2]].box.rect.x > t.items[cells[0]].box.rect.x);
    CHECK_EQ_FLOAT(60, t.items[cells[0]].box.rect.h, 0);
}

// Go's TestAGridsCellsAreSizedByVisualsAtAScale, at 150% as at 100%: the text's column gives by its room above its
// widest word, as the box's by all of it, and the text is as tall as it is at the width in units its column got; a
// share of its cell, 16 by 10 units, which is 24 by 15 pixels, has a part of a pixel rounded up.
STAND_IN_TEST(layout_sizes_a_grids_cells_by_their_texts_at_a_scale) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_GRID, .columns = 2,
                                         .width = 120});
    uint32_t text = add_wrapped(&t, root, words(20), (cog_ui_element){});
    uint32_t wide = add(&t, root, (cog_ui_element){.width = 40, .height = 10});
    add(&t, root, (cog_ui_element){.width = 10, .height = 10});
    uint32_t share = add(&t, root, (cog_ui_element){.width_share = 0.35f, .height_share = 1});
    bool logged = false;
    ui_layout(&t.items[root], screen, 1.5f, &logged);
    CHECK(!logged);
    check_rect((cog_rect){0, 0, 104, 40}, t.items[text].box.rect);
    check_rect((cog_rect){104, 0, 16, 10}, t.items[wide].box.rect);
    CHECK_EQ_FLOAT(104, t.items[share].box.rect.x, 1e-4f);
    CHECK_EQ_FLOAT(40, t.items[share].box.rect.y, 1e-4f);
    CHECK_EQ_FLOAT(9 / 1.5f, t.items[share].box.rect.w, 1e-4f);
    CHECK_EQ_FLOAT(10, t.items[share].box.rect.h, 1e-4f);
    check_rect((cog_rect){0, 0, 120, 50}, t.items[root].box.rect);
}
