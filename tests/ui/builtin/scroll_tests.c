// Scroll areas in layout, at ui's private seam (architecture.md, UI, Scroll areas; Testing): along a scrolled axis the
// parent seeing the content's size and a minimum of 0, the content never shrunk and stretched only into the visible
// box, which its shares, edges, wrapping and grid shapes go by, how far an area can go, as far as what it holds
// reaches, its own text and sprite included, the position held within that and drawn on whole pixels, what floats
// staying put, what it shows moved and cut to its box, and baselines found from the content whatever its position.
// They are Go's tests at 6986f91c (libs/ui/scroll_test.go), each named where it is ported, with its numbers, but where
// cog changed, which each says. Throughout: cog has no IDs, so an area is an item and its position is item->scroll, as
// ui_api->update reads it from cog_ui_scroll, given before the layout; Go's elements were as large as their content
// where cog's need AUTO; and Go's visual's content box, which it was told of, is the item's inner rectangle, and its
// ContentClip whether it can scroll at all, which derives its cog_clip. Texts are measured with Go's stand-in font,
// each character 10 wide and a line 20 high, its baseline 15 below the line's top, as text_tests.c's.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "test.h"
#include "run.h"
#include "ui/stand_ins.h"

#include <float.h>
#include <math.h>
#include <string.h>

enum { NONE = UINT32_MAX, MOST = 48, TEXTS = 8 };

static const cog_rect screen = {0, 0, 800, 600};

// ---- the stand-in font: a text is one line of words split at spaces, wrapping between them

static struct {
    char string[256];
    cog_gfx_text_style style;
    uint64_t revision;
} texts[TEXTS];
static uint32_t text_count;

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
    if (string) snprintf(texts[text.id - 1].string, sizeof texts[0].string, "%s", string);
    if (style && memcmp(style, &texts[text.id - 1].style, sizeof *style)) {
        texts[text.id - 1].style = *style;
        texts[text.id - 1].revision++;
    }
}

// A test over the stand-in font, in a child composed with gfx's text calls stood in by its own (ui/stand_ins.h), which
// ui's layout reaches through the registry.
#define STAND_IN_TEST(name)                                                                                            \
    static void body_##name(void);                                                                                     \
    TEST_CHILD(name##_child) {                                                                                         \
        cog_plugin_register_builtins();                                                                                \
        test_stand_ins.text_get_info = stand_in_info;                                                                  \
        test_stand_ins.text_update = stand_in_update;                                                                  \
        test_compose_stand_ins();                                                                                      \
        body_##name();                                                                                                 \
    }                                                                                                                  \
    TEST(name) {                                                                                                       \
        struct test_child child;                                                                                       \
        SPAWN(name##_child, &child);                                                                                   \
        check_child(&child);                                                                                           \
    }                                                                                                                  \
    static void body_##name(void)

static cog_gfx_text text_in(const char *string) {
    uint32_t i = text_count++;
    snprintf(texts[i].string, sizeof texts[i].string, "%s", string);
    texts[i].style = (cog_gfx_text_style){.size = 20};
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

// Adds element under the item at parent, NONE for a root, giving its index.
static uint32_t add(tree *t, uint32_t parent, cog_ui_element element) {
    uint32_t i = t->count++;
    t->elements[i] = element;
    t->items[i] = (ui_item){.entity = {i + 1, 1}, .element = &t->elements[i], .length = 1, .baseline = -1};
    t->parents[i] = parent;
    if (parent != NONE) t->items[parent].children++;
    for (uint32_t p = parent; p != NONE; p = t->parents[p]) t->items[p].length++;
    return i;
}

// Lays out the root at root in screen at pixels to a unit, 0 for a free root, rounding nothing, and cuts it.
static void lay_out_at(tree *t, uint32_t root, float pixels) {
    bool logged = false;
    ui_layout(&t->items[root], screen, pixels, &logged);
    ui_clip(&t->items[root]);
}

static void lay_out(tree *t, uint32_t root) {
    lay_out_at(t, root, 1);
}

static void check_rect_at(cog_rect expected, cog_rect actual, const char *file, int line) {
    char message[160];
    snprintf(message, sizeof message, "{%g, %g, %g, %g}, want {%g, %g, %g, %g}", (double)actual.x, (double)actual.y,
             (double)actual.w, (double)actual.h, (double)expected.x, (double)expected.y, (double)expected.w,
             (double)expected.h);
    test_check(expected.x == actual.x && expected.y == actual.y && expected.w == actual.w && expected.h == actual.h,
               file, line, message);
}

#define CHECK_RECT(expected, actual) check_rect_at((expected), (actual), __FILE__, __LINE__)

// Checks that the area at i is at position and can go range: Go's expectPosition.
#define CHECK_SCROLL(t, i, position_x, position_y, range_x, range_y)                                                  \
    do {                                                                                                               \
        CHECK_EQ_FLOAT((position_x), (t)->items[i].scroll.x, 0);                                                       \
        CHECK_EQ_FLOAT((position_y), (t)->items[i].scroll.y, 0);                                                       \
        CHECK_EQ_FLOAT((range_x), (t)->items[i].range.x, 0);                                                           \
        CHECK_EQ_FLOAT((range_y), (t)->items[i].range.y, 0);                                                           \
    } while (0)

static cog_ui_element box(float width, float height) {
    return (cog_ui_element){.width = width, .height = height};
}

// An element of layout as large as its content, with flags more.
static cog_ui_element container(uint8_t layout, uint32_t flags) {
    return (cog_ui_element){.layout = layout, .flags = COG_UI_AUTO_SIZE | flags};
}

// Adds count boxes of 20 by 20 under parent, giving the first's index: Go's declareRows.
static uint32_t add_rows(tree *t, uint32_t parent, uint32_t count) {
    uint32_t first = t->count;
    for (uint32_t i = 0; i < count; i++) add(t, parent, box(20, 20));
    return first;
}

// Adds under parent a vertical of count rows, up to height high, that scrolls along Y, element giving the rest: Go's
// declareList. Its first row is the item after it.
static uint32_t add_list(tree *t, uint32_t parent, uint32_t count, float height, cog_ui_element element) {
    element.layout = COG_UI_VERTICAL;
    element.flags |= COG_UI_AUTO_SIZE | COG_UI_SCROLL_Y;
    element.max_height = height;
    uint32_t list = add(t, parent, element);
    add_rows(t, list, count);
    return list;
}

// Adds a stand-in for a sprite with no 9-slice, keeping its ratio, under parent: Go's declareImage.
static uint32_t add_image(tree *t, uint32_t parent, float width, float height, cog_ui_element element) {
    uint32_t i = add(t, parent, element);
    t->items[i].visual = (cog_vec2){width, height};
    t->items[i].visual_ratio = width / height;
    return i;
}

// Adds an element showing a new stand-in text of string under parent, wrapping it: Go's declareWrapped, AUTO where
// element sets no size.
static uint32_t add_wrapped(tree *t, uint32_t parent, const char *string, cog_ui_element element) {
    element.text = text_in(string);
    element.flags |= COG_UI_WRAP;
    if (!element.width) element.flags |= COG_UI_AUTO_WIDTH;
    if (!element.height) element.flags |= COG_UI_AUTO_HEIGHT;
    return add(t, parent, element);
}

// Adds a stand-in for a line of text 10 wide and height high, its baseline ascent below its top: Go's declareGlyphs.
static uint32_t add_glyphs(tree *t, uint32_t parent, float height, float ascent) {
    uint32_t i = add(t, parent, box(10, height));
    t->items[i].baseline = ascent;
    return i;
}

// An element placed at x, y by its left and top edges, element giving the rest.
static cog_ui_element at(cog_ui_element element, float x, float y) {
    element.flags |= COG_UI_LEFT | COG_UI_TOP;
    element.edges.left = x;
    element.edges.top = y;
    return element;
}

// ---- how large an area is

// Go's TestAListGrowsWithItsContentUpToItsMaximumAndThenScrolls.
TEST(scroll_list_grows_with_its_content_up_to_its_maximum_and_then_scrolls) {
    const struct {
        uint32_t rows;
        float height, range;
    } cases[] = {{0, 0, 0}, {3, 60, 0}, {5, 100, 0}, {8, 100, 60}};
    for (uint32_t c = 0; c < 4; c++) {
        tree t = {};
        uint32_t list = add_list(&t, NONE, cases[c].rows, 100, (cog_ui_element){.min_width = 20});
        lay_out(&t, list);
        CHECK_RECT(((cog_rect){0, 0, 20, cases[c].height}), t.items[list].box.rect);
        CHECK_SCROLL(&t, list, 0, 0, 0, cases[c].range);
    }
}

// Go's TestAScrollAreaGivesUpRoomDownToNothingUnlessAMinimumIsSet: the list's parent sees its content's size and
// nothing of its minimum, so it gives up room before the header and the footer, which keep their minimums. Go's
// 9-slice visuals with minimums are elements as large as their minimum, whose content can shrink from 20 to nothing.
TEST(scroll_area_gives_up_room_down_to_nothing_unless_a_minimum_is_set) {
    tree t = {};
    uint32_t screen_root = add(&t, NONE, box(800, 600));
    uint32_t lists[3];
    const float heights[3] = {150, 40, 40}, lefts[3] = {0, 50, 100}, minimums[3] = {0, 0, 25};
    uint32_t headers[3], footers[3];
    for (uint32_t c = 0; c < 3; c++) {
        uint32_t column = add(&t, screen_root,
                              at((cog_ui_element){.layout = COG_UI_VERTICAL, .flags = COG_UI_AUTO_WIDTH,
                                                  .height = heights[c]},
                                 lefts[c], 0));
        headers[c] = add(&t, column, (cog_ui_element){.width = 20, .height = 30, .min_height = 30});
        lists[c] = add(&t, column, (cog_ui_element){.layout = COG_UI_VERTICAL,
                                                    .flags = COG_UI_AUTO_SIZE | COG_UI_SCROLL_Y,
                                                    .max_height = 500,
                                                    .min_height = minimums[c]});
        for (uint32_t r = 0; r < 10; r++)
            add(&t, lists[c], (cog_ui_element){.width = 20, .height = 20, .min_width = 20, .min_height = 20});
        footers[c] = add(&t, column, (cog_ui_element){.width = 20, .height = 30, .min_height = 30});
    }
    lay_out(&t, screen_root);
    CHECK_RECT(((cog_rect){0, 0, 20, 30}), t.items[headers[0]].box.rect);
    CHECK_RECT(((cog_rect){0, 30, 20, 90}), t.items[lists[0]].box.rect);
    CHECK_RECT(((cog_rect){0, 120, 20, 30}), t.items[footers[0]].box.rect);
    CHECK_RECT(((cog_rect){50, 30, 20, 0}), t.items[lists[1]].box.rect);
    CHECK_RECT(((cog_rect){100, 30, 20, 25}), t.items[lists[2]].box.rect);
}

// ---- what it holds

// Go's TestContentIsNeverShrunkAndOnlyStretchedIntoTheVisibleBox: along the axis it scrolls, what an area holds is as
// long as it asks to be, however it is laid out, and stretched as far as the visible box alone; along the other it is
// shrunk. Go's shrink weights are not cog's, so the last case has two boxes alone; a spacer is cog's stretch along both
// axes.
TEST(scroll_content_is_never_shrunk_and_only_stretched_into_the_visible_box) {
    const cog_ui_element area = {.width = 100, .height = 100};
    tree t = {};
    cog_ui_element e = area;
    uint32_t a, one, two;

    // A line.
    e.layout = COG_UI_VERTICAL, e.flags = COG_UI_SCROLL_Y;
    a = add(&t, NONE, e);
    one = add(&t, a, box(300, 80));
    two = add(&t, a, (cog_ui_element){.width = 20, .height = 80, .stretch_y = 1});
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){0, 0, 100, 100}), t.items[a].box.rect);
    CHECK_RECT(((cog_rect){0, 0, 100, 80}), t.items[one].box.rect);
    CHECK_RECT(((cog_rect){0, 80, 20, 80}), t.items[two].box.rect);

    // A line with room to spare.
    t = (tree){};
    a = add(&t, NONE, e);
    one = add(&t, a, box(20, 30));
    two = add(&t, a, (cog_ui_element){.width = 20, .height = 30, .stretch_y = 1});
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){0, 0, 20, 30}), t.items[one].box.rect);
    CHECK_RECT(((cog_rect){0, 30, 20, 70}), t.items[two].box.rect);

    // Across a line.
    t = (tree){};
    e = area, e.layout = COG_UI_VERTICAL, e.flags = COG_UI_SCROLL_X, e.align_x = COG_UI_STRETCH;
    a = add(&t, NONE, e);
    one = add(&t, a, box(300, 80));
    two = add(&t, a, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 80});
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){0, 0, 300, 50}), t.items[one].box.rect);
    CHECK_RECT(((cog_rect){0, 50, 100, 50}), t.items[two].box.rect);

    // An overlay.
    t = (tree){};
    e = area, e.flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y;
    a = add(&t, NONE, e);
    one = add(&t, a, box(300, 80));
    two = add(&t, a, (cog_ui_element){.flags = COG_UI_FILL});
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){0, 0, 300, 80}), t.items[one].box.rect);
    CHECK_RECT(((cog_rect){0, 0, 100, 100}), t.items[two].box.rect);

    // A grid.
    t = (tree){};
    e = area, e.layout = COG_UI_GRID, e.columns = 1, e.flags = COG_UI_SCROLL_Y;
    a = add(&t, NONE, e);
    one = add(&t, a, box(80, 80));
    two = add(&t, a, box(80, 80));
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){0, 0, 80, 80}), t.items[one].box.rect);
    CHECK_RECT(((cog_rect){0, 80, 80, 80}), t.items[two].box.rect);

    // A grid with room to spare.
    t = (tree){};
    a = add(&t, NONE, e);
    one = add(&t, a, (cog_ui_element){.stretch_x = 1, .stretch_y = 1});
    two = add(&t, a, (cog_ui_element){.stretch_x = 1, .stretch_y = 1});
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){0, 0, 100, 50}), t.items[one].box.rect);
    CHECK_RECT(((cog_rect){0, 50, 100, 50}), t.items[two].box.rect);

    // A grid's cell, none of the visible box, its child shrunk into it.
    t = (tree){};
    e.columns = 2;
    a = add(&t, NONE, e);
    one = add(&t, a, box(80, 150));
    two = add(&t, a, (cog_ui_element){.width = 5, .height_share = 2});
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){0, 0, 80, 150}), t.items[one].box.rect);
    CHECK_RECT(((cog_rect){94, 0, 5, 150}), t.items[two].box.rect);

    // What keeps its ratio.
    t = (tree){};
    e = area, e.flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y;
    a = add(&t, NONE, e);
    one = add_image(&t, a, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 150});
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){0, 0, 300, 150}), t.items[one].box.rect);

    // Columns.
    t = (tree){};
    e = area, e.layout = COG_UI_VERTICAL, e.flags = COG_UI_WRAP | COG_UI_SCROLL_X;
    a = add(&t, NONE, e);
    for (int i = 0; i < 4; i++) add(&t, a, box(80, 50));
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){0, 50, 80, 50}), t.items[a + 2].box.rect);
    CHECK_RECT(((cog_rect){80, 0, 80, 50}), t.items[a + 3].box.rect);

    // Nothing is shrunk.
    t = (tree){};
    e = area, e.layout = COG_UI_HORIZONTAL, e.flags = COG_UI_SCROLL_X;
    a = add(&t, NONE, e);
    one = add(&t, a, box(80, 20));
    two = add(&t, a, box(80, 20));
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){0, 0, 80, 20}), t.items[one].box.rect);
    CHECK_RECT(((cog_rect){80, 0, 80, 20}), t.items[two].box.rect);
}

// Go's TestAWrappedLineOfAScrollAreaHoldsWhatIsInItToItsHeight: a wrapped line is as tall as what is in it asks to be,
// and holds each in it to that, as a cell does.
TEST(scroll_area_holds_what_is_in_a_wrapped_line_to_its_height) {
    tree t = {};
    uint32_t a = add(&t, NONE,
                     (cog_ui_element){.layout = COG_UI_HORIZONTAL,
                                      .flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP | COG_UI_SCROLL_Y,
                                      .width = 100});
    add(&t, a, box(80, 20));
    uint32_t two = add(&t, a, (cog_ui_element){.width = 5, .height_share = 2});
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){80, 0, 5, 20}), t.items[two].box.rect);
}

// Go's TestTextInASidewaysScrollAreaDoesNotWrapWithoutAWidthOrAMaximum.
STAND_IN_TEST(scroll_text_in_a_sideways_area_wraps_only_at_a_width_or_a_maximum) {
    tree t = {};
    uint32_t a = add(&t, NONE, container(COG_UI_VERTICAL, COG_UI_SCROLL_X));
    t.elements[a].flags &= ~(uint32_t)COG_UI_AUTO_WIDTH;
    t.elements[a].width = 100;
    uint32_t one = add_wrapped(&t, a, words(40), (cog_ui_element){});
    uint32_t two = add_wrapped(&t, a, words(40), (cog_ui_element){.max_width = 200});
    lay_out(&t, a);
    CHECK_RECT(((cog_rect){0, 0, 400, 20}), t.items[one].box.rect);
    CHECK_RECT(((cog_rect){0, 20, 200, 40}), t.items[two].box.rect);
    CHECK_SCROLL(&t, a, 0, 0, 300, 0);
}

// Go's TestTheRoomOfContentIsTheVisibleBox: a share, an edge, a wrapping direction and a grid choosing its shape go by
// what shows of the content.
TEST(scroll_room_of_content_is_the_visible_box) {
    tree t = {};
    uint32_t root = add(&t, NONE, box(800, 600));
    // A share.
    uint32_t list = add(&t, root,
                        (cog_ui_element){.layout = COG_UI_VERTICAL,
                                         .flags = COG_UI_SCROLL_Y,
                                         .width = 100,
                                         .height = 100,
                                         .padding = {.bottom = 20}});
    add(&t, list, box(20, 300));
    uint32_t two = add(&t, list, (cog_ui_element){.width = 20, .height_share = 0.5f});
    // Edges.
    uint32_t overlay = add(&t, root, at(container(COG_UI_OVERLAY, COG_UI_SCROLL_Y), 100, 0));
    t.elements[overlay].flags &= ~(uint32_t)COG_UI_AUTO_HEIGHT;
    t.elements[overlay].height = 100;
    add(&t, overlay, box(20, 300));
    cog_ui_element bottom = box(20, 20);
    bottom.flags = COG_UI_BOTTOM, bottom.edges.bottom = 10;
    uint32_t four = add(&t, overlay, bottom);
    cog_ui_element half = box(20, 20);
    half.flags = COG_UI_TOP, half.edges_share.top = 0.5f;
    uint32_t five = add(&t, overlay, half);
    // A wrapping horizontal.
    uint32_t lines = add(&t, root, at(container(COG_UI_HORIZONTAL, COG_UI_SCROLL_X | COG_UI_WRAP), 0, 100));
    t.elements[lines].flags &= ~(uint32_t)COG_UI_AUTO_WIDTH;
    t.elements[lines].width = 100;
    add(&t, lines, box(60, 20));
    uint32_t seven = add(&t, lines, box(60, 20));
    uint32_t eight = add(&t, lines, box(150, 20));
    // A wrapping vertical.
    uint32_t columns = add(&t, root, at(container(COG_UI_VERTICAL, COG_UI_SCROLL_Y | COG_UI_WRAP), 0, 200));
    t.elements[columns].flags &= ~(uint32_t)COG_UI_AUTO_HEIGHT;
    t.elements[columns].height = 100;
    add(&t, columns, box(20, 60));
    uint32_t ten = add(&t, columns, box(20, 60));
    uint32_t eleven = add(&t, columns, box(20, 150));
    // A grid choosing its shape.
    uint32_t grid = add(&t, root, at(container(COG_UI_GRID, COG_UI_SCROLL_Y), 0, 300));
    t.elements[grid].flags &= ~(uint32_t)COG_UI_AUTO_WIDTH;
    t.elements[grid].width = 100;
    t.elements[grid].max_height = 100;
    for (int i = 0; i < 3; i++) add(&t, grid, box(40, 70));
    // Aligned at the end.
    uint32_t aligned = add(&t, root, at(container(COG_UI_VERTICAL, COG_UI_SCROLL_X), 0, 400));
    t.elements[aligned].flags &= ~(uint32_t)COG_UI_AUTO_WIDTH;
    t.elements[aligned].width = 100;
    add(&t, aligned, box(300, 20));
    cog_ui_element end = box(20, 20);
    end.align_self_x = COG_UI_END;
    uint32_t sixteen = add(&t, aligned, end);
    lay_out(&t, root);

    CHECK_RECT(((cog_rect){0, 300, 20, 40}), t.items[two].box.rect);
    CHECK_SCROLL(&t, list, 0, 0, 0, 260);
    CHECK_RECT(((cog_rect){100, 70, 20, 20}), t.items[four].box.rect);
    CHECK_RECT(((cog_rect){100, 50, 20, 20}), t.items[five].box.rect);
    CHECK_RECT(((cog_rect){0, 120, 60, 20}), t.items[seven].box.rect);
    CHECK_RECT(((cog_rect){0, 140, 150, 20}), t.items[eight].box.rect);
    CHECK_SCROLL(&t, lines, 0, 0, 50, 0);
    CHECK_RECT(((cog_rect){20, 200, 20, 60}), t.items[ten].box.rect);
    CHECK_RECT(((cog_rect){40, 200, 20, 150}), t.items[eleven].box.rect);
    CHECK_SCROLL(&t, columns, 0, 0, 0, 50);
    // The grid takes as many columns as fit its width, and its rows are as tall as they ask.
    CHECK_RECT(((cog_rect){50, 300, 40, 70}), t.items[grid + 2].box.rect);
    CHECK_RECT(((cog_rect){0, 370, 40, 70}), t.items[grid + 3].box.rect);
    CHECK_SCROLL(&t, grid, 0, 0, 0, 40);
    CHECK_RECT(((cog_rect){80, 420, 20, 20}), t.items[sixteen].box.rect);
}

// Go's TestTheContentOfAGridIsAllItsRows: rows set on a grid that no child reaches are part of its content, with their
// gaps; and the last row is as tall as its child asks to be, which a share then makes smaller.
TEST(scroll_content_of_a_grid_is_all_its_rows) {
    tree t = {};
    uint32_t root = add(&t, NONE, box(800, 600));
    cog_ui_element set = container(COG_UI_GRID, COG_UI_SCROLL_Y);
    set.columns = 1, set.rows = 3, set.gap_y = 10, set.max_height = 100;
    uint32_t first = add(&t, root, set);
    add(&t, first, box(20, 90));
    cog_ui_element chosen = container(COG_UI_GRID, COG_UI_SCROLL_Y);
    chosen.columns = 1, chosen.max_height = 100;
    uint32_t second = add(&t, root, chosen);
    add(&t, second, box(20, 90));
    add(&t, second, (cog_ui_element){.width = 20, .height = 90, .height_share = 0.5f});
    lay_out(&t, root);
    CHECK_SCROLL(&t, first, 0, 0, 0, 10);
    CHECK_SCROLL(&t, second, 0, 0, 0, 80);
}

// Go's TestScrolledContentIsMovedAndWhatIgnoresLayoutStays: what floats, Go's IgnoreLayout, stays, and adds nothing to
// the content.
TEST(scroll_moves_its_content_and_what_floats_stays) {
    tree t = {};
    uint32_t list = add(&t, NONE,
                        (cog_ui_element){.layout = COG_UI_VERTICAL,
                                         .flags = COG_UI_SCROLL_Y,
                                         .width = 100,
                                         .height = 100,
                                         .padding = {10, 10, 10, 10}});
    uint32_t one = add(&t, list, box(20, 80));
    uint32_t two = add(&t, list, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 80});
    cog_ui_element floating = box(10, 10);
    floating.flags = COG_UI_FLOATING;
    uint32_t three = add(&t, two, floating);
    uint32_t four = add(&t, two, box(10, 10));
    floating = box(20, 20);
    floating.flags = COG_UI_FLOATING | COG_UI_TOP, floating.edges.top = 200;
    uint32_t five = add(&t, list, floating);
    t.items[list].scroll.y = 30;
    lay_out(&t, list);
    CHECK_RECT(((cog_rect){0, 0, 100, 100}), t.items[list].box.rect);
    CHECK_RECT(((cog_rect){10, -20, 20, 80}), t.items[one].box.rect);
    CHECK_RECT(((cog_rect){10, 60, 10, 80}), t.items[two].box.rect);
    CHECK_RECT(((cog_rect){10, 60, 10, 10}), t.items[three].box.rect);
    CHECK_RECT(((cog_rect){10, 60, 10, 10}), t.items[four].box.rect);
    CHECK_RECT(((cog_rect){0, 200, 20, 20}), t.items[five].box.rect);
    CHECK_SCROLL(&t, list, 0, 30, 0, 80);
}

// Go's TestAVisualsContentBoxIsItsContentsMoved and TestAVisualsContentBoxReachesAsFarAsTheChildrenDo: what an area
// shows itself, a text's block or a sprite in its inner rectangle, holds all of it and is moved, a text wrapping at its
// width, and it is cut to its box where it can scroll; what fits is neither moved nor cut. Go's visual told of its
// content box is cog's inner rectangle, and its ContentClip a range above 0, which cuts it to its box.
STAND_IN_TEST(scroll_moves_what_an_area_shows_and_cuts_it_to_its_box) {
    tree t = {};
    uint32_t root = add(&t, NONE, box(1200, 600));
    uint32_t areas[8];
    areas[0] = add_wrapped(&t, root, words(80),
                           (cog_ui_element){.flags = COG_UI_SCROLL_Y, .width = 220, .height = 60,
                                            .padding = {10, 10, 10, 10}});
    areas[1] = add_wrapped(&t, root, words(80), at((cog_ui_element){.flags = COG_UI_SCROLL_X, .width = 200}, 300, 0));
    areas[2] = add_image(&t, root, 40, 100,
                         at((cog_ui_element){.flags = COG_UI_SCROLL_Y | COG_UI_AUTO_HEIGHT, .width = 80,
                                             .max_height = 50},
                            0, 100));
    areas[3] = add_image(&t, root, 100, 40,
                         at((cog_ui_element){.flags = COG_UI_SCROLL_X | COG_UI_AUTO_WIDTH, .height = 80,
                                             .max_width = 50},
                            0, 200));
    areas[4] = add_image(&t, root, 100, 400,
                         at((cog_ui_element){.flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y, .width = 50, .height = 50},
                            0, 300));
    areas[5] = add_wrapped(&t, root, words(20),
                           at((cog_ui_element){.flags = COG_UI_SCROLL_Y, .width = 200, .height = 60}, 0, 400));
    areas[6] = add_image(&t, root, 40, 10,
                         at((cog_ui_element){.flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y, .width = 50, .height = 50},
                            0, 500));
    // Go's list of a visual of its own, holding ten rows.
    areas[7] = add(&t, root,
                   at((cog_ui_element){.layout = COG_UI_VERTICAL, .flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y,
                                       .height = 100},
                      600, 0));
    add_rows(&t, areas[7], 10);
    for (int i = 0; i < 7; i++) t.items[areas[i]].scroll = (cog_vec2){15, 25};
    lay_out(&t, root);
    const struct {
        cog_rect box, inner;
        bool cut;
    } want[] = {
        {{0, 0, 220, 60}, {10, -15, 200, 80}, true},       {{300, 0, 200, 20}, {285, 0, 800, 20}, true},
        {{0, 100, 80, 50}, {0, 75, 80, 200}, true},        {{0, 200, 50, 80}, {-15, 200, 200, 80}, true},
        {{0, 300, 50, 50}, {-15, 275, 100, 400}, true},    {{0, 400, 200, 60}, {0, 400, 200, 60}, false},
        {{0, 500, 50, 50}, {0, 500, 50, 50}, false},       {{600, 0, 20, 100}, {600, 0, 20, 200}, true},
    };
    for (int i = 0; i < 8; i++) {
        const ui_item *item = &t.items[areas[i]];
        CHECK_RECT(want[i].box, item->box.rect);
        CHECK_RECT(want[i].inner, item->inner);
        CHECK(want[i].cut == (item->range.x > 0 || item->range.y > 0));
    }
    // Each text wraps at the width it is told of, a sideways one at its own.
    const float measured[] = {200, 800, 200};
    const uint32_t labels[] = {0, 1, 5};
    for (int i = 0; i < 3; i++)
        CHECK_EQ_FLOAT(measured[i], texts[t.elements[areas[labels[i]]].text.id - 1].style.max_width, 0.01f);
    // A text's block is moved with it.
    CHECK_RECT(((cog_rect){10, -15, 200, 80}), t.items[areas[0]].text);
}

// Go's TestContentIsCutToTheWholeRectangleForTheEyeAndThePointer, for the eye: the second row shows over the padding,
// as far as the rectangle goes. The pointer goes by the clip, as pointer_tests.c checks.
TEST(scroll_content_is_cut_to_the_whole_box) {
    tree t = {};
    uint32_t list = add_list(&t, NONE, 10, 100, (cog_ui_element){.padding = {10, 10, 10, 10}});
    t.items[list].scroll.y = 25;
    lay_out(&t, list);
    const cog_rect whole = {0, 0, 40, 100};
    CHECK_RECT(((cog_rect){10, -15, 20, 20}), t.items[list + 1].box.rect);
    CHECK(t.items[list + 1].clipped);
    CHECK_RECT(whole, t.items[list + 1].clip);
    CHECK(!t.items[list + 2].clipped);
    CHECK(t.items[list + 6].clipped);
    CHECK_RECT(whole, t.items[list + 6].clip);
    // Rows wholly past the box are clipped away.
    CHECK(t.items[list + 8].clipped);
    CHECK_RECT(((cog_rect){0, 0, 0, 0}), t.items[list + 8].clip);
}

// ---- the position

// Go's TestAScrollPositionNeverPassesEitherEnd, at two pixels a unit: one past the end, FLT_MAX among them, is the
// end, and one along an axis the area does not scroll is 0.
TEST(scroll_position_never_passes_either_end) {
    const cog_vec2 asked[] = {{0, 30}, {0, -30}, {40, 100}, {0, FLT_MAX}};
    const cog_vec2 want[] = {{0, 30}, {0, 0}, {0, 100}, {0, 100}};
    for (int c = 0; c < 4; c++) {
        tree t = {};
        uint32_t list = add_list(&t, NONE, 10, 100, (cog_ui_element){});
        t.items[list].scroll = asked[c];
        lay_out_at(&t, list, 2);
        CHECK_SCROLL(&t, list, want[c].x, want[c].y, 0, 100);
        CHECK_RECT(((cog_rect){0, -want[c].y, 20, 20}), t.items[list + 1].box.rect);
    }
}

// Go's TestContentThatFitsButForAHairHasNowhereToGo, rounding nothing.
TEST(scroll_content_that_fits_but_for_a_hair_has_nowhere_to_go) {
    tree t = {};
    uint32_t a = add(&t, NONE, (cog_ui_element){.flags = COG_UI_SCROLL_Y, .width = 100, .height = 100});
    add(&t, a, box(20, 100.005f));
    lay_out_at(&t, a, 0);
    CHECK_SCROLL(&t, a, 0, 0, 0, 0);
}

// Go's TestADrawnPositionIsAWholePixelAndTheKeptOneMayBeAFraction: the content is drawn on whole pixels, and the
// position kept as it was given; a free root, Go's floating-point position, rounds nothing.
TEST(scroll_draws_on_whole_pixels_and_keeps_a_fraction) {
    const struct {
        float pixels, y;
    } cases[] = {{1, -10}, {0, -10.25f}, {2, -10.5f}, {1.5f, -10}};
    for (int c = 0; c < 4; c++) {
        tree t = {};
        uint32_t list = add_list(&t, NONE, 10, 100, (cog_ui_element){});
        t.items[list].scroll.y = 10.25f;
        lay_out_at(&t, list, cases[c].pixels);
        CHECK_EQ_FLOAT(cases[c].y, t.items[list + 1].box.rect.y, 0.0001f);
        CHECK_SCROLL(&t, list, 0, 10.25f, 0, 100);
    }
}

// ---- baselines

// Go's TestALabelThatScrollsSitsOnItsFirstLinesBaseline: a row's baseline is the first line's of all of a label's
// text, not of what shows of it.
STAND_IN_TEST(scroll_label_sits_on_its_first_lines_baseline) {
    tree t = {};
    cog_ui_element row = container(COG_UI_HORIZONTAL, 0);
    row.align_y = COG_UI_BASELINE;
    uint32_t r = add(&t, NONE, row);
    add_glyphs(&t, r, 40, 35);
    uint32_t label = add_wrapped(&t, r, words(50),
                                 (cog_ui_element){.flags = COG_UI_SCROLL_Y, .width = 100, .max_height = 50});
    lay_out(&t, r);
    CHECK_RECT(((cog_rect){10, 20, 100, 50}), t.items[label].box.rect);
}

// Go's TestScrollingMovesNothingAroundTheArea: a row sits a scrolled list on its first row's baseline, wherever that
// is scrolled to.
TEST(scroll_moves_nothing_around_the_area) {
    cog_rect rects[2];
    for (int c = 0; c < 2; c++) {
        tree t = {};
        cog_ui_element row = container(COG_UI_HORIZONTAL, 0);
        row.align_y = COG_UI_BASELINE;
        uint32_t r = add(&t, NONE, row);
        add_glyphs(&t, r, 40, 30);
        cog_ui_element e = container(COG_UI_VERTICAL, COG_UI_SCROLL_Y);
        e.max_height = 50;
        uint32_t list = add(&t, r, e);
        add_glyphs(&t, list, 20, 10);
        add_glyphs(&t, list, 200, 10);
        t.items[list].scroll.y = c ? 60 : 0;
        lay_out(&t, r);
        rects[c] = t.items[list].box.rect;
    }
    CHECK_RECT(rects[0], rects[1]);
}
