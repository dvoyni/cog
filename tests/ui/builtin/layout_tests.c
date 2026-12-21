// The layout function over its flat array, at ui's private seam (architecture.md, UI, Layout; Testing): the flat array
// walked down a subtree and past it; sizing, zero being zero, AUTO, shares added to exact values, limits, set edges and
// fills with two opposite edges deciding, and the pivot; horizontals and verticals with their padding and gaps, all
// seven alignments, a baseline among them, stretching by weights along and across a line, and shrinking from the
// largest but for KEEP; wrapping horizontals and verticals, grids in their cells and the shape a grid chooses; what
// floats or stays on screen, free roots, whole pixels and ratios; and mistakes counted as 0, the first logged. Most are
// Go's tests at 6986f91c (libs/ui/sizing_test.go, relativesize_test.go, placement_test.go, alignment_test.go,
// baseline_test.go, layout_test.go, wrapping_test.go, grid_test.go, gridshape_test.go, floating_test.go,
// stayonscreen_test.go, pixelscale_test.go, gridpixel_test.go, wrappingpixel_test.go, safearea_test.go and
// aspect_test.go), with their numbers, but where cog's rules changed, which each says. Those of text are
// text_tests.c's.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum { NONE = UINT32_MAX, MOST = 32 };

static const cog_rect screen = {0, 0, 800, 600};

// A tree of elements built depth first, each added after its parent and after the whole subtree of the sibling before
// it, as the flat array has them.
typedef struct tree {
    ui_item items[MOST];
    cog_ui_element elements[MOST];
    uint32_t parents[MOST];
    uint32_t count;
} tree;

// Adds element under the item at parent, NONE for a root, giving its index; its entity's index is one more.
static uint32_t add(tree *t, uint32_t parent, cog_ui_element element) {
    uint32_t i = t->count++;
    t->elements[i] = element;
    t->items[i] = (ui_item){.entity = {i + 1, 1}, .element = &t->elements[i], .length = 1, .baseline = -1};
    t->parents[i] = parent;
    if (parent != NONE) t->items[parent].children++;
    for (uint32_t p = parent; p != NONE; p = t->parents[p]) t->items[p].length++;
    return i;
}

// Lays out the root at root in area at pixels to a unit, expecting no mistake logged: at 0 a free root, rounding
// nothing, as Go's SetFloatingPointPosition(true) has a tree.
static void lay_out_at(tree *t, uint32_t root, cog_rect area, float pixels) {
    bool logged = false;
    ui_layout(&t->items[root], area, pixels, &logged);
}

// Lays out the root at root in area at a pixel a unit, expecting no mistake logged.
static void lay_out(tree *t, uint32_t root, cog_rect area) {
    lay_out_at(t, root, area, 1);
}

static void check_rect(cog_rect expected, cog_rect actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
    CHECK_EQ_FLOAT(expected.w, actual.w, 0);
    CHECK_EQ_FLOAT(expected.h, actual.h, 0);
}

// An element of an exact size, standing in for content of that size.
static cog_ui_element box(float width, float height) {
    return (cog_ui_element){.width = width, .height = height};
}

// An element as large as its minimum, with no size set: Go's declareWithMinimum.
static cog_ui_element least(float width, float height) {
    return (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .min_width = width, .min_height = height};
}

// Adds a stand-in for a sprite under parent, width by height, element giving the rest: content it can shrink from to
// nothing, keeping no ratio.
static uint32_t add_visual(tree *t, uint32_t parent, float width, float height, cog_ui_element element) {
    uint32_t i = add(t, parent, element);
    t->items[i].visual = (cog_vec2){width, height};
    return i;
}

// Adds under parent an AUTO element showing a sprite width by height: Go's declarePicture.
static uint32_t add_picture(tree *t, uint32_t parent, float width, float height) {
    return add_visual(t, parent, width, height, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
}

// Adds a stand-in for a sprite with no 9-slice, keeping its ratio, element giving the rest: Go's declareImage.
static uint32_t add_image(tree *t, uint32_t parent, float width, float height, cog_ui_element element) {
    uint32_t i = add_visual(t, parent, width, height, element);
    t->items[i].visual_ratio = height > 0 ? width / height : 0;
    return i;
}

// Adds a stand-in for a line of text under parent, element given its size, 10 wide and height high, its baseline
// ascent below its top: Go's declareGlyphs, with a baseline set as #1769 sets a text's.
static uint32_t add_glyphs(tree *t, uint32_t parent, float height, float ascent, cog_ui_element element) {
    element.width = 10;
    element.height = height;
    uint32_t i = add(t, parent, element);
    t->items[i].baseline = ascent;
    return i;
}

// Where an element lies along one axis.
typedef struct extent {
    float start, length;
} extent;

// Checks that the items at first and after lie as expected along the axis at axis_index.
static void check_extents(const tree *t, uint32_t first, uint32_t axis_index, const extent *expected, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        cog_rect rect = t->items[first + i].box.rect;
        CHECK_EQ_FLOAT(expected[i].start, axis_index == 0 ? rect.x : rect.y, 0);
        CHECK_EQ_FLOAT(expected[i].length, axis_index == 0 ? rect.w : rect.h, 0);
    }
}

// ---- the flat array

TEST(layout_places_a_root_at_its_area_top_left) {
    const cog_ui_element root = {.width = 200, .height = 100};
    ui_item items[] = {{.element = &root, .length = 1}};
    bool logged = false;
    ui_layout(items, (cog_rect){30, 40, 640, 200}, 1, &logged);
    check_rect((cog_rect){30, 40, 200, 100}, items[0].box.rect);
    check_rect((cog_rect){30, 40, 200, 100}, items[0].box.content);
}

// a(b(d), c(e, f)) is [a(2), b(1), d, c(2), e, f]: each child at its parent's content box's top left.
TEST(layout_overlays_children_down_the_flat_array) {
    const cog_ui_element a = {.width = 300, .height = 200, .padding = {10, 20, 0, 0}},
                         b = {.width = 100, .height = 50, .padding = {5, 5, 5, 5}}, d = {.width = 20, .height = 10},
                         c = {.width = 80, .height = 60, .padding = {1, 2, 0, 0}}, e = {.width = 8, .height = 6},
                         f = {.width = 9, .height = 7};
    ui_item items[] = {
        {.element = &a, .children = 2, .length = 6}, {.element = &b, .children = 1, .length = 2},
        {.element = &d, .length = 1},                {.element = &c, .children = 2, .length = 3},
        {.element = &e, .length = 1},                {.element = &f, .length = 1},
    };
    bool logged = false;
    ui_layout(items, (cog_rect){0, 0, 640, 200}, 1, &logged);
    check_rect((cog_rect){0, 0, 300, 200}, items[0].box.rect);
    check_rect((cog_rect){10, 20, 290, 180}, items[0].box.content);
    check_rect((cog_rect){10, 20, 100, 50}, items[1].box.rect);
    check_rect((cog_rect){15, 25, 90, 40}, items[1].box.content);
    check_rect((cog_rect){15, 25, 20, 10}, items[2].box.rect);
    check_rect((cog_rect){10, 20, 80, 60}, items[3].box.rect);
    check_rect((cog_rect){11, 22, 8, 6}, items[4].box.rect);
    check_rect((cog_rect){11, 22, 9, 7}, items[5].box.rect);
}

// ---- zero is zero, and AUTO

// The child keeps its size, which would otherwise shrink into its parent.
TEST(layout_sizes_an_element_with_no_auto_flag_by_its_values_alone) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){});
    uint32_t child =
        add(&t, root, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH | COG_UI_KEEP_HEIGHT, .width = 50, .height = 40});
    uint32_t empty = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .padding = {1, 2, 3, 4}});
    lay_out(&t, root, screen);
    lay_out(&t, empty, screen);
    check_rect((cog_rect){0, 0, 0, 0}, t.items[root].box.rect);
    check_rect((cog_rect){0, 0, 50, 40}, t.items[child].box.rect);
    // AUTO with nothing inside is its padding.
    check_rect((cog_rect){0, 0, 4, 6}, t.items[empty].box.rect);
}

// Go's TestAnOverlayWithNoSetSizeIsAsLargeAsItsLargestChildOnEachAxis.
TEST(layout_sizes_an_auto_overlay_by_its_largest_child_on_each_axis) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .padding = {2, 2, 2, 2}});
    add(&t, root, box(20, 50));
    add(&t, root, box(30, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 34, 54}, t.items[root].box.rect);
}

// Go's TestPaddingIsAddedToWhatTheContentGives, Go's padding of top, right, bottom and left as cog's left, top, right
// and bottom.
TEST(layout_adds_padding_to_what_the_content_gives) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .padding = {4, 1, 2, 3}});
    uint32_t child = add(&t, root, box(20, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 26, 14}, t.items[root].box.rect);
    check_rect((cog_rect){4, 1, 20, 10}, t.items[child].box.rect);
}

// Go's TestSizesComeUpThroughTheTree, in overlays: an axis set keeps its size, and the other comes from the children,
// through as many levels as there are.
TEST(layout_brings_sizes_up_through_the_tree) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t a = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t b = add(&t, a, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    add(&t, b, box(10, 10));
    add(&t, b, box(15, 10));
    add(&t, a, box(40, 8));
    uint32_t c = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 30});
    add(&t, c, box(10, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 15, 10}, t.items[b].box.rect);
    check_rect((cog_rect){0, 0, 40, 10}, t.items[a].box.rect);
    check_rect((cog_rect){0, 0, 10, 30}, t.items[c].box.rect);
    check_rect((cog_rect){0, 0, 40, 30}, t.items[root].box.rect);
}

// Go's TestIgnoreChildrenSizeKeepsTheChildrenFromSizingAnElement, in overlays: the children are laid out in it all the
// same, shrunk into it as far as their minimums let them.
TEST(layout_sizes_an_element_ignoring_its_children_by_its_padding) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t ignoring = add(
        &t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE | COG_UI_IGNORE_CHILDREN, .padding = {3, 3, 3, 3}});
    uint32_t inside = add(&t, ignoring, (cog_ui_element){.width = 500, .height = 40, .min_width = 400});
    add(&t, root, box(100, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 100, 10}, t.items[root].box.rect);
    check_rect((cog_rect){0, 0, 6, 6}, t.items[ignoring].box.rect);
    check_rect((cog_rect){3, 3, 400, 0}, t.items[inside].box.rect);
}

// ---- limits

// Go's TestMinimumAndMaximumBoundWhatTheContentGives, in an overlay.
TEST(layout_bounds_what_the_content_gives_by_the_limits) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t capped = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .max_width = 300});
    add(&t, capped, box(500, 10));
    uint32_t raised = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .min_width = 120, .min_height = 40});
    add(&t, raised, box(50, 10));
    uint32_t low = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .max_height = 30});
    add(&t, low, box(50, 90));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 300, 10}, t.items[capped].box.rect);
    check_rect((cog_rect){0, 0, 120, 40}, t.items[raised].box.rect);
    check_rect((cog_rect){0, 0, 50, 30}, t.items[low].box.rect);
    // The parent is sized from its children within their limits.
    check_rect((cog_rect){0, 0, 300, 40}, t.items[root].box.rect);
}

// Go's TestMinimumAndMaximumBoundASetSizeAndTheMinimumBeatsTheMaximum. Changed: a negative limit counts as 0, which
// for a maximum is none, where Go's maximum of -1 made a width of 0.
TEST(layout_bounds_an_exact_size_the_minimum_beating_the_maximum) {
    tree t = {};
    uint32_t first = add(&t, NONE, (cog_ui_element){.width = 100, .height = 100, .min_width = 150, .max_height = 60});
    uint32_t second = add(&t, NONE, (cog_ui_element){.width = 10, .height = 10, .min_width = 40, .max_width = 30,
                                                     .min_height = 50, .max_height = 20});
    uint32_t third = add(&t, NONE, (cog_ui_element){.width = 10, .height = 10, .max_width = -1, .min_height = -5});
    for (uint32_t root = first; root <= third; root++) lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 150, 60}, t.items[first].box.rect);
    check_rect((cog_rect){0, 0, 40, 50}, t.items[second].box.rect);
    check_rect((cog_rect){0, 0, 10, 10}, t.items[third].box.rect);
}

// Go's TestAMaximumBeatsTheMinimumTheVisualGives, the content's minimum of 80 a child's: an element's maximum beats
// it, as an element and in the minimum it gives its parent, even in a parent too narrow for it.
TEST(layout_lets_a_maximum_beat_the_minimum_the_content_gives) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t capped = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .max_width = 50});
    add(&t, capped, (cog_ui_element){.min_width = 80, .height = 10});
    uint32_t narrow = add(&t, NONE, (cog_ui_element){.width = 30, .height = 10});
    uint32_t inside = add(&t, narrow, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .max_width = 50});
    add(&t, inside, (cog_ui_element){.min_width = 80, .height = 10});
    lay_out(&t, root, screen);
    lay_out(&t, narrow, screen);
    check_rect((cog_rect){0, 0, 50, 10}, t.items[capped].box.rect);
    check_rect((cog_rect){0, 0, 50, 10}, t.items[root].box.rect);
    CHECK_EQ_FLOAT(50, t.items[capped].least[0], 0);
    check_rect((cog_rect){0, 0, 50, 10}, t.items[inside].box.rect);
}

// Go's TestARelativeAndAnExactLimitBothApplyTheTighterWinning, each child alone in a parent 200 wide.
TEST(layout_applies_a_share_and_an_exact_limit_the_tighter_winning) {
    const struct {
        cog_ui_element child;
        float width;
    } cases[] = {
        {{.width = 150, .max_width = 120, .max_width_share = 0.5f}, 100},
        {{.width = 150, .max_width = 80, .max_width_share = 0.5f}, 80},
        {{.width = 10, .min_width = 20, .min_width_share = 0.25f}, 50},
        {{.width = 10, .min_width = 60, .min_width_share = 0.25f}, 60},
        {{.width = 150, .min_width_share = 0.5f, .max_width_share = 0.25f}, 100},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t root = add(&t, NONE, box(200, 10));
        uint32_t child = add(&t, root, cases[i].child);
        lay_out(&t, root, screen);
        CHECK_EQ_FLOAT(cases[i].width, t.items[child].box.rect.w, 0);
    }
}

// Go's TestRelativeLimitsBoundAnElementAcrossAndARootOnTheScreen, in an overlay.
TEST(layout_bounds_an_element_and_a_root_by_limits_that_are_shares) {
    tree t = {};
    uint32_t root = add(&t, NONE, box(200, 80));
    uint32_t wide = add(&t, root, (cog_ui_element){.width = 500, .height = 10, .max_width_share = 0.5f});
    uint32_t narrow = add(&t, root, (cog_ui_element){.width = 10, .height = 10, .min_width_share = 0.5f});
    uint32_t tall = add(&t, root, (cog_ui_element){.width = 10, .height = 500, .max_height_share = 0.5f});
    uint32_t low = add(&t, root, (cog_ui_element){.width = 10, .height = 5, .min_height_share = 0.25f});
    uint32_t large =
        add(&t, NONE, (cog_ui_element){.width = 900, .height = 900, .max_width_share = 0.5f, .max_height_share = 0.5f});
    lay_out(&t, root, screen);
    lay_out(&t, large, screen);
    check_rect((cog_rect){0, 0, 100, 10}, t.items[wide].box.rect);
    check_rect((cog_rect){0, 0, 100, 10}, t.items[narrow].box.rect);
    check_rect((cog_rect){0, 0, 10, 40}, t.items[tall].box.rect);
    check_rect((cog_rect){0, 0, 10, 20}, t.items[low].box.rect);
    check_rect((cog_rect){0, 0, 400, 300}, t.items[large].box.rect);
}

// Go's TestARelativeLimitDoesNotCountWhereTheParentIsSizedFromItsChildren.
TEST(layout_counts_no_limit_share_while_the_parent_is_sized_from_its_children) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t child = add(&t, root, (cog_ui_element){.width = 300, .height = 10, .max_width_share = 0.5f});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 300, 10}, t.items[root].box.rect);
    check_rect((cog_rect){0, 0, 150, 10}, t.items[child].box.rect);
}

// ---- shares

// Go's TestARelativeSizeIsAShareOfTheParentsContentBoxAndOfTheScreenForARoot, in an overlay.
TEST(layout_takes_a_share_of_the_parents_content_box_and_of_the_area_for_a_root) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 100, .height = 40, .padding = {10, 5, 10, 5}});
    uint32_t child = add(&t, root, (cog_ui_element){.width_share = 1, .height_share = 0.5f});
    uint32_t shared = add(&t, NONE, (cog_ui_element){.width_share = 0.25f, .height_share = 0.5f});
    lay_out(&t, root, screen);
    lay_out(&t, shared, screen);
    check_rect((cog_rect){10, 5, 80, 15}, t.items[child].box.rect);
    check_rect((cog_rect){0, 0, 200, 300}, t.items[shared].box.rect);
}

// Changed from Go, where a share replaced the exact value: .width_share = 1, .width = -40 counts 0 towards its parent
// and ends as the parent less 40.
TEST(layout_adds_an_exact_value_to_its_share) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t less = add(&t, root, (cog_ui_element){.width_share = 1, .width = -40, .height = 10});
    add(&t, root, box(200, 10));
    uint32_t set = add(&t, NONE, box(300, 10));
    uint32_t in_set = add(&t, set, (cog_ui_element){.width_share = 1, .width = -40, .height = 10});
    uint32_t alone = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t only = add(&t, alone, (cog_ui_element){.width_share = 1, .width = -40, .height = 10});
    lay_out(&t, root, screen);
    lay_out(&t, set, screen);
    lay_out(&t, alone, screen);
    check_rect((cog_rect){0, 0, 200, 10}, t.items[root].box.rect);
    check_rect((cog_rect){0, 0, 160, 10}, t.items[less].box.rect);
    check_rect((cog_rect){0, 0, 260, 10}, t.items[in_set].box.rect);
    check_rect((cog_rect){0, 0, 0, 10}, t.items[alone].box.rect);
    check_rect((cog_rect){0, 0, 0, 10}, t.items[only].box.rect);
}

// Go's TestAChildOfARelativeSizeCountsItsContentForItsParent, the content counting with AUTO, and Go's
// TestARootOfARelativeWidthWithinExactLimits.
TEST(layout_counts_the_content_of_an_auto_share_and_makes_the_share_its_size) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t shared =
        add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .width_share = 1, .height_share = 1});
    add(&t, shared, box(100, 50));
    add(&t, root, box(20, 10));
    uint32_t limited = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width_share = 0.5f,
                                                      .min_width = 200, .max_width = 400, .padding = {10, 10, 10, 10}});
    add(&t, limited, box(50, 30));
    lay_out(&t, root, screen);
    lay_out(&t, limited, (cog_rect){0, 0, 600, 400});
    check_rect((cog_rect){0, 0, 100, 50}, t.items[root].box.rect);
    check_rect((cog_rect){0, 0, 100, 50}, t.items[shared].box.rect);
    check_rect((cog_rect){0, 0, 300, 50}, t.items[limited].box.rect);
}

// Go's TestExactAndRelativeSizesAreKeptApart: the parent is sized from the exact width, and not sized again. Changed:
// the share adds to the exact width, 300 where Go replaced it, 100, kept past the parent where it would shrink into it.
TEST(layout_keeps_what_counts_towards_the_parent_apart_from_its_share) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t exact = add(&t, root,
                         (cog_ui_element){.flags = COG_UI_KEEP_WIDTH, .width = 200, .width_share = 0.5f, .height = 10});
    uint32_t content = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .width_share = 0.25f});
    add(&t, content, box(80, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 200, 10}, t.items[root].box.rect);
    check_rect((cog_rect){0, 0, 300, 10}, t.items[exact].box.rect);
    check_rect((cog_rect){0, 0, 50, 10}, t.items[content].box.rect);
}

// ---- edges and fills

// Go's TestAnEdgeDecidesItsAxisAndAlignmentPlacesAnAxisWithNone, an axis with no edge at the start until alignment.
TEST(layout_places_an_axis_by_its_edge) {
    tree t = {};
    uint32_t root = add(&t, NONE, box(100, 60));
    uint32_t left = add(&t, root, (cog_ui_element){.flags = COG_UI_LEFT, .width = 10, .height = 10, .edges.left = 5});
    uint32_t right =
        add(&t, root, (cog_ui_element){.flags = COG_UI_RIGHT, .width = 10, .height = 10, .edges.right = 5});
    uint32_t top = add(&t, root, (cog_ui_element){.flags = COG_UI_TOP, .width = 10, .height = 10, .edges.top = 5});
    uint32_t bottom =
        add(&t, root, (cog_ui_element){.flags = COG_UI_BOTTOM, .width = 10, .height = 10, .edges.bottom = 5});
    lay_out(&t, root, screen);
    check_rect((cog_rect){5, 0, 10, 10}, t.items[left].box.rect);
    check_rect((cog_rect){85, 0, 10, 10}, t.items[right].box.rect);
    check_rect((cog_rect){0, 5, 10, 10}, t.items[top].box.rect);
    check_rect((cog_rect){0, 45, 10, 10}, t.items[bottom].box.rect);
}

// Go's TestOneEdgeOnlyPlacesAndNeverNarrows: what sticks out past the parent stays as long.
TEST(layout_never_narrows_an_element_by_one_edge) {
    tree t = {};
    uint32_t root = add(&t, NONE, box(200, 50));
    uint32_t left =
        add(&t, root, (cog_ui_element){.flags = COG_UI_LEFT, .width = 150, .height = 10, .edges.left = 100});
    uint32_t right =
        add(&t, root, (cog_ui_element){.flags = COG_UI_RIGHT, .width = 30, .height = 10, .edges.right = 10});
    lay_out(&t, root, screen);
    check_rect((cog_rect){100, 0, 150, 10}, t.items[left].box.rect);
    check_rect((cog_rect){160, 0, 30, 10}, t.items[right].box.rect);
}

// Go's TestTwoOppositeEdgesGiveTheSizeUnlessOneIsSet. Changed: two opposite edges always give the size, where in Go a
// width or a share set won; the limits still bound it.
TEST(layout_sizes_an_element_by_two_opposite_edges_within_its_limits) {
    const cog_ui_element base = {.flags = COG_UI_FILL_X, .height = 10, .edges = {.left = 10, .right = 30}};
    cog_ui_element with_width = base, with_share = base, capped = base, raised = base, holding = base;
    with_width.width = 50;
    with_share.width_share = 0.5f;
    capped.max_width = 100;
    raised.min_width = 180;
    const struct {
        cog_ui_element child;
        bool content; // holding a child of a minimum of 170
        float width;
    } cases[] = {{base, false, 160},       {with_width, false, 160}, {with_share, false, 160},
                 {capped, false, 100},     {raised, false, 180},     {holding, true, 170}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t root = add(&t, NONE, box(200, 10));
        uint32_t child = add(&t, root, cases[i].child);
        if (cases[i].content) add(&t, child, (cog_ui_element){.min_width = 170, .height = 10});
        lay_out(&t, root, screen);
        check_rect((cog_rect){10, 0, cases[i].width, 10}, t.items[child].box.rect);
    }
}

// Go's TestNegativeEdgesReachPastTheParent.
TEST(layout_reaches_past_the_parent_by_negative_edges) {
    tree t = {};
    uint32_t root = add(&t, NONE, box(100, 80));
    uint32_t child =
        add(&t, root,
            (cog_ui_element){.flags = COG_UI_FILL, .edges = {.left = -10, .top = -5, .right = -20, .bottom = -15}});
    lay_out(&t, root, screen);
    check_rect((cog_rect){-10, -5, 130, 100}, t.items[child].box.rect);
}

// Go's TestARelativeEdgeIsAShareOfTheParentsContentBox: the top's 33.3 and the bottom's half round up. Changed: the
// share adds to the exact edge beside it, where Go replaced it, so the left is 23 and the width 127.
TEST(layout_adds_an_edge_share_of_the_parents_content_box_to_the_exact_edge) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 210, .height = 110, .padding = {5, 5, 5, 5}});
    uint32_t child = add(&t, root,
                         (cog_ui_element){.flags = COG_UI_FILL,
                                          .edges = {.left = 3, .bottom = 0.5f},
                                          .edges_share = {.left = 0.1f, .top = 0.333f, .right = 0.25f}});
    lay_out(&t, root, screen);
    check_rect((cog_rect){28, 39, 127, 65}, t.items[child].box.rect);
}

// Go's TestFillCoversTheContentBoxAndTheWholeParentWhenItIgnoresLayout, its floating fill under floating below.
TEST(layout_covers_the_parents_content_box_by_a_fill) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 100, .height = 40, .padding = {10, 5, 10, 5}});
    uint32_t child = add(&t, root, (cog_ui_element){.flags = COG_UI_FILL});
    lay_out(&t, root, screen);
    check_rect((cog_rect){10, 5, 80, 30}, t.items[child].box.rect);
}

// Go's TestARootIsPlacedByItsEdgesOnTheScreen: a root is placed in its area as an overlay places a child.
TEST(layout_places_a_root_by_its_edges_in_its_area) {
    const cog_rect area = {10, 20, 800, 600};
    tree t = {};
    uint32_t corner = add(&t, NONE,
                          (cog_ui_element){.flags = COG_UI_RIGHT | COG_UI_BOTTOM, .width = 100, .height = 50,
                                           .edges = {.right = 10, .bottom = 20}});
    uint32_t fill = add(&t, NONE, (cog_ui_element){.flags = COG_UI_FILL});
    uint32_t lower = add(&t, NONE,
                         (cog_ui_element){.flags = COG_UI_FILL,
                                          .edges = {.left = 10, .right = 30},
                                          .edges_share = {.top = 0.5f}});
    for (uint32_t root = corner; root <= lower; root++) lay_out(&t, root, area);
    check_rect((cog_rect){700, 550, 100, 50}, t.items[corner].box.rect);
    check_rect(area, t.items[fill].box.rect);
    check_rect((cog_rect){20, 320, 760, 300}, t.items[lower].box.rect);
}

// Go's TestAParentIsSizedFromItsChildsExactEdges, with the edges of one side on each axis: a set edge counts with the
// element's size.
TEST(layout_counts_a_childs_set_edge_towards_its_parent) {
    tree t = {};
    uint32_t start = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t placed = add(&t, start,
                          (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 20, .height = 10,
                                           .edges = {.left = 5, .top = 3}});
    uint32_t end = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t at_end = add(&t, end,
                          (cog_ui_element){.flags = COG_UI_RIGHT | COG_UI_BOTTOM, .width = 20, .height = 10,
                                           .edges = {.right = 7, .bottom = 4}});
    lay_out(&t, start, screen);
    lay_out(&t, end, screen);
    check_rect((cog_rect){0, 0, 25, 13}, t.items[start].box.rect);
    check_rect((cog_rect){5, 3, 20, 10}, t.items[placed].box.rect);
    check_rect((cog_rect){0, 0, 27, 14}, t.items[end].box.rect);
    check_rect((cog_rect){0, 0, 20, 10}, t.items[at_end].box.rect);
}

// Go's TestAParentIsSizedFromItsChildsExactEdges and TestExactEdgesSizeAParentAndTwoOppositeRelativeOnesDoNot.
// Changed: two opposite edges are a fill, whose edges count nothing, and its width alone counts towards the parent.
TEST(layout_counts_a_fills_size_alone_towards_its_parent) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t child = add(&t, root,
                         (cog_ui_element){.flags = COG_UI_FILL, .width = 20, .height = 10,
                                          .edges = {.left = 5, .top = 3, .right = 7, .bottom = 4}});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 20, 10}, t.items[root].box.rect);
    check_rect((cog_rect){5, 3, 8, 3}, t.items[child].box.rect);
}

// Go's TestTwoOppositeRelativeEdgesGiveAParentOnlyAnAuthorsMinimum, the child's content a child of 100 by 10. Changed:
// the width between two edges counts, and the content with AUTO, where Go counted it under a share.
TEST(layout_counts_between_two_edges_the_width_and_the_minimum_alone) {
    const cog_ui_element base = {.flags = COG_UI_FILL_X, .height = 10};
    cog_ui_element least = base, above = base, least_share = base, edges = base, width = base, automatic = base;
    least.min_width = 30;
    above.min_width = 30;
    above.max_width = 10;
    least_share.min_width_share = 0.5f;
    edges.edges = (cog_insets){.left = 7, .right = 8};
    width.width = 60;
    automatic.flags |= COG_UI_AUTO_WIDTH;
    const struct {
        cog_ui_element child;
        float width;
    } cases[] = {{base, 0}, {least, 30}, {above, 30}, {least_share, 0}, {edges, 0}, {width, 60}, {automatic, 100}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
        uint32_t child = add(&t, root, cases[i].child);
        add(&t, child, box(100, 10));
        lay_out(&t, root, screen);
        check_rect((cog_rect){0, 0, cases[i].width, 10}, t.items[root].box.rect);
    }
}

// Go's TestAFillingChildGivesNothingAndARelativeSizeCountsItsContent, the content counting with AUTO.
TEST(layout_counts_nothing_of_a_fill_and_the_content_of_an_auto_share) {
    const cog_ui_element fill = {.flags = COG_UI_FILL},
                         shared = {.flags = COG_UI_AUTO_SIZE | COG_UI_LEFT | COG_UI_TOP, .width_share = 1,
                                   .height_share = 1};
    const struct {
        cog_ui_element background;
        cog_rect rect;
    } cases[] = {{fill, {0, 0, 20, 10}}, {shared, {0, 0, 100, 50}}};
    for (size_t i = 0; i < 2; i++) {
        tree t = {};
        uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
        uint32_t background = add(&t, root, cases[i].background);
        add(&t, background, box(100, 50));
        add(&t, root, box(20, 10));
        lay_out(&t, root, screen);
        check_rect(cases[i].rect, t.items[root].box.rect);
        check_rect(cases[i].rect, t.items[background].box.rect);
    }
}

// Go's TestARelativeEdgeWaitsForTheParentToBeSized: the exact edge counts while the parent is sized, as its share
// cannot. Changed: the share then adds to the exact edge, 10 + 15, where Go's replaced it, 15.
TEST(layout_counts_an_edge_share_once_the_parent_is_sized) {
    tree t = {};
    uint32_t first = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t left = add(&t, first,
                        (cog_ui_element){.flags = COG_UI_LEFT, .width = 20, .height = 10, .edges.left = 10,
                                         .edges_share.left = 0.5f});
    uint32_t second = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t top =
        add(&t, second, (cog_ui_element){.flags = COG_UI_TOP, .width = 60, .height = 40, .edges_share.top = 1});
    lay_out(&t, first, screen);
    lay_out(&t, second, screen);
    check_rect((cog_rect){0, 0, 30, 10}, t.items[first].box.rect);
    check_rect((cog_rect){25, 0, 20, 10}, t.items[left].box.rect);
    check_rect((cog_rect){0, 0, 60, 40}, t.items[second].box.rect);
    check_rect((cog_rect){0, 40, 60, 40}, t.items[top].box.rect);
}

// Go's TestANegativeEdgeAddsNothingToTheParentsSize.
TEST(layout_counts_a_negative_edge_as_nothing_towards_the_parent) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t child = add(&t, root,
                         (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 20, .height = 10,
                                          .edges = {.left = -5, .top = -3}});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 20, 10}, t.items[root].box.rect);
    check_rect((cog_rect){-5, -3, 20, 10}, t.items[child].box.rect);
}

// ---- the pivot

// Go's TestAPivotShiftsAnElementFromWhereItsEdgePlacesIt, its pivots of 10 and 5 as shares of its size.
TEST(layout_shifts_an_element_by_its_pivot_from_where_its_edge_places_it) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 100, .height = 80,
                                         .edges = {.left = 20, .top = 30}, .pivot = {0.1f, 0.0625f}});
    uint32_t child =
        add(&t, root, (cog_ui_element){.flags = COG_UI_LEFT, .width = 20, .height = 10, .edges.left = 90});
    lay_out(&t, root, screen);
    check_rect((cog_rect){10, 25, 100, 80}, t.items[root].box.rect);
    check_rect((cog_rect){100, 25, 20, 10}, t.items[child].box.rect);
}

// Go's TestPivotsAlongAnAxis, in an overlay 100 wide, its pivots as shares of a width of 20. Changed: one pivot,
// counted in from the side its edge places, and doing nothing with no edge or between two.
TEST(layout_places_by_the_pivot_along_an_axis) {
    const struct {
        uint32_t flags;
        cog_insets edges;
        float pivot;
        float x, width;
    } cases[] = {
        {0, {}, 0.5f, 0, 20},                                     // no edge
        {COG_UI_LEFT, {.left = 30}, 0.25f, 25, 20},               // beside the left edge
        {COG_UI_LEFT, {.left = 30}, 0.5f, 20, 20},                // its centre at the edge
        {COG_UI_RIGHT, {.right = 30}, 0.25f, 55, 20},             // beside the right edge
        {COG_UI_RIGHT, {.right = 30}, 0, 50, 20},                 // none
        {COG_UI_FILL_X, {.left = 0, .right = 0}, 0.25f, 0, 100}, // between two edges
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t root = add(&t, NONE, box(100, 10));
        uint32_t child = add(&t, root,
                             (cog_ui_element){.flags = cases[i].flags, .width = 20, .height = 10,
                                              .edges = cases[i].edges, .pivot.x = cases[i].pivot});
        lay_out(&t, root, screen);
        check_rect((cog_rect){cases[i].x, 0, cases[i].width, 10}, t.items[child].box.rect);
    }
}

// Go's TestPivotsTakeNoPartInTheParentsSize, the pivot of 50 a share of 2.5. Changed: the pivot along Y, with no edge
// there, does nothing.
TEST(layout_counts_no_pivot_towards_the_parent) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t child = add(&t, root,
                         (cog_ui_element){.flags = COG_UI_LEFT, .width = 20, .height = 10, .edges.left = 5,
                                          .pivot = {2.5f, 0.3f}});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 25, 10}, t.items[root].box.rect);
    check_rect((cog_rect){-45, 0, 20, 10}, t.items[child].box.rect);
}

// ---- horizontals and verticals

// Go's TestLayoutSelectsAnElementsLayout, a grid of two columns.
TEST(layout_places_children_by_the_elements_layout) {
    const struct {
        uint8_t layout;
        float width, height;
    } cases[] = {
        {COG_UI_OVERLAY, 30, 20}, {COG_UI_HORIZONTAL, 40, 20}, {COG_UI_VERTICAL, 30, 25}, {COG_UI_GRID, 40, 20}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t root =
            add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = cases[i].layout, .columns = 2});
        add(&t, root, box(10, 20));
        add(&t, root, box(30, 5));
        lay_out(&t, root, screen);
        check_rect((cog_rect){0, 0, cases[i].width, cases[i].height}, t.items[root].box.rect);
    }
}

// Go's TestAHorizontalWithNoSetSizeIsItsChildrenSideBySideWithItsGapsAndPadding, Go's padding of top, right, bottom
// and left as cog's left, top, right and bottom.
TEST(layout_sizes_a_horizontal_by_its_children_side_by_side_with_its_gaps_and_padding) {
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL,
                                        .padding = {4, 1, 2, 3}, .gap_x = 6, .gap_y = 100});
    add(&t, row, box(20, 10));
    add(&t, row, box(30, 40));
    uint32_t last = add(&t, row, box(5, 5));
    lay_out(&t, row, screen);
    check_rect((cog_rect){0, 0, 73, 44}, t.items[row].box.rect);
    check_rect((cog_rect){66, 1, 5, 5}, t.items[last].box.rect);
}

// Go's TestAVerticalWithNoSetSizeIsItsChildrenOneUnderAnotherWithItsGapsAndPadding.
TEST(layout_sizes_a_vertical_by_its_children_one_under_another_with_its_gaps_and_padding) {
    tree t = {};
    uint32_t column = add(&t, NONE,
                          (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL,
                                           .padding = {4, 1, 2, 3}, .gap_x = 100, .gap_y = 6});
    add(&t, column, box(20, 10));
    add(&t, column, box(30, 40));
    uint32_t last = add(&t, column, box(5, 5));
    lay_out(&t, column, screen);
    check_rect((cog_rect){0, 0, 36, 71}, t.items[column].box.rect);
    check_rect((cog_rect){4, 63, 5, 5}, t.items[last].box.rect);
}

// Go's TestSizesComeUpThroughTheTree, in rows and columns.
TEST(layout_brings_sizes_up_through_rows_and_columns) {
    tree t = {};
    uint32_t outer = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    uint32_t row = add(&t, outer, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    uint32_t column = add(&t, row, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    add(&t, column, box(10, 10));
    add(&t, column, box(15, 10));
    add(&t, row, box(40, 8));
    uint32_t tall =
        add(&t, outer, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_HORIZONTAL, .height = 30});
    add(&t, tall, box(10, 10));
    lay_out(&t, outer, screen);
    check_rect((cog_rect){0, 0, 15, 20}, t.items[column].box.rect);
    check_rect((cog_rect){0, 0, 55, 20}, t.items[row].box.rect);
    check_rect((cog_rect){0, 20, 10, 30}, t.items[tall].box.rect);
    check_rect((cog_rect){0, 0, 55, 50}, t.items[outer].box.rect);
}

// Go's TestANegativeGapOverlapsChildrenAndNarrowsTheirParent.
TEST(layout_overlaps_children_by_a_negative_gap) {
    tree t = {};
    uint32_t row =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .gap_x = -2});
    uint32_t first = add(&t, row, box(10, 10));
    uint32_t second = add(&t, row, box(10, 10));
    lay_out(&t, row, screen);
    check_rect((cog_rect){0, 0, 18, 10}, t.items[row].box.rect);
    check_rect((cog_rect){0, 0, 10, 10}, t.items[first].box.rect);
    check_rect((cog_rect){8, 0, 10, 10}, t.items[second].box.rect);
}

// Go's TestEdgesDoNothingOnAChildOfAHorizontalOrVertical: their edges neither move nor size them, nor count in its
// size, so a fill with no size is 0 by 0. The pivot of 5 is a share of 0.5.
TEST(layout_lets_edges_do_nothing_on_a_child_of_a_horizontal_or_vertical) {
    for (uint8_t layout = COG_UI_HORIZONTAL; layout <= COG_UI_VERTICAL; layout++) {
        tree t = {};
        uint32_t line = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = layout});
        uint32_t placed = add(&t, line,
                              (cog_ui_element){.flags = COG_UI_FILL,
                                               .width = 10,
                                               .height = 10,
                                               .edges = {50, 50, 3, 3},
                                               .pivot = {0.5f, 0.5f}});
        uint32_t fill = add(&t, line, (cog_ui_element){.flags = COG_UI_FILL});
        lay_out(&t, line, screen);
        check_rect((cog_rect){0, 0, 10, 10}, t.items[line].box.rect);
        check_rect((cog_rect){0, 0, 10, 10}, t.items[placed].box.rect);
        check_rect(layout == COG_UI_HORIZONTAL ? (cog_rect){10, 0, 0, 0} : (cog_rect){0, 10, 0, 0},
                   t.items[fill].box.rect);
    }
}

// ---- shrinking

// A child of a row of width, its widths as it is and as it is to get.
typedef struct row_case {
    float width;
    cog_ui_element children[3];
    float widths[3];
    uint32_t count;
} row_case;

// Lays out each case's row, its children aligned along it by align, and checks the widths its children get.
static void check_row_widths(const row_case *cases, size_t case_count, uint8_t align) {
    for (size_t i = 0; i < case_count; i++) {
        tree t = {};
        uint32_t row = add(&t, NONE,
                           (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT,
                                            .layout = COG_UI_HORIZONTAL,
                                            .align_x = align,
                                            .width = cases[i].width});
        for (uint32_t child = 0; child < cases[i].count; child++) add(&t, row, cases[i].children[child]);
        lay_out(&t, row, screen);
        for (uint32_t child = 0; child < cases[i].count; child++)
            CHECK_EQ_FLOAT(cases[i].widths[child], t.items[row + 1 + child].box.rect.w, 0.001f);
    }
}

// A child of a set width.
#define SIZED(...) (cog_ui_element){.width = __VA_ARGS__}

// Go's TestAShortfallComesFromTheLargestFirstUntilItMatchesTheNext. Changed: shrinking has no weights, so a weight of 0
// is KEEP_WIDTH and equal ones give alike, where Go's weights split what was taken from them.
TEST(layout_takes_a_shortfall_from_the_largest_first_until_it_matches_the_next) {
    const row_case cases[] = {
        // The largest alone.
        {360, {SIZED(100), SIZED(300)}, {100, 260}, 2},
        // Past the next, then both.
        {400, {SIZED(500), SIZED(300)}, {200, 200}, 2},
        // A small one keeps its size.
        {292, {SIZED(32), SIZED(500)}, {32, 260}, 2},
        {120, {SIZED(100), SIZED(200), SIZED(30)}, {45, 45, 30}, 3},
        // None below its minimum.
        {400, {SIZED(300, .min_width = 250), SIZED(300)}, {250, 150}, 2},
        // Nor past what can be taken.
        {100, {SIZED(300, .min_width = 90), SIZED(300, .min_width = 80)}, {90, 80}, 2},
        // KEEP keeps a child out.
        {400, {SIZED(300, .flags = COG_UI_KEEP_WIDTH), SIZED(200)}, {300, 100}, 2},
        // Equal ones give alike.
        {300, {SIZED(200), SIZED(200)}, {150, 150}, 2},
        // One kept out is not the next to match.
        {340, {SIZED(200), SIZED(200), SIZED(100, .flags = COG_UI_KEEP_WIDTH)}, {120, 120, 100}, 3},
    };
    check_row_widths(cases, sizeof cases / sizeof cases[0], 0);
}

// A row too narrow shrinks its largest child first, and never one of KEEP_WIDTH, however large.
TEST(layout_shrinks_the_largest_child_of_a_row_too_narrow_first_and_never_one_kept) {
    const row_case cases[] = {
        {250, {SIZED(100), SIZED(200), SIZED(50)}, {100, 100, 50}, 3},
        {250, {SIZED(100), SIZED(200, .flags = COG_UI_KEEP_WIDTH), SIZED(50)}, {25, 200, 25}, 3},
        {150, {SIZED(100), SIZED(200, .flags = COG_UI_KEEP_WIDTH), SIZED(50)}, {0, 200, 0}, 3},
    };
    check_row_widths(cases, sizeof cases / sizeof cases[0], 0);
}

// Go's TestGapsAreTakenOutOfTheRoomBeforeItIsShared.
TEST(layout_takes_the_gaps_out_of_the_room_before_it_is_shared) {
    tree t = {};
    uint32_t column = add(
        &t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_VERTICAL, .height = 300, .gap_y = 8});
    uint32_t first = add(&t, column, box(10, 32));
    uint32_t second = add(&t, column, box(10, 500));
    lay_out(&t, column, screen);
    check_rect((cog_rect){0, 0, 10, 32}, t.items[first].box.rect);
    check_rect((cog_rect){0, 40, 10, 260}, t.items[second].box.rect);
}

// Go's TestAcrossTheMainAxisAShrinkingElementIsKeptWithinItsParent, KEEP_WIDTH for Go's weight of 0.
TEST(layout_keeps_an_element_within_its_parent_across_the_main_axis) {
    tree t = {};
    uint32_t column =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = 300});
    uint32_t shrunk = add(&t, column, box(500, 10));
    uint32_t kept = add(&t, column, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH, .width = 500, .height = 10});
    uint32_t held = add(&t, column, (cog_ui_element){.width = 500, .height = 10, .min_width = 400});
    uint32_t small = add(&t, column, box(200, 10));
    uint32_t row =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_HORIZONTAL, .height = 300});
    uint32_t tall = add(&t, row, box(10, 500));
    uint32_t overlay = add(&t, NONE, box(300, 200));
    uint32_t large = add(&t, overlay, box(500, 500));
    lay_out(&t, column, screen);
    lay_out(&t, row, screen);
    lay_out(&t, overlay, screen);
    check_rect((cog_rect){0, 0, 300, 10}, t.items[shrunk].box.rect);
    check_rect((cog_rect){0, 10, 500, 10}, t.items[kept].box.rect);
    check_rect((cog_rect){0, 20, 400, 10}, t.items[held].box.rect);
    check_rect((cog_rect){0, 30, 200, 10}, t.items[small].box.rect);
    check_rect((cog_rect){0, 0, 10, 300}, t.items[tall].box.rect);
    check_rect((cog_rect){0, 0, 300, 200}, t.items[large].box.rect);
}

// Go's TestARootIsKeptWithinTheScreen, KEEP for Go's weights of 0.
TEST(layout_keeps_a_root_within_its_area) {
    tree t = {};
    uint32_t shrunk = add(&t, NONE, box(1000, 1000));
    uint32_t kept = add(&t, NONE, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH | COG_UI_KEEP_HEIGHT, .width = 1000,
                                                   .height = 1000});
    lay_out(&t, shrunk, screen);
    lay_out(&t, kept, screen);
    check_rect((cog_rect){0, 0, 800, 600}, t.items[shrunk].box.rect);
    check_rect((cog_rect){0, 0, 1000, 1000}, t.items[kept].box.rect);
}

// Go's TestAParentsMinimumIsWhatItsChildrensMinimumsGive: a parent is not shrunk below what its children's minimums
// give it, unless the game set its size.
TEST(layout_shrinks_a_parent_no_further_than_its_childrens_minimums) {
    tree t = {};
    uint32_t column =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = 100});
    uint32_t pair =
        add(&t, column, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .gap_x = 5});
    add(&t, pair, (cog_ui_element){.width = 100, .height = 10, .min_width = 80});
    add(&t, pair, (cog_ui_element){.width = 100, .height = 10, .min_width = 60});
    uint32_t padded = add(&t, column,
                          (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL, .padding = {4, 0, 4, 0}});
    add(&t, padded, (cog_ui_element){.width = 200, .height = 10, .min_width = 120});
    uint32_t set =
        add(&t, column, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .width = 50});
    add(&t, set, (cog_ui_element){.width = 200, .height = 10, .min_width = 120});
    uint32_t unsized = add(&t, column, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    uint32_t inside = add(&t, unsized, box(200, 10));
    lay_out(&t, column, screen);
    check_rect((cog_rect){0, 0, 145, 10}, t.items[pair].box.rect);
    check_rect((cog_rect){0, 10, 128, 10}, t.items[padded].box.rect);
    check_rect((cog_rect){0, 20, 50, 10}, t.items[set].box.rect);
    check_rect((cog_rect){0, 30, 100, 10}, t.items[unsized].box.rect);
    check_rect((cog_rect){0, 30, 100, 10}, t.items[inside].box.rect);
}

// Go's TestAParentsMinimumCountsItsChildsExactEdges.
TEST(layout_counts_a_childs_exact_edge_in_its_parents_minimum) {
    tree t = {};
    uint32_t row =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .width = 60});
    uint32_t overlay = add(&t, row, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    add(&t, overlay, (cog_ui_element){.flags = COG_UI_LEFT, .min_width = 40, .edges.left = 10});
    uint32_t sized = add(&t, row, SIZED(100));
    lay_out(&t, row, screen);
    CHECK_EQ_FLOAT(50, t.items[overlay].box.rect.w, 0);
    CHECK_EQ_FLOAT(10, t.items[sized].box.rect.w, 0);
}

// Go's TestAShareOfASetSizeCountsWhileTheParentIsSized: a share of 3 of the outer row's 100 is set, as a width of 300
// is, and the child's minimum share of 0.5 counts in either; with neither, the share waits. Changed: the inner row
// sized by its content is AUTO.
TEST(layout_counts_a_share_of_a_set_size_while_the_parent_is_sized) {
    const struct {
        cog_ui_element inner;
        float width;
    } cases[] = {
        {{.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .width = 300}, 150},
        {{.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .width_share = 3}, 150},
        {{.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL}, 100},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t outer =
            add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .width = 100});
        uint32_t inner = add(&t, outer, cases[i].inner);
        add(&t, inner, (cog_ui_element){.width = 200, .height = 10, .min_width_share = 0.5f});
        lay_out(&t, outer, screen);
        check_rect((cog_rect){0, 0, cases[i].width, 10}, t.items[inner].box.rect);
    }
}

// ---- stretching

// Go's TestSpareRoomGoesToWhatStretches.
TEST(layout_gives_spare_room_to_what_stretches_by_weight) {
    const row_case cases[] = {
        // Split by weight.
        {100, {SIZED(10, .stretch_x = 1), SIZED(10, .stretch_x = 3)}, {30, 70}, 2},
        // Off unless asked for.
        {100, {SIZED(10), SIZED(10, .stretch_x = 1), SIZED(10, .stretch_x = 0)}, {10, 80, 10}, 3},
        // A weight below zero is zero.
        {100, {SIZED(10, .stretch_x = -1), SIZED(10, .stretch_x = 1)}, {10, 90}, 2},
        // A maximum stops one, and the rest takes what is left.
        {100, {SIZED(10, .stretch_x = 1, .max_width = 20), SIZED(10, .stretch_x = 1)}, {20, 80}, 2},
        // Room none can take stays empty.
        {100, {SIZED(10, .stretch_x = 1, .max_width = 20), SIZED(10, .stretch_x = 1, .max_width = 30)}, {20, 30}, 2},
        // Nothing stretches where there is no room to spare.
        {100, {SIZED(60, .stretch_x = 1), SIZED(60, .stretch_x = 1)}, {50, 50}, 2},
    };
    check_row_widths(cases, sizeof cases / sizeof cases[0], 0);
}

// Go's TestAVerticalStretchesItsChildrenDownTheRoomItsGapsLeave.
TEST(layout_stretches_a_verticals_children_down_the_room_its_gaps_leave) {
    tree t = {};
    uint32_t column = add(
        &t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_VERTICAL, .height = 100, .gap_y = 10});
    uint32_t first = add(&t, column, (cog_ui_element){.width = 10, .height = 10, .stretch_y = 1});
    uint32_t second = add(&t, column, (cog_ui_element){.width = 10, .height = 10, .stretch_y = 1});
    lay_out(&t, column, screen);
    check_rect((cog_rect){0, 0, 10, 45}, t.items[first].box.rect);
    check_rect((cog_rect){0, 55, 10, 45}, t.items[second].box.rect);
}

// Go's TestAcrossTheMainAxisAStretchingElementFillsItsParent: across a line a weight is on or off, and fills the
// parent's content box. Changed: it grows a size the game set too, so the second child is 30 high where Go's kept 10;
// KEEP_WIDTH for Go's weight of 0.
TEST(layout_fills_the_parent_across_the_main_axis_by_a_stretch_weight) {
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.layout = COG_UI_HORIZONTAL, .width = 200, .height = 40, .padding = {0, 5, 0, 5}});
    uint32_t half = add(&t, row, (cog_ui_element){.width = 40, .stretch_y = 0.5f});
    uint32_t set = add(&t, row, (cog_ui_element){.width = 40, .height = 10, .stretch_y = 1});
    uint32_t capped = add(&t, row, (cog_ui_element){.width = 40, .stretch_y = 1, .max_height = 25});
    uint32_t still = add(&t, row, (cog_ui_element){.width = 40});
    uint32_t unsized = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    uint32_t raised = add(&t, unsized, (cog_ui_element){.width = 40, .min_height = 20, .stretch_y = 1});
    uint32_t column =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = 300});
    uint32_t wide = add(&t, column, (cog_ui_element){.height = 10, .stretch_x = 9});
    uint32_t kept =
        add(&t, column, (cog_ui_element){.flags = COG_UI_AUTO_SIZE | COG_UI_KEEP_WIDTH, .stretch_x = 1});
    add(&t, kept, box(500, 10));
    uint32_t overlay = add(&t, NONE, box(70, 60));
    uint32_t filling = add(&t, overlay, (cog_ui_element){.stretch_x = 1, .stretch_y = 1});
    for (uint32_t root = row; root <= overlay; root++)
        if (t.parents[root] == NONE) lay_out(&t, root, screen);
    check_rect((cog_rect){0, 5, 40, 30}, t.items[half].box.rect);
    check_rect((cog_rect){40, 5, 40, 30}, t.items[set].box.rect);
    check_rect((cog_rect){80, 5, 40, 25}, t.items[capped].box.rect);
    check_rect((cog_rect){120, 5, 40, 0}, t.items[still].box.rect);
    check_rect((cog_rect){0, 0, 40, 20}, t.items[unsized].box.rect);
    check_rect((cog_rect){0, 0, 40, 20}, t.items[raised].box.rect);
    check_rect((cog_rect){0, 0, 300, 10}, t.items[wide].box.rect);
    // Stretching never makes an element smaller.
    check_rect((cog_rect){0, 10, 500, 10}, t.items[kept].box.rect);
    check_rect((cog_rect){0, 0, 70, 60}, t.items[filling].box.rect);
}

// Go's TestARootThatStretchesFillsTheScreen. Changed: stretching grows a size the game set, so the second is 800 wide
// where Go's kept 10.
TEST(layout_fills_its_area_with_a_root_that_stretches) {
    tree t = {};
    uint32_t empty = add(&t, NONE, (cog_ui_element){.stretch_x = 1, .stretch_y = 1});
    uint32_t set = add(&t, NONE, (cog_ui_element){.width = 10, .stretch_x = 1, .stretch_y = 1});
    lay_out(&t, empty, (cog_rect){10, 20, 800, 600});
    lay_out(&t, set, (cog_rect){10, 20, 800, 600});
    check_rect((cog_rect){10, 20, 800, 600}, t.items[empty].box.rect);
    check_rect((cog_rect){10, 20, 800, 600}, t.items[set].box.rect);
}

// Go's TestASpacerStretchesOnBothAxes. Changed: a spacer is .stretch_x = 1 alone, filling a row's leftover room along
// it and 0 high, where Go's spacer stretched across too.
TEST(layout_fills_a_rows_leftover_room_with_a_spacer) {
    tree t = {};
    uint32_t row = add(&t, NONE, (cog_ui_element){.layout = COG_UI_HORIZONTAL, .width = 300, .height = 20});
    add(&t, row, box(100, 20));
    uint32_t spacer = add(&t, row, (cog_ui_element){.stretch_x = 1});
    uint32_t last = add(&t, row, box(50, 20));
    uint32_t column =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_VERTICAL, .height = 50});
    add(&t, column, box(10, 10));
    uint32_t tall = add(&t, column, (cog_ui_element){.width = 4, .stretch_y = 1});
    lay_out(&t, row, screen);
    lay_out(&t, column, screen);
    check_rect((cog_rect){100, 0, 150, 0}, t.items[spacer].box.rect);
    check_rect((cog_rect){250, 0, 50, 20}, t.items[last].box.rect);
    check_rect((cog_rect){0, 0, 10, 50}, t.items[column].box.rect);
    check_rect((cog_rect){0, 10, 4, 40}, t.items[tall].box.rect);
}

// Go's TestIgnoreChildrenSizeKeepsTheChildrenFromSizingAnElement, in rows and columns: the children are laid out in it
// all the same, shrunk into it. Changed: the column of a set height stretching is AUTO_WIDTH.
TEST(layout_sizes_a_line_ignoring_its_children_by_its_padding_and_shrinks_them_into_it) {
    tree t = {};
    uint32_t first = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    uint32_t ignoring = add(&t, first,
                            (cog_ui_element){.flags = COG_UI_AUTO_SIZE | COG_UI_IGNORE_CHILDREN,
                                             .layout = COG_UI_HORIZONTAL,
                                             .padding = {3, 3, 3, 3}});
    uint32_t held = add(&t, ignoring, (cog_ui_element){.width = 500, .height = 40, .min_width = 400});
    add(&t, first, box(100, 10));
    uint32_t second = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    uint32_t stretched = add(&t, second,
                             (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_IGNORE_CHILDREN,
                                              .layout = COG_UI_VERTICAL,
                                              .height = 20,
                                              .stretch_x = 1});
    uint32_t inside = add(&t, stretched, box(500, 40));
    add(&t, second, box(100, 10));
    lay_out(&t, first, screen);
    lay_out(&t, second, screen);
    check_rect((cog_rect){0, 0, 100, 16}, t.items[first].box.rect);
    check_rect((cog_rect){0, 0, 6, 6}, t.items[ignoring].box.rect);
    check_rect((cog_rect){3, 3, 400, 0}, t.items[held].box.rect);
    check_rect((cog_rect){0, 0, 100, 30}, t.items[second].box.rect);
    check_rect((cog_rect){0, 0, 100, 20}, t.items[stretched].box.rect);
    check_rect((cog_rect){0, 0, 100, 20}, t.items[inside].box.rect);
}

// ---- alignment

// The alignments in their order, 0 first, which is start.
static const uint8_t alignments[] = {0,           COG_UI_START,         COG_UI_CENTER,       COG_UI_END,
                                     COG_UI_STRETCH, COG_UI_SPACE_BETWEEN, COG_UI_SPACE_AROUND, COG_UI_BASELINE};
enum { ALIGNMENT_COUNT = sizeof alignments / sizeof alignments[0] };

// Go's mainAxisCases: three children 10 long in a room of 100, the stretched thirds and the room around rounded to whole
// pixels.
static const extent along_line[ALIGNMENT_COUNT][3] = {
    {{0, 10}, {10, 10}, {20, 10}},
    {{0, 10}, {10, 10}, {20, 10}},
    {{35, 10}, {45, 10}, {55, 10}},
    {{70, 10}, {80, 10}, {90, 10}},
    {{0, 34}, {34, 33}, {67, 33}},
    {{0, 10}, {45, 10}, {90, 10}},
    {{11, 10}, {45, 10}, {78, 10}},
    {{35, 10}, {45, 10}, {55, 10}},
};

// Go's TestAHorizontalAlignsItsChildrenAlongX and TestAVerticalAlignsItsChildrenAlongY.
TEST(layout_aligns_a_lines_children_along_it) {
    for (uint32_t axis_index = 0; axis_index < 2; axis_index++) {
        for (uint32_t alignment = 0; alignment < ALIGNMENT_COUNT; alignment++) {
            tree t = {};
            cog_ui_element line = {.flags = axis_index == 0 ? COG_UI_AUTO_HEIGHT : COG_UI_AUTO_WIDTH};
            line.layout = axis_index == 0 ? COG_UI_HORIZONTAL : COG_UI_VERTICAL;
            if (axis_index == 0) line.width = 100, line.align_x = alignments[alignment];
            else line.height = 100, line.align_y = alignments[alignment];
            uint32_t root = add(&t, NONE, line);
            for (int i = 0; i < 3; i++) add(&t, root, least(10, 10));
            lay_out(&t, root, screen);
            check_extents(&t, root + 1, axis_index, along_line[alignment], 3);
        }
    }
}

// Go's crossAxisCases, in a room of 41: one child 10 long with no size set, one with a size of 20 set, and one no
// maximum lets past 25, centring rounded down to a whole pixel.
static const extent across_line[ALIGNMENT_COUNT][3] = {
    {{0, 10}, {0, 20}, {0, 10}},    {{0, 10}, {0, 20}, {0, 10}},    {{15, 10}, {10, 20}, {15, 10}},
    {{31, 10}, {21, 20}, {31, 10}}, {{0, 41}, {0, 20}, {0, 25}},    {{0, 41}, {0, 20}, {0, 25}},
    {{15, 10}, {10, 20}, {15, 10}},
    // No child has a baseline, and one with none is centred.
    {{15, 10}, {10, 20}, {15, 10}},
};

// Go's TestAHorizontalAlignsEachChildAcrossItAlongY, TestAVerticalAlignsEachChildAcrossItAlongX,
// TestAnOverlayAlignsEachChildAlongXAsAcross and TestAnOverlayAlignsEachChildAlongYAsAcross: an overlay has no main
// axis, so both its axes are across.
TEST(layout_aligns_each_child_across_a_line_and_in_an_overlay) {
    const struct {
        uint8_t layout;
        uint32_t axis_index;
    } cases[] = {{COG_UI_HORIZONTAL, 1}, {COG_UI_VERTICAL, 0}, {COG_UI_OVERLAY, 0}, {COG_UI_OVERLAY, 1}};
    for (size_t case_index = 0; case_index < sizeof cases / sizeof cases[0]; case_index++) {
        for (uint32_t alignment = 0; alignment < ALIGNMENT_COUNT; alignment++) {
            tree t = {};
            cog_ui_element parent = {.flags = COG_UI_AUTO_SIZE, .layout = cases[case_index].layout};
            if (cases[case_index].axis_index == 0) {
                parent.flags = COG_UI_AUTO_HEIGHT, parent.width = 41, parent.align_x = alignments[alignment];
            } else {
                parent.flags = COG_UI_AUTO_WIDTH, parent.height = 41, parent.align_y = alignments[alignment];
            }
            uint32_t root = add(&t, NONE, parent);
            add(&t, root, least(10, 10));
            add(&t, root, (cog_ui_element){.width = 20, .height = 20, .min_width = 10, .min_height = 10});
            cog_ui_element capped = least(10, 10);
            capped.max_width = capped.max_height = 25;
            add(&t, root, capped);
            lay_out(&t, root, screen);
            check_extents(&t, root + 1, cases[case_index].axis_index, across_line[alignment], 3);
        }
    }
}

// Go's TestAChildsAlignmentOverridesItsParentsAcrossTheMainAxisOnly.
TEST(layout_lets_a_childs_own_alignment_override_its_parents_across_the_main_axis_only) {
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.layout = COG_UI_HORIZONTAL, .width = 100, .height = 50, .align_y = COG_UI_CENTER});
    uint32_t plain = add(&t, row, box(10, 10));
    uint32_t top = add(&t, row,
                       (cog_ui_element){.width = 10, .height = 10, .align_self_y = COG_UI_START, .align_self_x = COG_UI_END});
    uint32_t bottom = add(&t, row, (cog_ui_element){.width = 10, .height = 10, .align_self_y = COG_UI_END});
    cog_ui_element stretched = least(10, 10);
    stretched.align_self_y = COG_UI_STRETCH;
    uint32_t filling = add(&t, row, stretched);
    uint32_t column = add(&t, NONE, (cog_ui_element){.layout = COG_UI_VERTICAL, .width = 100, .height = 100});
    uint32_t around = add(&t, column,
                          (cog_ui_element){.width = 10, .height = 10, .align_self_x = COG_UI_SPACE_AROUND,
                                           .align_self_y = COG_UI_END});
    uint32_t overlay = add(&t, NONE,
                           (cog_ui_element){.width = 100, .height = 100, .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER});
    uint32_t right = add(&t, overlay, (cog_ui_element){.width = 10, .height = 10, .align_self_x = COG_UI_END});
    uint32_t low = add(&t, overlay, (cog_ui_element){.width = 10, .height = 10, .align_self_y = COG_UI_END});
    lay_out(&t, row, screen);
    lay_out(&t, column, screen);
    lay_out(&t, overlay, screen);
    check_rect((cog_rect){0, 20, 10, 10}, t.items[plain].box.rect);
    check_rect((cog_rect){10, 0, 10, 10}, t.items[top].box.rect);
    check_rect((cog_rect){20, 40, 10, 10}, t.items[bottom].box.rect);
    check_rect((cog_rect){30, 0, 10, 50}, t.items[filling].box.rect);
    check_rect((cog_rect){45, 0, 10, 10}, t.items[around].box.rect);
    check_rect((cog_rect){90, 45, 10, 10}, t.items[right].box.rect);
    check_rect((cog_rect){45, 90, 10, 10}, t.items[low].box.rect);
}

// Go's TestARootIsAlignedOnTheScreen: a root is placed in its area as an overlay places a child.
TEST(layout_aligns_a_root_in_its_area) {
    tree t = {};
    uint32_t centred = add(&t, NONE,
                           (cog_ui_element){.width = 100, .height = 100, .align_self_x = COG_UI_CENTER,
                                            .align_self_y = COG_UI_END});
    cog_ui_element stretched = least(10, 10);
    stretched.align_self_x = COG_UI_STRETCH;
    stretched.align_self_y = COG_UI_SPACE_AROUND;
    uint32_t wide = add(&t, NONE, stretched);
    lay_out(&t, centred, (cog_rect){10, 20, 800, 600});
    lay_out(&t, wide, (cog_rect){10, 20, 800, 600});
    check_rect((cog_rect){360, 520, 100, 100}, t.items[centred].box.rect);
    check_rect((cog_rect){10, 315, 800, 10}, t.items[wide].box.rect);
}

// Go's TestAlignmentSharesTheRoomPaddingAndGapsLeave: a gap is between children whatever the alignment spreads there.
TEST(layout_aligns_in_the_room_the_padding_and_gaps_leave) {
    const extent cases[][3] = {
        {{5, 10}, {20, 10}, {35, 10}}, {{35, 10}, {50, 10}, {65, 10}}, {{65, 10}, {80, 10}, {95, 10}},
        {{5, 30}, {40, 30}, {75, 30}}, {{5, 10}, {50, 10}, {95, 10}},  {{15, 10}, {50, 10}, {85, 10}},
    };
    for (uint32_t alignment = 0; alignment < 6; alignment++) {
        tree t = {};
        uint32_t row = add(&t, NONE,
                           (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT,
                                            .layout = COG_UI_HORIZONTAL,
                                            .width = 110,
                                            .padding = {5, 0, 5, 0},
                                            .gap_x = 5,
                                            .align_x = alignments[alignment + 1]});
        for (int i = 0; i < 3; i++) add(&t, row, least(10, 10));
        lay_out(&t, row, screen);
        check_extents(&t, row + 1, 0, cases[alignment], 3);
    }
}

// Go's TestSpacingAroundAndBetweenOneChild: between one child there is nothing to put room, and around it is on both
// sides.
TEST(layout_spaces_around_and_between_one_child) {
    const struct {
        uint8_t alignment;
        float x;
    } cases[] = {{COG_UI_SPACE_BETWEEN, 0}, {COG_UI_SPACE_AROUND, 45}};
    for (size_t i = 0; i < 2; i++) {
        tree t = {};
        uint32_t row = add(&t, NONE,
                           (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT,
                                            .layout = COG_UI_HORIZONTAL,
                                            .width = 100,
                                            .align_x = cases[i].alignment});
        uint32_t child = add(&t, row, box(10, 10));
        lay_out(&t, row, screen);
        CHECK_EQ_FLOAT(cases[i].x, t.items[child].box.rect.x, 0);
    }
}

// Go's TestWhatHasNoRoomToSpareLiesAtTheStart, KEEP_WIDTH for Go's weight of 0.
TEST(layout_puts_what_has_no_room_to_spare_at_the_start) {
    for (uint32_t alignment = 0; alignment < ALIGNMENT_COUNT; alignment++) {
        tree t = {};
        const cog_ui_element kept = {.flags = COG_UI_KEEP_WIDTH, .width = 80, .height = 10};
        uint32_t row = add(&t, NONE,
                           (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT,
                                            .layout = COG_UI_HORIZONTAL,
                                            .width = 100,
                                            .align_x = alignments[alignment]});
        uint32_t first = add(&t, row, kept);
        uint32_t second = add(&t, row, kept);
        uint32_t column = add(&t, NONE,
                              (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT,
                                               .layout = COG_UI_VERTICAL,
                                               .width = 50,
                                               .align_x = alignments[alignment]});
        uint32_t wide = add(&t, column, kept);
        lay_out(&t, row, screen);
        lay_out(&t, column, screen);
        CHECK_EQ_FLOAT(0, t.items[first].box.rect.x, 0);
        CHECK_EQ_FLOAT(80, t.items[second].box.rect.x, 0);
        CHECK_EQ_FLOAT(0, t.items[wide].box.rect.x, 0);
    }
}

// Go's TestStretchAlignmentAlongTheMainAxis: stretch alignment gives each AUTO child with no share a weight of 1, unless
// it has one of its own. Changed: an element with no size set is AUTO, and the child of a share of 0.1 has no AUTO.
TEST(layout_stretches_auto_children_with_no_share_by_stretch_alignment_along_the_main_axis) {
    const cog_ui_element automatic = {.flags = COG_UI_AUTO_SIZE};
    const row_case cases[] = {
        // A size set is kept.
        {100, {SIZED(20), {.width_share = 0.1f}, automatic}, {20, 10, 70}, 3},
        // A weight of its own stays.
        {100, {{.flags = COG_UI_AUTO_SIZE, .stretch_x = 3}, automatic}, {75, 25}, 2},
        // The spare room is split equally, whatever the children are.
        {100, {least(10, 0), least(30, 0)}, {40, 60}, 2},
        // A maximum stops one.
        {100, {{.flags = COG_UI_AUTO_SIZE, .max_width = 10}, automatic}, {10, 90}, 2},
    };
    check_row_widths(cases, sizeof cases / sizeof cases[0], COG_UI_STRETCH);
}

// Go's TestStretchedChildrenOfARowAreCentredAcrossIt, each child AUTO holding content of 10 by 10.
TEST(layout_centres_a_rows_stretched_children_across_it) {
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.layout = COG_UI_HORIZONTAL, .width = 100, .height = 20, .align_y = COG_UI_CENTER});
    uint32_t first = add(&t, row, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .stretch_x = 1});
    add(&t, first, box(10, 10));
    uint32_t second = add(&t, row, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .stretch_x = 3});
    add(&t, second, box(10, 10));
    lay_out(&t, row, screen);
    check_rect((cog_rect){0, 5, 30, 10}, t.items[first].box.rect);
    check_rect((cog_rect){30, 5, 70, 10}, t.items[second].box.rect);
}

// Go's TestStretchAcrossARowFillsWhatTheRowHas: stretch alignment fills a row across with an AUTO child, and leaves a
// height set.
TEST(layout_fills_what_a_row_has_across_by_stretch_alignment) {
    const struct {
        cog_ui_element row, child;
        cog_rect rect;
    } cases[] = {
        {{.flags = COG_UI_AUTO_SIZE}, {.flags = COG_UI_AUTO_SIZE}, {0, 0, 40, 20}},
        {{.width = 200, .height = 30}, {.flags = COG_UI_AUTO_SIZE}, {0, 0, 40, 30}},
        {{.width = 200, .height = 30}, {.flags = COG_UI_AUTO_HEIGHT, .width = 25}, {0, 0, 25, 30}},
        {{.width = 200, .height = 30}, {.flags = COG_UI_AUTO_WIDTH, .height = 15}, {0, 0, 40, 15}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        cog_ui_element row = cases[i].row;
        row.layout = COG_UI_HORIZONTAL;
        row.align_y = COG_UI_STRETCH;
        uint32_t root = add(&t, NONE, row);
        uint32_t child = add(&t, root, cases[i].child);
        add(&t, child, box(40, 20));
        lay_out(&t, root, screen);
        check_rect(cases[i].rect, t.items[child].box.rect);
    }
}

// ---- baselines

// Go's TestARowSitsItsChildrenOnOneBaselineThroughTheirColumns, Go's padding at the top as cog's.
TEST(layout_sits_a_rows_children_on_one_baseline_through_their_columns) {
    tree t = {};
    uint32_t row =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_BASELINE});
    uint32_t padded = add(&t, row,
                          (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL, .padding.top = 2});
    uint32_t first = add_glyphs(&t, padded, 18, 14, (cog_ui_element){});
    uint32_t plain = add(&t, row, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    uint32_t second = add_glyphs(&t, plain, 24, 19, (cog_ui_element){});
    lay_out(&t, row, screen);
    check_rect((cog_rect){0, 5, 10, 18}, t.items[first].box.rect);
    check_rect((cog_rect){10, 0, 10, 24}, t.items[second].box.rect);
    check_rect((cog_rect){0, 0, 20, 24}, t.items[row].box.rect);
}

// Go's TestARowGrowsToHoldChildrenOnOneBaselineAndCentresOneWithNone.
TEST(layout_grows_a_row_to_hold_children_on_one_baseline_and_centres_one_with_none) {
    tree t = {};
    uint32_t row =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_BASELINE});
    uint32_t low = add_glyphs(&t, row, 20, 5, (cog_ui_element){});
    uint32_t high = add_glyphs(&t, row, 20, 15, (cog_ui_element){});
    uint32_t picture = add(&t, row, box(10, 10));
    lay_out(&t, row, screen);
    check_rect((cog_rect){0, 10, 10, 20}, t.items[low].box.rect);
    check_rect((cog_rect){10, 0, 10, 20}, t.items[high].box.rect);
    check_rect((cog_rect){20, 10, 10, 10}, t.items[picture].box.rect);
    check_rect((cog_rect){0, 0, 30, 30}, t.items[row].box.rect);
}

// Go's TestARowsOwnBaselineIsItsSharedOneOrItsFirstChilds: where it sits none, its first child's, wherever that child
// lies across it.
TEST(layout_gives_a_row_the_baseline_it_shares_or_else_its_first_childs) {
    const cog_ui_element on_baseline = {
        .flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_BASELINE};
    tree t = {};
    uint32_t outer = add(&t, NONE, on_baseline);
    uint32_t inner = add(&t, outer, on_baseline);
    uint32_t low = add_glyphs(&t, inner, 20, 5, (cog_ui_element){});
    uint32_t tall = add_glyphs(&t, inner, 30, 25, (cog_ui_element){});
    uint32_t beside = add_glyphs(&t, outer, 20, 10, (cog_ui_element){});
    uint32_t other = add(&t, NONE, on_baseline);
    uint32_t ending = add(&t, other,
                          (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_HORIZONTAL, .height = 40,
                                           .align_y = COG_UI_END});
    uint32_t last = add_glyphs(&t, ending, 20, 5, (cog_ui_element){});
    uint32_t next = add_glyphs(&t, other, 20, 10, (cog_ui_element){});
    lay_out(&t, outer, screen);
    lay_out(&t, other, screen);
    check_rect((cog_rect){0, 20, 10, 20}, t.items[low].box.rect);
    check_rect((cog_rect){10, 0, 10, 30}, t.items[tall].box.rect);
    check_rect((cog_rect){20, 15, 10, 20}, t.items[beside].box.rect);
    check_rect((cog_rect){0, 20, 10, 20}, t.items[last].box.rect);
    check_rect((cog_rect){10, 15, 10, 20}, t.items[next].box.rect);
}

// Go's TestARowWhoseFirstChildHasNoBaselineHasNone, and is centred.
TEST(layout_gives_a_row_whose_first_child_has_no_baseline_none) {
    tree t = {};
    uint32_t outer =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_BASELINE});
    uint32_t inner = add(&t, outer, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    add(&t, inner, box(10, 10));
    add_glyphs(&t, inner, 20, 5, (cog_ui_element){});
    uint32_t tall = add_glyphs(&t, outer, 50, 40, (cog_ui_element){});
    lay_out(&t, outer, screen);
    check_rect((cog_rect){0, 15, 20, 20}, t.items[inner].box.rect);
    check_rect((cog_rect){20, 0, 10, 50}, t.items[tall].box.rect);
}

// Go's TestAChildsOwnAlignmentAndStretchDecideWhetherItSitsOnTheBaseline: one that fills its row across does not.
TEST(layout_sits_a_child_on_the_baseline_by_its_own_alignment_unless_it_stretches) {
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_HORIZONTAL, .height = 50,
                                        .align_y = COG_UI_END});
    uint32_t low = add_glyphs(&t, row, 20, 5, (cog_ui_element){.align_self_y = COG_UI_BASELINE});
    uint32_t high = add_glyphs(&t, row, 20, 15, (cog_ui_element){.align_self_y = COG_UI_BASELINE});
    uint32_t ending = add_glyphs(&t, row, 20, 18, (cog_ui_element){});
    uint32_t filling = add_glyphs(&t, row, 20, 1, (cog_ui_element){.align_self_y = COG_UI_BASELINE, .stretch_y = 1});
    lay_out(&t, row, screen);
    check_rect((cog_rect){0, 10, 10, 20}, t.items[low].box.rect);
    check_rect((cog_rect){10, 0, 10, 20}, t.items[high].box.rect);
    check_rect((cog_rect){20, 30, 10, 20}, t.items[ending].box.rect);
    check_rect((cog_rect){30, 0, 10, 50}, t.items[filling].box.rect);
}

// Go's TestARowsBaselineFollowsWhereItsFirstChildWillLie: a first child that fills the row across lies at its top,
// whatever the row's alignment, and so does the baseline taken from it.
TEST(layout_takes_a_rows_baseline_from_where_its_first_child_will_lie) {
    tree t = {};
    uint32_t outer =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_BASELINE});
    uint32_t inner = add(&t, outer,
                         (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_HORIZONTAL, .height = 50,
                                          .align_y = COG_UI_CENTER});
    uint32_t filling = add_glyphs(&t, inner, 20, 5, (cog_ui_element){.stretch_y = 1});
    uint32_t beside = add_glyphs(&t, outer, 20, 10, (cog_ui_element){});
    lay_out(&t, outer, screen);
    check_rect((cog_rect){0, 5, 10, 50}, t.items[filling].box.rect);
    check_rect((cog_rect){10, 0, 10, 20}, t.items[beside].box.rect);
}

// Go's TestOnlyAHorizontalAlignsOnBaselines: elsewhere a baseline alignment centres.
TEST(layout_aligns_on_baselines_across_a_horizontal_alone) {
    tree t = {};
    uint32_t overlay = add(&t, NONE, (cog_ui_element){.width = 30, .height = 40, .align_y = COG_UI_BASELINE});
    uint32_t first = add_glyphs(&t, overlay, 20, 5, (cog_ui_element){});
    uint32_t second = add_glyphs(&t, overlay, 10, 5, (cog_ui_element){});
    lay_out(&t, overlay, screen);
    check_rect((cog_rect){0, 10, 10, 20}, t.items[first].box.rect);
    check_rect((cog_rect){0, 15, 10, 10}, t.items[second].box.rect);
}

// Go's TestAChildOnABaselineShrinksIntoTheRoomBelowItsTop: what sits lower has less room to shrink into, and a row
// squeezed by its column holds the baseline and what its children's minimums need below it. KEEP_HEIGHT for Go's
// weights of 0, and an edge at the top for Go's Top(100).
TEST(layout_shrinks_a_child_on_a_baseline_into_the_room_below_its_top) {
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_HORIZONTAL, .height = 50,
                                        .align_y = COG_UI_BASELINE});
    uint32_t high = add_glyphs(&t, row, 40, 35, (cog_ui_element){});
    uint32_t low = add_glyphs(&t, row, 40, 5, (cog_ui_element){});
    uint32_t kept = add_glyphs(&t, row, 40, 5, (cog_ui_element){.flags = COG_UI_KEEP_HEIGHT});
    uint32_t column = add(&t, NONE,
                          (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_TOP, .layout = COG_UI_VERTICAL,
                                           .height = 70, .edges.top = 100});
    uint32_t squeezed = add(&t, column,
                            (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL,
                                             .align_y = COG_UI_BASELINE});
    add_glyphs(&t, squeezed, 40, 35, (cog_ui_element){});
    uint32_t held = add_glyphs(&t, squeezed, 40, 5, (cog_ui_element){.min_height = 10});
    uint32_t below = add(&t, column, (cog_ui_element){.flags = COG_UI_KEEP_HEIGHT, .width = 10, .height = 60});
    lay_out(&t, row, screen);
    lay_out(&t, column, screen);
    check_rect((cog_rect){0, 0, 10, 40}, t.items[high].box.rect);
    check_rect((cog_rect){10, 30, 10, 20}, t.items[low].box.rect);
    check_rect((cog_rect){20, 30, 10, 40}, t.items[kept].box.rect);
    // The row needs the baseline, 35 down, and 5 of the second's least below it.
    check_rect((cog_rect){0, 100, 20, 40}, t.items[squeezed].box.rect);
    check_rect((cog_rect){10, 130, 10, 10}, t.items[held].box.rect);
    check_rect((cog_rect){0, 140, 10, 60}, t.items[below].box.rect);
}

// Go's TestAChildOfARelativeHeightDoesNotSitOnItsRowsBaseline: it neither moves the others nor grows the row, and is
// centred. Changed: a share adds to the height set, so the children with shares have no height of their own.
TEST(layout_sits_no_child_whose_height_is_a_share_on_its_rows_baseline) {
    tree t = {};
    uint32_t set = add(&t, NONE,
                       (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_HORIZONTAL, .height = 100,
                                        .align_y = COG_UI_BASELINE});
    uint32_t sitting = add_glyphs(&t, set, 20, 5, (cog_ui_element){});
    uint32_t half = add_glyphs(&t, set, 0, 15, (cog_ui_element){.height_share = 0.5f});
    uint32_t unsized =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_BASELINE});
    uint32_t only = add_glyphs(&t, unsized, 20, 15, (cog_ui_element){});
    uint32_t whole = add_glyphs(&t, unsized, 0, 5, (cog_ui_element){.height_share = 1});
    lay_out(&t, set, screen);
    lay_out(&t, unsized, screen);
    check_rect((cog_rect){0, 0, 10, 20}, t.items[sitting].box.rect);
    check_rect((cog_rect){10, 25, 10, 50}, t.items[half].box.rect);
    check_rect((cog_rect){0, 0, 20, 20}, t.items[unsized].box.rect);
    check_rect((cog_rect){0, 0, 10, 20}, t.items[only].box.rect);
    check_rect((cog_rect){10, 0, 10, 20}, t.items[whole].box.rect);
}

// ---- wrapping

// Adds under parent an AUTO element of content of a size that can shrink to a least: Go's declareShrinkableBox.
static uint32_t add_shrinkable(tree *t, uint32_t parent, float width, float height, float least_width,
                               float least_height) {
    uint32_t i = add(t, parent,
                     (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .min_width = least_width, .min_height = least_height});
    add(t, i, box(width, height));
    return i;
}

static const cog_ui_element wrapping_row = {.flags = COG_UI_AUTO_SIZE | COG_UI_WRAP, .layout = COG_UI_HORIZONTAL};

// Go's TestAWrappingHorizontalIsSizedAsOneLineForItsParent.
TEST(layout_sizes_a_wrapping_horizontal_as_one_line_for_its_parent) {
    tree t = {};
    cog_ui_element row = wrapping_row;
    row.gap_x = 10, row.gap_y = 5;
    uint32_t root = add(&t, NONE, row);
    add(&t, root, box(40, 10));
    add(&t, root, box(40, 20));
    uint32_t last = add(&t, root, box(40, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 140, 20}, t.items[root].box.rect);
    check_rect((cog_rect){100, 0, 40, 10}, t.items[last].box.rect);
}

// Go's TestAWrappingHorizontalBreaksAtItsFinalWidthAndGrowsTaller: the first line holds two boxes and their gap, 90
// of the 100, and the lines lie their gap apart.
TEST(layout_breaks_a_wrapping_horizontal_at_its_final_width_and_grows_it_taller) {
    tree t = {};
    uint32_t root =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = 100});
    cog_ui_element row = wrapping_row;
    row.gap_x = 10, row.gap_y = 5;
    uint32_t wrapping = add(&t, root, row);
    uint32_t a = add(&t, wrapping, box(40, 10)), b = add(&t, wrapping, box(40, 20)), c = add(&t, wrapping, box(40, 10));
    uint32_t below = add(&t, root, box(100, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 100, 35}, t.items[wrapping].box.rect);
    check_rect((cog_rect){0, 0, 40, 10}, t.items[a].box.rect);
    check_rect((cog_rect){50, 0, 40, 20}, t.items[b].box.rect);
    check_rect((cog_rect){0, 25, 40, 10}, t.items[c].box.rect);
    check_rect((cog_rect){0, 35, 100, 10}, t.items[below].box.rect);
    check_rect((cog_rect){0, 0, 100, 45}, t.items[root].box.rect);
}

// Go's TestAWrappingHorizontalsMinimumHeightIsItsLines: its lines never get shorter, so in a vertical too short for
// it what it lies beside gives way.
TEST(layout_gives_a_wrapping_horizontal_its_lines_for_its_least_height) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.layout = COG_UI_VERTICAL, .width = 100, .height = 100});
    cog_ui_element row = wrapping_row;
    row.gap_y = 5;
    uint32_t wrapping = add(&t, root, row);
    add_picture(&t, wrapping, 60, 40);
    uint32_t second = add_picture(&t, wrapping, 60, 40);
    uint32_t beside = add_picture(&t, root, 100, 70);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 100, 85}, t.items[wrapping].box.rect);
    check_rect((cog_rect){0, 45, 60, 40}, t.items[second].box.rect);
    check_rect((cog_rect){0, 85, 100, 15}, t.items[beside].box.rect);
}

// Go's TestAWrappingHorizontalCanBeAsNarrowAsItsWidestChild: a parent too narrow for it makes it reflow, down to its
// widest child's least and not the sum of them.
TEST(layout_lets_a_wrapping_horizontal_be_as_narrow_as_its_widest_child) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = 30});
    cog_ui_element row = wrapping_row;
    row.gap_x = 5;
    uint32_t wrapping = add(&t, root, row);
    add(&t, wrapping, least(40, 10));
    uint32_t widest = add(&t, wrapping, least(50, 10));
    add(&t, wrapping, least(20, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 50, 30}, t.items[wrapping].box.rect);
    check_rect((cog_rect){0, 10, 50, 10}, t.items[widest].box.rect);
}

// Go's TestAChildWiderThanItsWrappingHorizontalHasALineToItself: a child too wide for a line has one to itself and
// is shrunk into it. Changed: a box stands for Go's wrapped text, which #1769 brings.
TEST(layout_gives_a_child_wider_than_its_wrapping_horizontal_a_line_to_itself) {
    tree t = {};
    cog_ui_element row = wrapping_row;
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, row.width = 100;
    uint32_t root = add(&t, NONE, row);
    uint32_t a = add(&t, root, box(30, 20)), b = add(&t, root, box(300, 60)), c = add(&t, root, box(30, 20));
    uint32_t kept = add(&t, root, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH, .width = 200, .height = 20});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 30, 20}, t.items[a].box.rect);
    check_rect((cog_rect){0, 20, 100, 60}, t.items[b].box.rect);
    check_rect((cog_rect){0, 80, 30, 20}, t.items[c].box.rect);
    check_rect((cog_rect){0, 100, 200, 20}, t.items[kept].box.rect);
    check_rect((cog_rect){0, 0, 100, 120}, t.items[root].box.rect);
}

// Go's TestEachLineOfAWrappingHorizontalSharesItsOwnRoomAlongIt.
TEST(layout_shares_each_lines_own_room_along_a_wrapping_horizontal) {
    tree t = {};
    cog_ui_element row = wrapping_row;
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, row.width = 100;
    uint32_t root = add(&t, NONE, row);
    uint32_t a = add(&t, root, (cog_ui_element){.width = 40, .height = 10, .stretch_x = 1});
    uint32_t b = add(&t, root, box(40, 10));
    uint32_t c = add(&t, root, (cog_ui_element){.width = 40, .height = 10, .stretch_x = 1});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 60, 10}, t.items[a].box.rect);
    check_rect((cog_rect){60, 0, 40, 10}, t.items[b].box.rect);
    check_rect((cog_rect){0, 10, 100, 10}, t.items[c].box.rect);
}

// Go's TestEachLineOfAWrappingHorizontalSpreadsItsChildrenAlongIt: three boxes 40 wide in lines of 100.
TEST(layout_spreads_each_lines_children_along_a_wrapping_horizontal) {
    const struct {
        uint8_t alignment;
        extent expected[3];
    } cases[] = {
        {COG_UI_START, {{0, 40}, {40, 40}, {0, 40}}},         {COG_UI_CENTER, {{10, 40}, {50, 40}, {30, 40}}},
        {COG_UI_END, {{20, 40}, {60, 40}, {60, 40}}},         {COG_UI_STRETCH, {{0, 40}, {40, 40}, {0, 40}}},
        {COG_UI_SPACE_BETWEEN, {{0, 40}, {60, 40}, {0, 40}}}, {COG_UI_SPACE_AROUND, {{5, 40}, {55, 40}, {30, 40}}},
    };
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        tree t = {};
        cog_ui_element row = wrapping_row;
        row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, row.width = 100, row.align_x = cases[index].alignment;
        uint32_t root = add(&t, NONE, row);
        for (int i = 0; i < 3; i++) add(&t, root, box(40, 10));
        lay_out(&t, root, screen);
        check_extents(&t, root + 1, 0, cases[index].expected, 3);
    }
}

// Go's TestAlignStretchSplitsTheSpareRoomOfEachLine: along the main axis stretch alignment splits a line's spare room
// among its own AUTO children.
TEST(layout_splits_each_lines_spare_room_by_stretch_alignment) {
    tree t = {};
    cog_ui_element row = wrapping_row;
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, row.width = 100, row.align_x = COG_UI_STRETCH;
    uint32_t root = add(&t, NONE, row);
    uint32_t a = add(&t, root, least(40, 10)), b = add(&t, root, least(40, 10)), c = add(&t, root, least(40, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 50, 10}, t.items[a].box.rect);
    check_rect((cog_rect){50, 0, 50, 10}, t.items[b].box.rect);
    check_rect((cog_rect){0, 10, 100, 10}, t.items[c].box.rect);
}

// Go's TestEachLineOfAWrappingHorizontalAlignsItsChildrenAcrossIt: a line is as tall as the tallest in it, and lines
// stack from the start, whatever height the element has; the same holds with one line alone. The first line holds
// the first two, 30 tall, and the second the third; the fourth is the horizontal, 90 tall.
TEST(layout_aligns_each_lines_children_across_a_wrapping_horizontal) {
    const struct {
        uint8_t alignment;
        extent expected[4];
    } cases[] = {
        {COG_UI_START, {{0, 10}, {0, 30}, {30, 10}, {0, 90}}},
        {COG_UI_CENTER, {{10, 10}, {0, 30}, {30, 10}, {0, 90}}},
        {COG_UI_END, {{20, 10}, {0, 30}, {30, 10}, {0, 90}}},
        {COG_UI_STRETCH, {{0, 30}, {0, 30}, {30, 10}, {0, 90}}},
    };
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        tree t = {};
        cog_ui_element row = wrapping_row;
        row.flags = COG_UI_WRAP, row.width = 100, row.height = 90, row.align_y = cases[index].alignment;
        uint32_t root = add(&t, NONE, row);
        add(&t, root, least(40, 10));
        add(&t, root, box(40, 30));
        add(&t, root, least(40, 10));
        lay_out(&t, root, screen);
        check_extents(&t, root + 1, 1, cases[index].expected, 3);
        check_extents(&t, root, 1, &cases[index].expected[3], 1);
    }
}

// Go's TestAShareAcrossALineIsOfTheWrappingHorizontalAndIsCutToTheLine: a share is of the element's content box, as
// in any parent, and a line cuts what is taller than it.
TEST(layout_takes_a_share_across_a_line_of_the_wrapping_horizontal_and_cuts_it_to_the_line) {
    tree t = {};
    cog_ui_element row = wrapping_row;
    row.flags = COG_UI_WRAP, row.width = 100, row.height = 200;
    uint32_t root = add(&t, NONE, row);
    cog_ui_element whole = least(40, 0), tenth = least(40, 0);
    whole.height_share = 1, tenth.height_share = 0.1f;
    uint32_t a = add(&t, root, box(60, 40)), b = add(&t, root, whole), c = add(&t, root, tenth);
    uint32_t d = add(&t, root, box(60, 40));
    lay_out(&t, root, screen);
    // The shares count while the parent is sized, its height being set: 200 makes the first line that tall, and 20
    // leaves the second to its box.
    check_rect((cog_rect){0, 0, 60, 40}, t.items[a].box.rect);
    check_rect((cog_rect){60, 0, 40, 200}, t.items[b].box.rect);
    check_rect((cog_rect){0, 200, 40, 20}, t.items[c].box.rect);
    check_rect((cog_rect){40, 200, 60, 40}, t.items[d].box.rect);

    // With no height set the share gives the line nothing: it is of the 50 the two lines are, and the first is 40.
    tree u = {};
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, row.height = 0;
    root = add(&u, NONE, row);
    add(&u, root, box(60, 40));
    b = add(&u, root, whole);
    add(&u, root, box(100, 10));
    lay_out(&u, root, screen);
    check_rect((cog_rect){60, 0, 40, 40}, u.items[b].box.rect);
    check_rect((cog_rect){0, 0, 100, 50}, u.items[root].box.rect);
}

// Go's TestSharesThatFillALineDoNotWrap and TestSharesThatFillALongLineDoNotWrap: shares break a line as they come,
// and the line rounds them together.
TEST(layout_wraps_no_shares_that_fill_a_line) {
    tree t = {};
    cog_ui_element row = wrapping_row;
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, row.width = 100;
    uint32_t root = add(&t, NONE, row);
    for (int i = 0; i < 3; i++) add(&t, root, (cog_ui_element){.width_share = 1.0f / 3, .height = 10});
    lay_out(&t, root, screen);
    const extent thirds[] = {{0, 34}, {34, 33}, {67, 33}};
    check_extents(&t, root + 1, 0, thirds, 3);
    CHECK_EQ_FLOAT(0, t.items[root + 3].box.rect.y, 0);

    tree u = {};
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP | COG_UI_KEEP_WIDTH, row.width = 24187;
    root = add(&u, NONE, row);
    uint32_t last = 0;
    for (int i = 0; i < 30; i++) last = add(&u, root, (cog_ui_element){.width_share = 1.0f / 30, .height = 10});
    lay_out(&u, root, screen);
    check_rect((cog_rect){23381, 0, 806, 10}, u.items[last].box.rect);
}

// Go's TestAWrappingHorizontalAsLongAsItsChildrenDoesNotWrap: it breaks by the sum its own width came from, of
// lengths that are no whole units too, rounding nothing as Go's did.
TEST(layout_wraps_no_horizontal_as_long_as_its_children) {
    enum { COUNT = 200 };
    static cog_ui_element elements[COUNT + 1];
    static ui_item items[COUNT + 1];
    elements[0] = wrapping_row;
    elements[0].flags |= COG_UI_KEEP_WIDTH;
    items[0] = (ui_item){.element = &elements[0], .children = COUNT, .length = COUNT + 1, .baseline = -1};
    for (int i = 1; i <= COUNT; i++) {
        elements[i] = box(113.0f / 3, 10);
        items[i] = (ui_item){.element = &elements[i], .length = 1, .baseline = -1};
    }
    bool logged = false;
    ui_layout(items, screen, 0, &logged);
    CHECK_EQ_FLOAT(0, items[COUNT].box.rect.y, 0);
}

// Go's TestWhatTakesAPlaceInALineOfAWrappingHorizontal: a zeroed child has its place and its gap, and one that floats
// has neither.
TEST(layout_gives_a_zeroed_child_its_place_in_a_wrapping_horizontals_line) {
    tree t = {};
    cog_ui_element row = wrapping_row;
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, row.width = 100, row.gap_x = 15, row.gap_y = 1;
    uint32_t root = add(&t, NONE, row);
    add(&t, root, box(40, 10));
    add(&t, root, (cog_ui_element){});
    uint32_t floating = add(&t, root,
                            (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_LEFT, .width = 40, .height = 10,
                                             .edges.left = 7});
    uint32_t last = add(&t, root, box(40, 10));
    lay_out(&t, root, screen);
    // 40, a gap, nothing, a gap and 40 are 110.
    check_rect((cog_rect){7, 0, 40, 10}, t.items[floating].box.rect);
    check_rect((cog_rect){0, 11, 40, 10}, t.items[last].box.rect);
    check_rect((cog_rect){0, 0, 100, 21}, t.items[root].box.rect);
}

// Go's TestEachLineOfAWrappingHorizontalHasItsOwnBaseline: each line grows to hold its two on one baseline, 30, then
// 26.
TEST(layout_gives_each_line_of_a_wrapping_horizontal_its_own_baseline) {
    tree t = {};
    cog_ui_element row = wrapping_row;
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, row.width = 20, row.align_y = COG_UI_BASELINE;
    uint32_t root = add(&t, NONE, row);
    uint32_t a = add_glyphs(&t, root, 20, 5, (cog_ui_element){});
    uint32_t b = add_glyphs(&t, root, 20, 15, (cog_ui_element){});
    uint32_t c = add_glyphs(&t, root, 20, 18, (cog_ui_element){});
    uint32_t d = add_glyphs(&t, root, 20, 12, (cog_ui_element){});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 10, 10, 20}, t.items[a].box.rect);
    check_rect((cog_rect){10, 0, 10, 20}, t.items[b].box.rect);
    check_rect((cog_rect){0, 30, 10, 20}, t.items[c].box.rect);
    check_rect((cog_rect){10, 36, 10, 20}, t.items[d].box.rect);
    check_rect((cog_rect){0, 0, 20, 56}, t.items[root].box.rect);
}

// Go's TestAWrappingHorizontalsBaselineIsItsFirstLines: its baseline, as its parent sees it, is its first line's: the
// one that line's children share, or its first child's where it lies in that line. Changed: each row is a root of its
// own at the top.
TEST(layout_gives_a_wrapping_horizontal_its_first_lines_baseline) {
    const cog_ui_element outer = {.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_BASELINE};
    cog_ui_element row = wrapping_row;
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP;

    tree t = {};
    uint32_t root = add(&t, NONE, outer);
    row.width = 10;
    uint32_t inner = add(&t, root, row);
    uint32_t a = add_glyphs(&t, inner, 20, 5, (cog_ui_element){});
    add_glyphs(&t, inner, 20, 18, (cog_ui_element){});
    uint32_t beside = add_glyphs(&t, root, 20, 15, (cog_ui_element){});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 10, 10, 20}, t.items[a].box.rect);
    check_rect((cog_rect){10, 0, 10, 20}, t.items[beside].box.rect);

    // The first child lies at the end of a line 30 tall, not of the row's 80, so its baseline is 15 down.
    tree u = {};
    root = add(&u, NONE, outer);
    cog_ui_element tall = row;
    tall.flags = COG_UI_WRAP, tall.width = 20, tall.height = 80, tall.align_y = COG_UI_END;
    inner = add(&u, root, tall);
    a = add_glyphs(&u, inner, 20, 5, (cog_ui_element){});
    add(&u, inner, box(10, 30));
    add_glyphs(&u, inner, 20, 18, (cog_ui_element){});
    beside = add_glyphs(&u, root, 20, 18, (cog_ui_element){});
    lay_out(&u, root, screen);
    check_rect((cog_rect){0, 13, 10, 20}, u.items[a].box.rect);
    check_rect((cog_rect){20, 0, 10, 20}, u.items[beside].box.rect);

    // The first line shares a baseline 15 down, whatever the second's is, so it lies 3 below a neighbour's, 18 down.
    tree v = {};
    root = add(&v, NONE, outer);
    row.width = 20, row.align_y = COG_UI_BASELINE;
    inner = add(&v, root, row);
    add_glyphs(&v, inner, 20, 5, (cog_ui_element){});
    uint32_t b = add_glyphs(&v, inner, 20, 15, (cog_ui_element){});
    add_glyphs(&v, inner, 20, 19, (cog_ui_element){});
    beside = add_glyphs(&v, root, 20, 18, (cog_ui_element){});
    lay_out(&v, root, screen);
    check_rect((cog_rect){10, 3, 10, 20}, v.items[b].box.rect);
    check_rect((cog_rect){20, 0, 10, 20}, v.items[beside].box.rect);
}

// The second half of Go's TestMeasureCountsTheLinesOfAWrappingHorizontal: what it broke into in one area is not
// carried to the next. Changed: cog has no Measure.
TEST(layout_breaks_a_wrapping_horizontal_anew_in_each_area) {
    tree t = {};
    uint32_t root = add(&t, NONE, wrapping_row);
    add(&t, root, box(40, 10));
    add(&t, root, box(40, 10));
    uint32_t last = add(&t, root, box(40, 10));
    lay_out(&t, root, (cog_rect){0, 0, 50, 600});
    check_rect((cog_rect){0, 0, 50, 30}, t.items[root].box.rect);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 120, 10}, t.items[root].box.rect);
    check_rect((cog_rect){80, 0, 40, 10}, t.items[last].box.rect);
}

static const cog_ui_element wrapping_column = {.flags = COG_UI_AUTO_WIDTH | COG_UI_WRAP, .layout = COG_UI_VERTICAL};

// Go's TestAWrappingVerticalOfASetHeightBreaksIntoColumns: two columns, 30 and 20 wide, their gap apart.
TEST(layout_breaks_a_wrapping_vertical_of_a_set_height_into_columns) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    cog_ui_element column = wrapping_column;
    column.height = 100, column.gap_y = 10, column.gap_x = 5;
    uint32_t wrapping = add(&t, root, column);
    uint32_t a = add(&t, wrapping, box(10, 40)), b = add(&t, wrapping, box(30, 40)), c = add(&t, wrapping, box(20, 40));
    uint32_t beside = add(&t, root, box(10, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 55, 100}, t.items[wrapping].box.rect);
    check_rect((cog_rect){0, 0, 10, 40}, t.items[a].box.rect);
    check_rect((cog_rect){0, 50, 30, 40}, t.items[b].box.rect);
    check_rect((cog_rect){35, 0, 20, 40}, t.items[c].box.rect);
    check_rect((cog_rect){55, 0, 10, 10}, t.items[beside].box.rect);
    check_rect((cog_rect){0, 0, 65, 100}, t.items[root].box.rect);
}

// Go's TestAVerticalWrapsOnlyAtAHeightSetOnIt: a height set is one known before layout, its own or a share of one,
// within its limits; any other vertical stays in one column and lays out as one that does not wrap. A column is as
// wide as what is in it, and one column the whole width of a vertical that does not wrap. Changed: Go's unset height
// is AUTO.
TEST(layout_wraps_a_vertical_only_at_a_height_set_on_it) {
    const struct {
        cog_ui_element set;
        bool wraps;
    } cases[] = {
        {{.height = 100}, true},
        {{.height_share = 1}, true},
        {{.height = 300, .max_height = 100}, true},
        {{.flags = COG_UI_AUTO_HEIGHT, .max_height = 100}, false},
        {{.flags = COG_UI_AUTO_HEIGHT | COG_UI_TOP | COG_UI_BOTTOM}, false},
        {{.flags = COG_UI_AUTO_HEIGHT, .stretch_y = 1}, false},
        {{.flags = COG_UI_AUTO_HEIGHT, .min_height = 100}, false},
    };
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        tree t = {};
        uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 100});
        cog_ui_element vertical = cases[index].set;
        vertical.flags |= COG_UI_WRAP, vertical.layout = COG_UI_VERTICAL, vertical.width = 50;
        vertical.align_x = COG_UI_STRETCH;
        uint32_t column = add(&t, root, vertical);
        add(&t, column, box(10, 60));
        cog_ui_element set = least(10, 10);
        set.flags = COG_UI_AUTO_WIDTH, set.height = 60;
        uint32_t second = add(&t, column, set);
        uint32_t third = add(&t, column, least(10, 10));
        lay_out(&t, root, screen);
        CHECK(cases[index].wraps == (t.items[second].box.rect.x > 0));
        CHECK_EQ_FLOAT(cases[index].wraps ? 10 : 50, t.items[third].box.rect.w, 0);
    }
}

// Go's TestEachColumnOfAWrappingVerticalStretchesAndAlignsItsOwnChildren.
TEST(layout_stretches_and_aligns_each_columns_own_children) {
    tree t = {};
    cog_ui_element column = wrapping_column;
    column.height = 100, column.align_x = COG_UI_STRETCH, column.align_y = COG_UI_END;
    uint32_t root = add(&t, NONE, column);
    uint32_t a = add(&t, root, box(30, 40));
    cog_ui_element stretching = least(10, 10), set = least(10, 10);
    stretching.flags = set.flags = COG_UI_AUTO_WIDTH;
    stretching.height = set.height = 40, stretching.stretch_y = 1;
    uint32_t b = add(&t, root, stretching), c = add(&t, root, box(20, 40)), d = add(&t, root, set);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 30, 40}, t.items[a].box.rect);
    check_rect((cog_rect){0, 40, 30, 60}, t.items[b].box.rect);
    check_rect((cog_rect){30, 20, 20, 40}, t.items[c].box.rect);
    check_rect((cog_rect){30, 60, 20, 40}, t.items[d].box.rect);
    check_rect((cog_rect){0, 0, 50, 100}, t.items[root].box.rect);
}

// Go's TestAWrappingVerticalBreaksByHeightsWithNothingWrapped: the columns are broken by the heights its children
// have with nothing wrapped, padding and gaps as they will be. A content box 80 tall with gaps of 5: 25, 25 and 10
// fill 70; then 40, and 20 after it makes 65, the image 10 tall by its ratio at its width. Changed: cog has no shares
// of padding and gaps, so they are exact; a box stands for Go's line of text.
TEST(layout_breaks_a_wrapping_vertical_by_heights_with_nothing_wrapped) {
    tree t = {};
    cog_ui_element column = wrapping_column;
    column.height = 100, column.padding = (cog_insets){0, 10, 0, 10}, column.gap_y = 5;
    uint32_t root = add(&t, NONE, column);
    uint32_t row = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    add(&t, row, box(10, 15));
    add(&t, row, box(10, 25));
    uint32_t inner =
        add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL, .gap_y = 5});
    add(&t, inner, box(10, 10));
    add(&t, inner, box(10, 10));
    uint32_t image = add_image(&t, root, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 20});
    uint32_t half = add(&t, root, (cog_ui_element){.width = 20, .height_share = 0.5f});
    uint32_t text = add(&t, root, box(90, 20));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 10, 20, 25}, t.items[row].box.rect);
    check_rect((cog_rect){0, 40, 10, 25}, t.items[inner].box.rect);
    check_rect((cog_rect){0, 70, 20, 10}, t.items[image].box.rect);
    check_rect((cog_rect){20, 10, 20, 40}, t.items[half].box.rect);
    check_rect((cog_rect){20, 55, 90, 20}, t.items[text].box.rect);
}

// Go's TestAWrappingVerticalBreaksAtAShareOfWhatRelativePaddingLeaves. Changed: cog has no shares of padding, so the
// overlay's is exact.
TEST(layout_breaks_a_wrapping_vertical_at_a_share_of_what_its_parents_padding_leaves) {
    tree t = {};
    uint32_t root =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 200, .padding = {0, 50, 0, 50}});
    cog_ui_element column = wrapping_column;
    column.height_share = 1;
    uint32_t wrapping = add(&t, root, column);
    for (int i = 0; i < 4; i++) add(&t, wrapping, box(20, 50));
    lay_out(&t, root, screen);
    const extent along_x[] = {{0, 20}, {0, 20}, {20, 20}, {20, 20}}, along_y[] = {{50, 50}, {100, 50}, {50, 50}, {100, 50}};
    check_extents(&t, wrapping + 1, 0, along_x, 4);
    check_extents(&t, wrapping + 1, 1, along_y, 4);
}

// Go's TestAWrappingVerticalTooNarrowNarrowsItsColumns: columns of 40, 80 and 30 are to fit 91 beside their gaps: the
// third has no room above its least, and the others give by theirs, 30 and 60, made whole together.
TEST(layout_narrows_the_columns_of_a_wrapping_vertical_too_narrow_for_them) {
    tree t = {};
    cog_ui_element column = wrapping_column;
    column.flags = COG_UI_WRAP, column.height = 100, column.width = 101, column.gap_x = 5;
    uint32_t root = add(&t, NONE, column);
    uint32_t a = add(&t, root, (cog_ui_element){.width = 40, .height = 60, .min_width = 10});
    uint32_t b = add(&t, root, (cog_ui_element){.width = 80, .height = 60, .min_width = 20});
    uint32_t c = add(&t, root, (cog_ui_element){.width = 30, .height = 60, .min_width = 30});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 101, 100}, t.items[root].box.rect);
    const extent along_x[] = {{0, 20}, {25, 41}, {71, 30}};
    check_extents(&t, a, 0, along_x, 1);
    check_extents(&t, b, 0, &along_x[1], 1);
    check_extents(&t, c, 0, &along_x[2], 1);
}

// Go's TestAWrappingVerticalShrinksTheChildrenOfEachColumnToItsFinalHeight: it can be as short as its tallest column
// allows, and its columns then shrink their children.
TEST(layout_shrinks_the_children_of_each_column_to_the_wrapping_verticals_final_height) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_VERTICAL, .height = 40});
    cog_ui_element column = wrapping_column;
    column.height = 100;
    uint32_t wrapping = add(&t, root, column);
    cog_ui_element half = least(10, 5), whole = least(10, 30);
    half.flags = whole.flags = COG_UI_AUTO_WIDTH;
    half.height = 50, whole.height = 100;
    uint32_t a = add(&t, wrapping, half), b = add(&t, wrapping, half), c = add(&t, wrapping, whole);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 20, 40}, t.items[wrapping].box.rect);
    check_rect((cog_rect){0, 0, 10, 20}, t.items[a].box.rect);
    check_rect((cog_rect){0, 20, 10, 20}, t.items[b].box.rect);
    check_rect((cog_rect){10, 0, 10, 40}, t.items[c].box.rect);
}

// Go's TestAWrappingHorizontalInAColumnCountsAsOneLine: a wrapping horizontal counts as one line while a column is
// broken, and its own lines afterwards leave the columns as they are, layout after layout.
TEST(layout_counts_a_wrapping_horizontal_in_a_column_as_one_line) {
    tree t = {};
    cog_ui_element column = wrapping_column;
    column.flags = COG_UI_WRAP, column.height = 50, column.width = 40;
    uint32_t root = add(&t, NONE, column);
    uint32_t row = add(&t, root, wrapping_row);
    add(&t, row, least(40, 20));
    uint32_t second = add(&t, row, least(40, 20));
    uint32_t below = add(&t, root, least(10, 30));
    for (int layout = 0; layout < 2; layout++) {
        lay_out(&t, root, screen);
        check_rect((cog_rect){0, 0, 40, 40}, t.items[row].box.rect);
        check_rect((cog_rect){0, 20, 40, 20}, t.items[second].box.rect);
        check_rect((cog_rect){0, 40, 10, 30}, t.items[below].box.rect);
    }
}

// Go's TestAWrappingVerticalIsBrokenAnewByEachLayout: what it broke into in one layout is not carried to the next,
// where it may wrap otherwise or not at all. Changed: cog has no Measure, so its parent's height is what changes; and
// its share is AUTO, so that its content counts while its parent is sized.
TEST(layout_breaks_a_wrapping_vertical_anew_in_each_layout) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 100});
    cog_ui_element column = wrapping_column;
    column.flags |= COG_UI_AUTO_HEIGHT, column.height_share = 1;
    uint32_t wrapping = add(&t, root, column);
    add(&t, wrapping, box(10, 60));
    uint32_t second = add(&t, wrapping, box(20, 60));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 30, 100}, t.items[wrapping].box.rect);
    t.elements[root].flags = COG_UI_AUTO_SIZE;
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 20, 120}, t.items[wrapping].box.rect);
    check_rect((cog_rect){0, 60, 20, 60}, t.items[second].box.rect);
}

// Go's TestAnOverlayAndAGridDoNotWrap.
TEST(layout_wraps_no_overlay_or_grid) {
    tree t = {};
    uint32_t overlay = add(&t, NONE, (cog_ui_element){.flags = COG_UI_WRAP, .width = 50, .height = 50});
    add(&t, overlay, box(40, 10));
    uint32_t second = add(&t, overlay, box(40, 10));
    uint32_t spacer = add(&t, overlay, (cog_ui_element){.stretch_x = 1, .stretch_y = 1});
    uint32_t grid = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_WRAP, .layout = COG_UI_GRID, .columns = 2, .width = 100,
                                         .height = 20});
    add(&t, grid, box(40, 10));
    uint32_t b = add(&t, grid, box(40, 10)), c = add(&t, grid, box(40, 10));
    lay_out(&t, overlay, screen);
    lay_out(&t, grid, screen);
    check_rect((cog_rect){0, 0, 40, 10}, t.items[second].box.rect);
    check_rect((cog_rect){0, 0, 50, 50}, t.items[overlay].box.rect);
    check_rect((cog_rect){0, 0, 50, 50}, t.items[spacer].box.rect);
    check_rect((cog_rect){50, 0, 40, 10}, t.items[b].box.rect);
    check_rect((cog_rect){0, 10, 40, 10}, t.items[c].box.rect);
}

// Go's TestAWrappingHorizontalInACellBreaksAtTheCellsWidth: the column narrows from the row's one line of 120, and the
// grid's row grows to hold its two.
TEST(layout_breaks_a_wrapping_horizontal_in_a_cell_at_the_cells_width) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_GRID, .columns = 1, .width = 90});
    uint32_t row = add(&t, root, wrapping_row);
    add(&t, row, least(40, 10));
    add(&t, row, least(40, 10));
    uint32_t third = add(&t, row, least(40, 10));
    uint32_t below = add(&t, root, box(10, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 90, 20}, t.items[row].box.rect);
    check_rect((cog_rect){0, 10, 40, 10}, t.items[third].box.rect);
    check_rect((cog_rect){0, 20, 10, 10}, t.items[below].box.rect);
}

// Go's TestAShareOfACellWrapsNoVertical: a cell's height is not known before layout, so a share of it wraps nothing,
// even in a grid of a set height.
TEST(layout_wraps_no_vertical_by_a_share_of_its_cell) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.layout = COG_UI_GRID, .columns = 1, .width = 30, .height = 100});
    cog_ui_element column = wrapping_column;
    column.height_share = 1;
    uint32_t wrapping = add(&t, root, column);
    add(&t, wrapping, box(10, 60));
    uint32_t second = add(&t, wrapping, box(10, 60));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 50, 10, 50}, t.items[second].box.rect);
}

// Go's TestAGridInAWrappingElement: a grid goes into a line as any child does, and into a column by the height of its
// rows with their gaps. The grid is 45 tall, and 20 more do not fit its column of 60. Changed: each is a root of its
// own at the top.
TEST(layout_puts_a_grid_into_a_wrapping_elements_lines) {
    const cog_ui_element grid = {.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID, .columns = 1, .gap_y = 5};
    tree t = {};
    cog_ui_element column = wrapping_column;
    column.height = 60;
    uint32_t root = add(&t, NONE, column);
    uint32_t a = add(&t, root, grid);
    add(&t, a, box(20, 20));
    add(&t, a, box(20, 20));
    uint32_t beside = add(&t, root, box(10, 20));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 20, 45}, t.items[a].box.rect);
    check_rect((cog_rect){20, 0, 10, 20}, t.items[beside].box.rect);

    tree u = {};
    cog_ui_element row = wrapping_row;
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, row.width = 50;
    root = add(&u, NONE, row);
    a = add(&u, root, grid);
    add(&u, a, box(20, 20));
    add(&u, a, box(20, 20));
    uint32_t below = add(&u, root, box(40, 10));
    lay_out(&u, root, screen);
    check_rect((cog_rect){0, 0, 20, 45}, u.items[a].box.rect);
    check_rect((cog_rect){0, 45, 40, 10}, u.items[below].box.rect);
}

// Go's TestALineClipsNothingAndItsElementDoes, its layout: the columns of 40 and 80 narrow by their room above their
// least, nothing, whole pixels. Changed: clips come with drawing.
TEST(layout_narrows_columns_with_no_least_by_their_lengths) {
    tree t = {};
    cog_ui_element column = wrapping_column;
    column.flags = COG_UI_WRAP, column.height = 40, column.width = 100;
    uint32_t root = add(&t, NONE, column);
    uint32_t kept = add(&t, root, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH, .width = 40, .height = 30});
    uint32_t second = add(&t, root, box(80, 30));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 40, 30}, t.items[kept].box.rect);
    const extent along_x[] = {{33, 67}};
    check_extents(&t, second, 0, along_x, 1);
}

// ---- grids

static const cog_ui_element auto_grid = {.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID};

// Adds count boxes of a size under parent, giving the first's index.
static uint32_t add_boxes(tree *t, uint32_t parent, uint32_t count, float width, float height) {
    uint32_t first = t->count;
    for (uint32_t i = 0; i < count; i++) add(t, parent, box(width, height));
    return first;
}

// Go's TestColumnsFillAGridRowByRow and TestRowsFillAGridColumnByColumn.
TEST(layout_fills_a_grid_row_by_row_by_its_columns_and_column_by_column_by_its_rows) {
    tree t = {};
    cog_ui_element grid = auto_grid;
    grid.columns = 2, grid.gap_x = 1, grid.gap_y = 2;
    uint32_t root = add(&t, NONE, grid);
    uint32_t first = add_boxes(&t, root, 5, 10, 10);
    lay_out(&t, root, screen);
    check_rect((cog_rect){11, 0, 10, 10}, t.items[first + 1].box.rect);
    check_rect((cog_rect){0, 12, 10, 10}, t.items[first + 2].box.rect);
    check_rect((cog_rect){0, 24, 10, 10}, t.items[first + 4].box.rect);
    check_rect((cog_rect){0, 0, 21, 34}, t.items[root].box.rect);

    tree u = {};
    grid.columns = 0, grid.rows = 2;
    root = add(&u, NONE, grid);
    first = add_boxes(&u, root, 5, 10, 10);
    lay_out(&u, root, screen);
    check_rect((cog_rect){0, 12, 10, 10}, u.items[first + 1].box.rect);
    check_rect((cog_rect){11, 0, 10, 10}, u.items[first + 2].box.rect);
    check_rect((cog_rect){22, 0, 10, 10}, u.items[first + 4].box.rect);
    check_rect((cog_rect){0, 0, 32, 22}, u.items[root].box.rect);
}

// Go's TestAGridSizesEachColumnAndRowFromTheLargestInIt, v1's TestProcessGridSizesEachTrackFromItsLargestElement.
TEST(layout_sizes_each_column_and_row_of_a_grid_by_the_largest_in_it) {
    tree t = {};
    cog_ui_element grid = auto_grid;
    grid.columns = grid.rows = 2, grid.gap_x = grid.gap_y = 2, grid.align_x = grid.align_y = COG_UI_STRETCH;
    uint32_t root = add(&t, NONE, grid);
    uint32_t a = add_picture(&t, root, 10, 5), b = add_picture(&t, root, 20, 7), c = add_picture(&t, root, 30, 11);
    uint32_t d = add_picture(&t, root, 15, 13);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 52, 22}, t.items[root].box.rect);
    check_rect((cog_rect){0, 0, 30, 7}, t.items[a].box.rect);
    check_rect((cog_rect){32, 0, 20, 7}, t.items[b].box.rect);
    check_rect((cog_rect){0, 9, 30, 13}, t.items[c].box.rect);
    check_rect((cog_rect){32, 9, 20, 13}, t.items[d].box.rect);
}

// Go's TestAWideGridAddsToEachColumnAndRowByWhatItHolds, v1's TestProcessGridExpandsTracksToDefiniteSize: room to
// spare goes to each column and row by what it holds, so the columns of 30 and 20 share 98 and the rows of 7 and 13
// share 58, whole pixels, centring rounded down.
TEST(layout_adds_to_each_column_and_row_of_a_wide_grid_by_what_it_holds) {
    tree t = {};
    cog_ui_element grid = {.layout = COG_UI_GRID, .columns = 2, .rows = 2, .gap_x = 2, .gap_y = 2, .width = 100,
                           .height = 60, .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER};
    uint32_t root = add(&t, NONE, grid);
    uint32_t a = add_picture(&t, root, 10, 5), b = add_picture(&t, root, 20, 7), c = add_picture(&t, root, 30, 11);
    uint32_t d = add_picture(&t, root, 15, 13);
    lay_out(&t, root, (cog_rect){0, 0, 100, 60});
    const extent along_x[] = {{24, 10}, {70, 20}, {14, 30}, {73, 15}};
    const extent along_y[] = {{7, 5}, {6, 7}, {35, 11}, {34, 13}};
    const uint32_t cells[] = {a, b, c, d};
    for (int i = 0; i < 4; i++) {
        check_extents(&t, cells[i], 0, &along_x[i], 1);
        check_extents(&t, cells[i], 1, &along_y[i], 1);
    }
}

// Go's TestMeasureAnswersAGridsColumnsAndRows, v1's TestContainerConstructorsSelectLayout, its grid. Changed: cog has
// no Measure, so it is a root.
TEST(layout_sizes_a_grid_by_its_columns_and_rows) {
    tree t = {};
    cog_ui_element grid = auto_grid;
    grid.columns = 2;
    uint32_t root = add(&t, NONE, grid);
    add(&t, root, box(10, 20));
    add(&t, root, box(30, 5));
    lay_out(&t, root, (cog_rect){0, 0, 100, 100});
    check_rect((cog_rect){0, 0, 40, 20}, t.items[root].box.rect);
}

// Go's TestAGridsColumnsGiveByRoomAboveMinimumAndTakeByWhatTheyHold: three columns that hold 100, 100 and 50, can
// shrink to 20, 60 and 50 and fill their cells; 60 short, the first two give 40 and 20 of the 80 and 40 they have
// above their least.
TEST(layout_takes_from_a_grids_columns_by_their_room_above_their_least_and_adds_by_what_they_hold) {
    const struct {
        float width, expected[3];
    } cases[] = {{200, {60, 80, 50}}, {100, {20, 60, 50}}, {260, {100, 100, 50}}, {510, {200, 200, 100}}};
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        tree t = {};
        uint32_t root = add(&t, NONE,
                            (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_GRID, .columns = 3,
                                             .width = cases[index].width, .gap_x = 5, .align_x = COG_UI_STRETCH});
        uint32_t a = add_shrinkable(&t, root, 100, 10, 20, 0), b = add_shrinkable(&t, root, 100, 10, 60, 0);
        uint32_t c = add_shrinkable(&t, root, 50, 10, 50, 0);
        lay_out(&t, root, screen);
        const float *expected = cases[index].expected;
        check_rect((cog_rect){0, 0, cases[index].width, 10}, t.items[root].box.rect);
        check_rect((cog_rect){0, 0, expected[0], 10}, t.items[a].box.rect);
        check_rect((cog_rect){expected[0] + 5, 0, expected[1], 10}, t.items[b].box.rect);
        check_rect((cog_rect){expected[0] + expected[1] + 10, 0, expected[2], 10}, t.items[c].box.rect);
    }
}

// Go's TestAGridsRowsFollowTheRuleOfItsColumns.
TEST(layout_fits_a_grids_rows_as_its_columns) {
    const struct {
        float height, expected[3];
    } cases[] = {{190, {60, 80, 50}}, {500, {200, 200, 100}}};
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        tree t = {};
        uint32_t root = add(&t, NONE,
                            (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_GRID, .rows = 3,
                                             .height = cases[index].height, .align_y = COG_UI_STRETCH});
        uint32_t a = add_shrinkable(&t, root, 10, 100, 0, 20), b = add_shrinkable(&t, root, 10, 100, 0, 60);
        uint32_t c = add_shrinkable(&t, root, 10, 50, 0, 50);
        lay_out(&t, root, screen);
        const float *expected = cases[index].expected;
        check_rect((cog_rect){0, 0, 10, expected[0]}, t.items[a].box.rect);
        check_rect((cog_rect){0, expected[0], 10, expected[1]}, t.items[b].box.rect);
        check_rect((cog_rect){0, expected[0] + expected[1], 10, expected[2]}, t.items[c].box.rect);
    }
}

// Go's TestAGridsEmptyColumnsSplitItsWidth: columns that hold nothing have no width to add by, so they split the room
// in equal shares, whole pixels.
TEST(layout_splits_a_grids_width_among_empty_columns) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_GRID, .columns = 3, .width = 100,
                                         .align_x = COG_UI_STRETCH});
    for (int i = 0; i < 3; i++) add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 10});
    lay_out(&t, root, screen);
    const extent thirds[] = {{0, 34}, {34, 33}, {67, 33}};
    check_extents(&t, root + 1, 0, thirds, 3);
}

// Go's TestAGridsMinimumIsItsColumnsMinimumsWithTheGaps: 20, 60 and 50 and two gaps of 5.
TEST(layout_gives_a_grid_its_columns_least_with_the_gaps_for_its_least) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .width = 10});
    uint32_t grid = add(&t, root,
                        (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID, .columns = 3, .gap_x = 5,
                                         .align_x = COG_UI_STRETCH});
    add_shrinkable(&t, grid, 100, 10, 20, 0);
    add_shrinkable(&t, grid, 100, 10, 60, 0);
    add_shrinkable(&t, grid, 50, 10, 50, 0);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 140, 10}, t.items[grid].box.rect);
}

// Go's TestAChildsSharesAreOfItsCell and TestAShareOfACellDoesNotCountWhileTheGridIsSized: a cell is not known while
// the grid is sized, so a share counts nothing then; once it is, the share is of the cell. Changed: an exact value is
// added to its share, where Go's share replaced it, so 30 and a quarter of 60 are 45, and 40 and half of 100 are 90.
TEST(layout_takes_a_childs_shares_of_its_cell) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID, .columns = 2});
    add(&t, root, box(100, 40));
    add(&t, root, box(60, 20));
    uint32_t half = add(&t, root, (cog_ui_element){.width_share = 0.5f, .height_share = 0.5f});
    uint32_t quarter = add(&t, root, (cog_ui_element){.width = 30, .width_share = 0.25f, .height = 10});
    uint32_t least_shares = add(&t, root, (cog_ui_element){.min_width_share = 0.5f, .min_height_share = 2});
    uint32_t most_shares =
        add(&t, root, (cog_ui_element){.width = 60, .height = 40, .max_width_share = 0.5f, .max_height_share = 0.25f});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 160, 90}, t.items[root].box.rect);
    check_rect((cog_rect){0, 40, 50, 5}, t.items[half].box.rect);
    check_rect((cog_rect){100, 40, 45, 10}, t.items[quarter].box.rect);
    // The third row is 40 tall, from what its second child is set to.
    check_rect((cog_rect){0, 50, 50, 80}, t.items[least_shares].box.rect);
    check_rect((cog_rect){100, 50, 30, 10}, t.items[most_shares].box.rect);

    tree u = {};
    root = add(&u, NONE,
               (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_GRID, .columns = 2, .width = 200});
    uint32_t shared = add(&u, root, (cog_ui_element){.width = 40, .width_share = 0.5f, .height = 10});
    uint32_t second = add(&u, root, box(40, 10));
    lay_out(&u, root, screen);
    check_rect((cog_rect){0, 0, 90, 10}, u.items[shared].box.rect);
    check_rect((cog_rect){100, 0, 40, 10}, u.items[second].box.rect);
}

// Go's TestAChildPastBothColumnsAndRowsIsNotLaidOut, v1's TestProcessInfersSquareGridAndDropsFixedOverflow, its
// overflow: those past the last cell, and all inside them, are left out with no box, and give the grid nothing; those
// that float take no cell, and lie in the grid's whole box.
TEST(layout_leaves_out_the_children_past_a_grids_columns_and_rows) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID, .columns = 1, .rows = 2});
    add(&t, root, box(10, 10));
    add(&t, root, (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_RIGHT, .width = 10, .height = 10});
    uint32_t second = add(&t, root, box(10, 10));
    uint32_t past = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    uint32_t inside = add(&t, past, box(500, 500));
    uint32_t last = add(&t, root, box(30, 30));
    uint32_t floating =
        add(&t, root, (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_BOTTOM, .width = 5, .height = 5});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 10, 20}, t.items[root].box.rect);
    check_rect((cog_rect){0, 10, 10, 10}, t.items[second].box.rect);
    check_rect((cog_rect){0, 15, 5, 5}, t.items[floating].box.rect);
    CHECK(!t.items[floating].left_out);
    const uint32_t left_out[] = {past, inside, last};
    for (int i = 0; i < 3; i++) {
        CHECK(t.items[left_out[i]].left_out);
        check_rect((cog_rect){0, 0, 0, 0}, t.items[left_out[i]].box.rect);
    }
    CHECK(!t.items[second].left_out);
}

// Go's TestAGridHasTheColumnsAndRowsSetOnItWhateverItHolds: they are there, with their gaps, however few children it
// has.
TEST(layout_gives_a_grid_the_columns_and_rows_set_on_it_whatever_it_holds) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    cog_ui_element grid = auto_grid;
    grid.columns = 2, grid.rows = 3, grid.gap_x = 1, grid.gap_y = 2;
    uint32_t a = add(&t, root, grid);
    add(&t, a, box(10, 10));
    grid.columns = 3, grid.rows = 0, grid.gap_x = 5, grid.gap_y = 7;
    uint32_t b = add(&t, root, grid);
    grid.columns = 0, grid.rows = 3;
    uint32_t c = add(&t, root, grid);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 11, 14}, t.items[a].box.rect);
    check_rect((cog_rect){0, 14, 10, 0}, t.items[b].box.rect);
    check_rect((cog_rect){0, 14, 0, 14}, t.items[c].box.rect);
}

// Go's TestACountOfColumnsOrRowsPastTenThousandPanics, its grid of 10000 by 10000. Changed: a count is a uint16, so
// none is past what cog takes, and a count of 0 is one the grid chooses, where Go's counts below one were one.
TEST(layout_takes_as_many_columns_and_rows_as_a_count_holds) {
    tree t = {};
    cog_ui_element grid = auto_grid;
    grid.columns = grid.rows = UINT16_MAX;
    uint32_t root = add(&t, NONE, grid);
    add_boxes(&t, root, 2, 10, 10);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 20, 10}, t.items[root].box.rect);
}

// Go's TestTheZeroElementTakesACell.
TEST(layout_gives_a_zeroed_element_a_cell) {
    tree t = {};
    cog_ui_element grid = auto_grid;
    grid.columns = 2;
    uint32_t root = add(&t, NONE, grid);
    add(&t, root, box(10, 10));
    add(&t, root, (cog_ui_element){});
    uint32_t b = add(&t, root, box(10, 10)), c = add(&t, root, box(20, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 10, 10, 10}, t.items[b].box.rect);
    check_rect((cog_rect){10, 10, 20, 10}, t.items[c].box.rect);
}

// Go's TestAGridAlignsEachChildAlongXAsAcross and TestAGridAlignsEachChildAlongYAsAcross: a grid has no main axis, so
// both its axes follow the cross-axis column, each child in its cell.
TEST(layout_aligns_each_child_in_its_cell_as_across_a_line) {
    for (uint32_t axis_index = 0; axis_index < 2; axis_index++) {
        for (uint32_t alignment = 0; alignment < ALIGNMENT_COUNT; alignment++) {
            tree t = {};
            cog_ui_element grid = {.layout = COG_UI_GRID};
            if (axis_index == 0) {
                grid.flags = COG_UI_AUTO_HEIGHT, grid.columns = 1, grid.width = 41, grid.align_x = alignments[alignment];
            } else {
                grid.flags = COG_UI_AUTO_WIDTH, grid.rows = 1, grid.height = 41, grid.align_y = alignments[alignment];
            }
            uint32_t root = add(&t, NONE, grid);
            add(&t, root, least(10, 10));
            add(&t, root, (cog_ui_element){.width = 20, .height = 20, .min_width = 10, .min_height = 10});
            cog_ui_element capped = least(10, 10);
            capped.max_width = capped.max_height = 25;
            add(&t, root, capped);
            lay_out(&t, root, screen);
            for (uint32_t i = 0; i < 3; i++) {
                cog_rect rect = t.items[root + 1 + i].box.rect;
                CHECK_EQ_FLOAT(across_line[alignment][i].start, axis_index == 0 ? rect.x : rect.y, 0.001f);
                CHECK_EQ_FLOAT(across_line[alignment][i].length, axis_index == 0 ? rect.w : rect.h, 0.001f);
            }
        }
    }
}

// Go's TestAChildSetsItsOwnPlaceAndSizeInItsCell: the one column is 100 wide, and each row as tall as its child.
// Changed: stretching grows a size set across a line too, so the third child fills its cell.
TEST(layout_lets_a_child_set_its_own_place_and_size_in_its_cell) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_GRID, .columns = 1, .width = 100});
    add(&t, root, box(100, 100));
    uint32_t end = add(&t, root, (cog_ui_element){.width = 10, .height = 10, .align_self_x = COG_UI_END});
    uint32_t stretched = add(&t, root, (cog_ui_element){.width = 10, .height = 10, .stretch_x = 1});
    uint32_t spacer = add(&t, root, (cog_ui_element){.height = 10, .stretch_x = 1});
    uint32_t shrunk = add(&t, root, box(300, 10));
    uint32_t kept = add(&t, root, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH, .width = 300, .height = 10});
    uint32_t placed = add(&t, root,
                          (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 10, .height = 10,
                                           .edges = {.left = 50}, .edges_share = {.top = 0.5f}, .pivot = {0.3f, 0}});
    lay_out(&t, root, screen);
    check_rect((cog_rect){90, 100, 10, 10}, t.items[end].box.rect);
    check_rect((cog_rect){0, 110, 100, 10}, t.items[stretched].box.rect);
    check_rect((cog_rect){0, 120, 100, 10}, t.items[spacer].box.rect);
    check_rect((cog_rect){0, 130, 100, 10}, t.items[shrunk].box.rect);
    check_rect((cog_rect){0, 140, 300, 10}, t.items[kept].box.rect);
    // Edges and pivots do nothing on a grid's child.
    check_rect((cog_rect){0, 150, 10, 10}, t.items[placed].box.rect);
}

// Go's TestAColumnWithNoWidthOfItsOwnGetsNoneWhileAnotherHoldsSome: a spacer holds no width, so all the room goes to
// the column that holds some.
TEST(layout_gives_a_column_with_no_width_none_while_another_holds_some) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_GRID, .columns = 2, .width = 100,
                                         .align_x = COG_UI_END});
    uint32_t spacer = add(&t, root, (cog_ui_element){.stretch_x = 1, .stretch_y = 1});
    uint32_t b = add(&t, root, box(10, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 0, 10}, t.items[spacer].box.rect);
    check_rect((cog_rect){90, 0, 10, 10}, t.items[b].box.rect);
}

// Go's TestAGridHasNoBaseline: in a row aligning on baselines it is centred.
TEST(layout_gives_a_grid_no_baseline) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_BASELINE});
    cog_ui_element grid = auto_grid;
    grid.columns = 1;
    uint32_t a = add(&t, root, grid);
    add_glyphs(&t, a, 20, 15, (cog_ui_element){});
    add_glyphs(&t, root, 40, 30, (cog_ui_element){});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 10, 10, 20}, t.items[a].box.rect);
}

// ---- the shape a grid chooses

// Describes where the n children of the grid at root lie among each other, from their top left corners, numbered
// from 1: each row's from left to right and the rows from the top, so five filled row by row into three columns are
// "1 2 3 / 4 5": Go's describeGrid. Those that float, in no cell, are left out.
static void describe_grid(const tree *t, uint32_t root, char *out, size_t size) {
    uint32_t order[MOST], number[MOST], count = 0;
    for (uint32_t child = root + 1; child < root + t->items[root].length; child += t->items[child].length) {
        if (t->items[child].element->flags & COG_UI_FLOATING) continue;
        number[child] = ++count;
        uint32_t at = count - 1;
        const cog_rect *rect = &t->items[child].box.rect;
        while (at > 0) {
            const cog_rect *before = &t->items[order[at - 1]].box.rect;
            if (before->y < rect->y || (before->y == rect->y && before->x <= rect->x)) break;
            order[at] = order[at - 1];
            at--;
        }
        order[at] = child;
    }
    size_t used = 0;
    out[0] = 0;
    for (uint32_t i = 0; i < count; i++) {
        const char *between = i == 0 ? "" : t->items[order[i]].box.rect.y != t->items[order[i - 1]].box.rect.y ? " / " : " ";
        used += (size_t)snprintf(out + used, size - used, "%s%u", between, number[order[i]]);
    }
}

// Checks that the grid at root lies as expected says, in describe_grid's writing.
static void check_grid(const tree *t, uint32_t root, const char *expected) {
    char described[256];
    describe_grid(t, root, described, sizeof described);
    CHECK_EQ_STR(expected, described);
}

// Go's TestAGridWithNothingSetOnItIsNearSquare, v1's TestProcessInfersSquareGridAndDropsFixedOverflow, its square.
TEST(layout_shapes_a_grid_with_nothing_set_on_it_near_square) {
    tree t = {};
    uint32_t root = add(&t, NONE, auto_grid);
    uint32_t first = add_boxes(&t, root, 5, 10, 10);
    lay_out(&t, root, (cog_rect){0, 0, 100, 100});
    check_rect((cog_rect){0, 0, 30, 20}, t.items[root].box.rect);
    const extent along_x[] = {{0, 10}, {10, 10}, {20, 10}, {0, 10}, {10, 10}};
    const extent along_y[] = {{0, 10}, {0, 10}, {0, 10}, {10, 10}, {10, 10}};
    check_extents(&t, first, 0, along_x, 5);
    check_extents(&t, first, 1, along_y, 5);
}

// Go's TestANearSquareGridHasTheSquareRootOfItsChildrenInColumnsRoundedUp.
TEST(layout_gives_a_near_square_grid_the_square_root_of_its_children_in_columns_rounded_up) {
    const struct {
        uint32_t count;
        const char *expected;
    } cases[] = {{1, "1"}, {2, "1 2"}, {4, "1 2 / 3 4"}, {9, "1 2 3 / 4 5 6 / 7 8 9"}, {10, "1 2 3 4 / 5 6 7 8 / 9 10"}};
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        tree t = {};
        uint32_t root = add(&t, NONE, auto_grid);
        add_boxes(&t, root, cases[index].count, 10, 10);
        lay_out(&t, root, screen);
        check_grid(&t, root, cases[index].expected);
    }
}

// A grid of six boxes of 20 by 10, given set, which says how the grid is set, and how its six should lie.
typedef struct shape_case {
    cog_ui_element set;
    const char *expected;
} shape_case;

// Lays out each case's grid of six boxes of 20 by 10 as a root, its layout set to a grid.
static void check_six_box_shapes(const shape_case *cases, size_t count) {
    for (size_t index = 0; index < count; index++) {
        tree t = {};
        cog_ui_element grid = cases[index].set;
        grid.layout = COG_UI_GRID;
        uint32_t root = add(&t, NONE, grid);
        add_boxes(&t, root, 6, 20, 10);
        lay_out(&t, root, screen);
        check_grid(&t, root, cases[index].expected);
    }
}

// Go's TestAGridChoosesItsShapeByWhatIsSetOnIt: each row of Go's table of shapes, over the same six children. Changed:
// Go's unset sizes are AUTO; the screen's size is set, so a share of it is: 120 of 800 and 30 of 600.
TEST(layout_shapes_a_grid_by_what_is_set_on_it) {
    const shape_case cases[] = {
        {{.flags = COG_UI_AUTO_SIZE}, "1 2 3 / 4 5 6"},
        // As many columns of 20 as fit.
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 70}, "1 2 3 / 4 5 6"},
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 120}, "1 2 3 4 5 6"},
        {{.flags = COG_UI_AUTO_SIZE, .max_width = 50}, "1 2 / 3 4 / 5 6"},
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 120, .max_width = 50}, "1 2 / 3 4 / 5 6"},
        {{.flags = COG_UI_AUTO_SIZE, .max_width = 20, .min_width = 80}, "1 2 3 4 / 5 6"},
        // As many rows of 10 as fit, filled column by column.
        {{.flags = COG_UI_AUTO_WIDTH, .height = 25}, "1 3 5 / 2 4 6"},
        {{.flags = COG_UI_AUTO_WIDTH, .height = 30}, "1 4 / 2 5 / 3 6"},
        {{.flags = COG_UI_AUTO_HEIGHT, .width_share = 0.15f}, "1 2 3 4 5 6"},
        {{.flags = COG_UI_AUTO_WIDTH, .height_share = 0.05f}, "1 4 / 2 5 / 3 6"},
        {{.flags = COG_UI_AUTO_SIZE, .max_width_share = 0.0625f}, "1 2 / 3 4 / 5 6"},
        {{.flags = COG_UI_AUTO_SIZE, .max_height = 25}, "1 2 3 / 4 5 6"},
        // Cells as near 2 to 1, as the children are, as a count of columns gets them: four columns of 30 by two rows
        // of 15.
        {{.width = 120, .height = 30}, "1 2 3 4 / 5 6"},
        {{.flags = COG_UI_AUTO_WIDTH, .max_width = 120, .height = 30}, "1 2 3 4 / 5 6"},
        // A cell of 40 by 15 is nearer 2 to 1 than one of 20 by 30.
        {{.width = 40, .height = 90}, "1 / 2 / 3 / 4 / 5 / 6"},
    };
    check_six_box_shapes(cases, sizeof cases / sizeof cases[0]);
}

// Go's TestAGridCountsItsGapsAndPaddingInWhatFits: what fits is in the content box, with the gaps. Changed: Go's
// padding of top and bottom, then left and right, as cog's insets.
TEST(layout_counts_a_grids_gaps_and_padding_in_what_fits) {
    const shape_case cases[] = {
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 70, .gap_x = 6}, "1 2 / 3 4 / 5 6"},
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 70, .padding = {6, 0, 6, 0}}, "1 2 / 3 4 / 5 6"},
        {{.flags = COG_UI_AUTO_SIZE, .max_width = 70, .padding = {6, 0, 6, 0}}, "1 2 / 3 4 / 5 6"},
        {{.flags = COG_UI_AUTO_WIDTH, .height = 34, .gap_y = 3}, "1 3 5 / 2 4 6"},
        {{.flags = COG_UI_AUTO_WIDTH, .height = 34, .padding = {0, 3, 0, 3}}, "1 3 5 / 2 4 6"},
        // A gap below zero that leaves nothing of a child's width, and one that leaves less than nothing of its height.
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 70, .gap_x = -20}, "1 2 3 4 5 6"},
        {{.flags = COG_UI_AUTO_WIDTH, .height = 34, .gap_y = -15}, "1 / 2 / 3 / 4 / 5 / 6"},
        // Padding in a best fit.
        {{.width = 160, .height = 70, .padding = {20, 20, 20, 20}}, "1 2 3 4 / 5 6"},
    };
    check_six_box_shapes(cases, sizeof cases / sizeof cases[0]);
}

// Go's TestAGridChoosesByItsLargestChild: the widest child's width and the tallest's height, which may be two
// children, and none that floats.
TEST(layout_shapes_a_grid_by_its_largest_child) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_GRID, .width = 90});
    const float widths[] = {10, 40, 10, 10, 10};
    for (int i = 0; i < 5; i++) add(&t, root, box(widths[i], 10));
    lay_out(&t, root, screen);
    check_grid(&t, root, "1 2 / 3 4 / 5");

    tree u = {};
    root = add(&u, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_GRID, .height = 45});
    const float heights[] = {5, 20, 5, 5, 5};
    for (int i = 0; i < 5; i++) add(&u, root, box(10, heights[i]));
    lay_out(&u, root, screen);
    check_grid(&u, root, "1 3 5 / 2 4");

    tree v = {};
    root = add(&v, NONE, (cog_ui_element){.layout = COG_UI_GRID, .width = 120, .height = 30});
    add(&v, root, box(20, 1));
    add(&v, root, box(1, 10));
    add_boxes(&v, root, 4, 1, 1);
    lay_out(&v, root, screen);
    check_grid(&v, root, "1 2 3 4 / 5 6");

    tree w = {};
    root = add(&w, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_GRID, .width = 40});
    add_boxes(&w, root, 4, 10, 10);
    add(&w, root, (cog_ui_element){.flags = COG_UI_FLOATING, .width = 100, .height = 100});
    lay_out(&w, root, screen);
    check_grid(&w, root, "1 2 3 4");
}

// Go's TestAGridOfChildrenWithNoSizeToCountByIsNearSquare: children with no width, or no height, give a length set on
// the grid nothing to count by, as in v1. What has no size is told apart by the gaps between its cells.
TEST(layout_shapes_a_grid_of_children_with_no_size_to_count_by_near_square) {
    const struct {
        cog_ui_element set;
        float width, height;
    } cases[] = {
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 100, .gap_x = 1}, 0, 10},
        {{.flags = COG_UI_AUTO_WIDTH, .height = 100, .gap_y = 1}, 10, 0},
        {{.width = 100, .height = 100, .gap_x = 1}, 0, 10},
    };
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        tree t = {};
        cog_ui_element grid = cases[index].set;
        grid.layout = COG_UI_GRID;
        uint32_t root = add(&t, NONE, grid);
        add_boxes(&t, root, 4, cases[index].width, cases[index].height);
        lay_out(&t, root, screen);
        check_grid(&t, root, "1 2 / 3 4");
    }
}

// Go's TestAGridChoosesNoColumnOrRowThatNoChildReaches: a set grid has the columns set on it even where no child
// reaches them, and one that chooses has none to spare, which would take room for its gaps. Two rows of 10 with their
// gap, in 500: the room to spare is theirs.
TEST(layout_shapes_a_grid_with_no_column_or_row_no_child_reaches) {
    tree t = {};
    uint32_t root =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID, .max_width = 500, .gap_x = 10});
    uint32_t first = add_boxes(&t, root, 2, 20, 10);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 50, 10}, t.items[root].box.rect);
    check_rect((cog_rect){30, 0, 20, 10}, t.items[first + 1].box.rect);

    tree u = {};
    root = add(&u, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_GRID, .height = 500, .gap_y = 10});
    first = add_boxes(&u, root, 2, 20, 10);
    lay_out(&u, root, screen);
    check_rect((cog_rect){0, 255, 20, 10}, u.items[first + 1].box.rect);
}

// Go's TestAGridChoosingByAHeightCountsWhatEachChildHolds: a grid with a height set goes by the height each child has
// with nothing in it wrapped: every child here is 22 tall, two rows of which fit in 45. Changed: Go's text with nothing
// wrapped yet comes with text's tests.
TEST(layout_shapes_a_grid_by_a_height_from_what_each_child_holds) {
    for (int kind = 0; kind < 10; kind++) {
        tree t = {};
        uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_GRID, .height = 45});
        for (int cell = 0; cell < 4; cell++) {
            uint32_t child;
            switch (kind) {
            case 0: // children one under another, and their gap
                child = add(&t, root,
                            (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = 10,
                                             .gap_y = 2});
                add(&t, child, (cog_ui_element){.height = 10});
                add(&t, child, (cog_ui_element){.height = 10});
                break;
            case 1: // the tallest of a horizontal's
                child = add(&t, root,
                            (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .width = 10});
                add(&t, child, (cog_ui_element){.height = 5});
                add(&t, child, (cog_ui_element){.height = 22});
                break;
            case 2: // an overlay's child and its edge
                child = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 10});
                add(&t, child, (cog_ui_element){.flags = COG_UI_TOP, .height = 10, .edges = {.top = 12}});
                break;
            case 3: // padding
                add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 10, .padding = {0, 11, 0, 11}});
                break;
            case 4: // the rows of a grid inside
                child = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID, .gap_y = 2});
                add_boxes(&t, child, 4, 5, 10);
                break;
            case 5: // a sprite
                add_picture(&t, root, 10, 22);
                break;
            case 6: // a maximum height
                add_visual(&t, root, 10, 90, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .max_height = 22});
                break;
            case 7: // a ratio of the width
                add_image(&t, root, 40, 88, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 10});
                break;
            case 8: // a wrapping horizontal as one line: two lines of 22 at its width, and one with nothing wrapped
                child = add(&t, root,
                            (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, .layout = COG_UI_HORIZONTAL,
                                             .width = 10});
                add(&t, child, box(8, 22));
                add(&t, child, box(8, 22));
                break;
            default: // no share of a cell, which is not known while the grid is sized
                add(&t, root, (cog_ui_element){.width = 10, .height = 22, .height_share = 0.1f});
                break;
            }
        }
        lay_out(&t, root, screen);
        check_grid(&t, root, "1 3 / 2 4");
    }
}

// Go's TestAGridPicksItsShapeAgainAtADifferentWidth: a grid its parent gives another width than the one it asked for
// chooses again for the width it got: as many columns as fit, or, with a height set, the best fit. Changed: Go's
// share of a gap is not cog's.
TEST(layout_shapes_a_grid_again_at_a_different_width) {
    const cog_ui_element six = {.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID};
    const struct {
        cog_ui_element parent, grid;
        const char *expected;
    } cases[] = {
        // Narrower and wider than near square, stretched across a vertical.
        {{.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = 50, .align_x = COG_UI_STRETCH}, six,
         "1 2 / 3 4 / 5 6"},
        {{.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = 130, .align_x = COG_UI_STRETCH}, six,
         "1 2 3 4 5 6"},
        // Shrunk and not stretched.
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 50}, six, "1 2 / 3 4 / 5 6"},
        // Narrowed by a wrapping horizontal's line.
        {{.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, .layout = COG_UI_HORIZONTAL, .width = 50}, six, "1 2 / 3 4 / 5 6"},
        // Narrower than the width set on it.
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 50},
         {.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_GRID, .width = 120},
         "1 2 / 3 4 / 5 6"},
        // It first took three rows of its set height, filled column by column.
        {{.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = 120, .align_x = COG_UI_STRETCH},
         {.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_GRID, .height = 30},
         "1 2 3 4 / 5 6"},
        // By its content box.
        {{.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = 100, .align_x = COG_UI_STRETCH},
         {.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID, .padding = {10, 0, 10, 0}},
         "1 2 3 4 / 5 6"},
    };
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        tree t = {};
        uint32_t root = add(&t, NONE, cases[index].parent);
        uint32_t grid = add(&t, root, cases[index].grid);
        add_boxes(&t, grid, 6, 20, 10);
        lay_out(&t, root, screen);
        check_grid(&t, grid, cases[index].expected);
    }

    // Stretched as a root.
    tree t = {};
    cog_ui_element stretched = six;
    stretched.stretch_x = 1;
    uint32_t root = add(&t, NONE, stretched);
    add_boxes(&t, root, 6, 20, 10);
    lay_out(&t, root, screen);
    check_grid(&t, root, "1 2 3 4 5 6");

    // A share of a width its siblings give.
    tree u = {};
    root = add(&u, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    cog_ui_element shared = six;
    shared.width_share = 1;
    uint32_t grid = add(&u, root, shared);
    add_boxes(&u, grid, 6, 20, 10);
    add(&u, root, (cog_ui_element){.width = 120});
    lay_out(&u, root, screen);
    check_grid(&u, grid, "1 2 3 4 5 6");
}

// Go's TestAGridKeepsItsShapeAtTheWidthItAskedFor and TestAGridAHairWiderThanItAskedForKeepsItsShape: the width it
// asked for is no different one, though choosing for it anew would give another shape, nor is one a hair wider that
// summing a row leaves, which it is rounding nothing, as Go's.
TEST(layout_keeps_a_grids_shape_at_the_width_it_asked_for) {
    const cog_ui_element grid = {.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_GRID, .height = 30};
    const cog_ui_element parents[] = {
        {.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL, .align_x = COG_UI_STRETCH},
        {.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL},
    };
    for (size_t index = 0; index < sizeof parents / sizeof parents[0]; index++) {
        tree t = {};
        uint32_t root = add(&t, NONE, parents[index]);
        uint32_t six = add(&t, root, grid);
        add_boxes(&t, six, 6, 20, 10);
        lay_out(&t, root, screen);
        check_grid(&t, six, "1 4 / 2 5 / 3 6");
    }
    for (int step = 0; step < 50; step++) {
        tree t = {};
        uint32_t root = add(&t, NONE, parents[1]);
        cog_ui_element stretching = grid;
        stretching.stretch_x = 1;
        uint32_t six = add(&t, root, stretching);
        add_boxes(&t, six, 6, 20, 10);
        add(&t, root, (cog_ui_element){.width = 100 + (float)step * 0.1f});
        lay_out_at(&t, root, screen, 0);
        check_grid(&t, six, "1 4 / 2 5 / 3 6");
    }
}

// Go's TestAGridCountsWhatFitsByPixels and TestWhatIsAHairTooLongForAGridStillFits: a grid a unit too small for
// another column or row does not have it, however large those are, and what arithmetic leaves past the room, up to a
// hundredth of a unit, still fits, rounding nothing as Go's did there.
TEST(layout_shapes_a_grid_by_what_fits_with_a_hairs_tolerance) {
    const struct {
        cog_ui_element set;
        float length;
        uint32_t count;
        float pixels;
        const char *expected;
    } cases[] = {
        {{.flags = COG_UI_KEEP_WIDTH | COG_UI_KEEP_HEIGHT | COG_UI_AUTO_HEIGHT, .width = 1999}, 1000, 2, 1, "1 / 2"},
        {{.flags = COG_UI_KEEP_WIDTH | COG_UI_KEEP_HEIGHT | COG_UI_AUTO_HEIGHT, .width = 2000}, 1000, 2, 1, "1 2"},
        {{.flags = COG_UI_KEEP_WIDTH | COG_UI_KEEP_HEIGHT | COG_UI_AUTO_WIDTH, .height = 1999}, 1000, 2, 1, "1 2"},
        {{.flags = COG_UI_KEEP_WIDTH | COG_UI_KEEP_HEIGHT | COG_UI_AUTO_WIDTH, .height = 2000}, 1000, 2, 1, "1 / 2"},
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 100}, 33.335f, 6, 0, "1 2 3 / 4 5 6"},
        {{.flags = COG_UI_AUTO_WIDTH, .height = 100}, 33.335f, 6, 0, "1 4 / 2 5 / 3 6"},
    };
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        tree t = {};
        cog_ui_element grid = cases[index].set;
        grid.layout = COG_UI_GRID;
        uint32_t root = add(&t, NONE, grid);
        for (uint32_t i = 0; i < cases[index].count; i++)
            add(&t, root,
                (cog_ui_element){.flags = COG_UI_KEEP_WIDTH | COG_UI_KEEP_HEIGHT, .width = cases[index].length,
                                 .height = cases[index].length});
        lay_out_at(&t, root, screen, cases[index].pixels);
        check_grid(&t, root, cases[index].expected);
    }
}

// Go's TestTheMinimumWidthOfAGridChoosingItsShapeIsItsWidestChilds: a grid that chooses its shape can be left with one
// column, so its least width is its widest child's, and not the sum of its columns'.
TEST(layout_gives_a_grid_choosing_its_shape_its_widest_childs_least_width) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .width = 10});
    uint32_t grid = add(&t, root,
                        (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID, .gap_x = 5,
                                         .padding = {2, 0, 2, 0}});
    add_shrinkable(&t, grid, 100, 10, 20, 0);
    add_shrinkable(&t, grid, 100, 10, 60, 0);
    add_shrinkable(&t, grid, 50, 10, 50, 0);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 0, 64, 30}, t.items[grid].box.rect);
}

// Go's TestALineNarrowsAGridIntoFewerColumns: with either set it has the columns it has, and sticks out.
TEST(layout_narrows_a_grid_in_a_line_into_fewer_columns) {
    const uint16_t rows[] = {0, 2};
    const char *expected[] = {"1 2 / 3 4 / 5 6", "1 3 5 / 2 4 6"};
    for (int index = 0; index < 2; index++) {
        tree t = {};
        uint32_t root =
            add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .width = 50});
        uint32_t grid =
            add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID, .rows = rows[index]});
        for (int i = 0; i < 6; i++)
            add(&t, grid, (cog_ui_element){.width = 20, .height = 10, .min_width = 20, .min_height = 10});
        lay_out(&t, root, screen);
        check_grid(&t, grid, expected[index]);
    }
}


// ---- floating

// Go's TestAFloatingElementNeverResizesItsAnchor: the floating element is its anchor's child, where WithFloating hung
// it.
TEST(layout_never_resizes_an_anchor_for_what_floats_on_it) {
    tree t = {};
    uint32_t column = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    uint32_t anchor = add(&t, column, box(30, 20));
    uint32_t floating = add(&t, anchor, (cog_ui_element){.flags = COG_UI_FLOATING, .width = 200, .height = 80});
    uint32_t below = add(&t, column, box(10, 10));
    lay_out(&t, column, screen);
    check_rect((cog_rect){0, 0, 30, 30}, t.items[column].box.rect);
    check_rect((cog_rect){0, 0, 30, 20}, t.items[anchor].box.rect);
    check_rect((cog_rect){0, 0, 200, 80}, t.items[floating].box.rect);
    check_rect((cog_rect){0, 20, 10, 10}, t.items[below].box.rect);
}

// Go's TestAFloatingElementLeavesItsAnchorAsItWasAndIsNotClipped, but for the clip, which is #1771's. Changed: the
// anchor is AUTO along Y, which stretch alignment reaches.
TEST(layout_leaves_an_anchor_as_it_was_under_what_floats_below_it) {
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.layout = COG_UI_HORIZONTAL, .width = 100, .height = 50, .align_y = COG_UI_STRETCH});
    uint32_t anchor = add(&t, row, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 30});
    uint32_t floating = add(&t, anchor,
                            (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_TOP, .width = 60, .height = 40,
                                             .edges_share.top = 1});
    lay_out(&t, row, (cog_rect){0, 0, 200, 200});
    check_rect((cog_rect){0, 0, 30, 50}, t.items[anchor].box.rect);
    check_rect((cog_rect){0, 50, 60, 40}, t.items[floating].box.rect);
}

// Go's TestAFloatingElementOfARowStaysOutOfTheRow: the anchor need not be a leaf.
TEST(layout_keeps_what_floats_on_a_row_out_of_the_row) {
    tree t = {};
    uint32_t row = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .gap_x = 4});
    uint32_t first = add(&t, row, box(20, 10));
    uint32_t second = add(&t, row, box(20, 10));
    uint32_t floating = add(&t, row,
                            (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_TOP, .width = 60, .height = 40,
                                             .edges_share.top = 1});
    lay_out(&t, row, screen);
    check_rect((cog_rect){0, 0, 44, 10}, t.items[row].box.rect);
    check_rect((cog_rect){0, 0, 20, 10}, t.items[first].box.rect);
    check_rect((cog_rect){24, 0, 20, 10}, t.items[second].box.rect);
    check_rect((cog_rect){0, 10, 60, 40}, t.items[floating].box.rect);
}

// Go's TestWithFloatingKeepsItsAnchorsAspectRatioInARow. Changed: the images are AUTO along X and stretched along Y by
// their weight, since a ratio is kept where one side alone is AUTO; the picture is AUTO.
TEST(layout_keeps_an_anchors_ratio_in_a_row_with_something_floating_on_it) {
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.layout = COG_UI_HORIZONTAL, .width = 500, .height = 40, .align_y = COG_UI_STRETCH});
    const cog_ui_element stretched = {.flags = COG_UI_AUTO_WIDTH, .stretch_y = 1};
    uint32_t first = add_image(&t, row, 512, 512, stretched);
    uint32_t anchor = add_image(&t, row, 512, 512, stretched);
    uint32_t floating = add_visual(&t, anchor, 300, 100,
                                    (cog_ui_element){.flags = COG_UI_AUTO_SIZE | COG_UI_FLOATING | COG_UI_TOP,
                                                     .edges_share.top = 1});
    lay_out(&t, row, (cog_rect){0, 0, 600, 600});
    check_rect((cog_rect){0, 0, 40, 40}, t.items[first].box.rect);
    check_rect((cog_rect){40, 0, 40, 40}, t.items[anchor].box.rect);
    check_rect((cog_rect){40, 40, 300, 100}, t.items[floating].box.rect);
}

// Go's TestFillCoversTheContentBoxAndTheWholeParentWhenItIgnoresLayout and
// TestFillingLayersOfAButtonCoverItWhateverTheirPadding: what floats is placed in its parent's whole box.
TEST(layout_covers_the_parents_whole_box_by_a_floating_fill) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 100, .height = 40, .padding = {10, 5, 10, 5}});
    uint32_t inside = add(&t, root, (cog_ui_element){.flags = COG_UI_FILL});
    uint32_t whole = add(&t, root, (cog_ui_element){.flags = COG_UI_FILL | COG_UI_FLOATING});
    uint32_t button = add(&t, NONE, (cog_ui_element){.layout = COG_UI_VERTICAL, .width = 100, .height = 40});
    uint32_t background = add(&t, button, (cog_ui_element){.flags = COG_UI_FILL | COG_UI_FLOATING});
    uint32_t label = add(&t, button,
                         (cog_ui_element){.flags = COG_UI_FILL | COG_UI_FLOATING, .padding = {16, 8, 16, 8}});
    uint32_t text = add(&t, label, (cog_ui_element){.flags = COG_UI_FILL});
    lay_out(&t, root, screen);
    lay_out(&t, button, screen);
    check_rect((cog_rect){10, 5, 80, 30}, t.items[inside].box.rect);
    check_rect((cog_rect){0, 0, 100, 40}, t.items[whole].box.rect);
    check_rect((cog_rect){0, 0, 100, 40}, t.items[background].box.rect);
    check_rect((cog_rect){0, 0, 100, 40}, t.items[label].box.rect);
    check_rect((cog_rect){16, 8, 68, 24}, t.items[text].box.rect);
}

// Go's TestAnElementThatIgnoresLayoutTakesNoPlaceAmongItsSiblings in an overlay, a horizontal and a vertical.
TEST(layout_places_what_floats_by_its_edge_and_gives_it_no_place) {
    const struct {
        uint8_t layout;
        cog_rect second, parent;
    } cases[] = {
        {COG_UI_HORIZONTAL, {15, 0, 10, 10}, {0, 0, 25, 10}},
        {COG_UI_VERTICAL, {0, 15, 10, 10}, {0, 0, 10, 25}},
        {COG_UI_OVERLAY, {0, 0, 10, 10}, {0, 0, 10, 10}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t parent = add(&t, NONE,
                              (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = cases[i].layout, .gap_x = 5,
                                               .gap_y = 5});
        add(&t, parent, box(10, 10));
        uint32_t floating = add(&t, parent,
                                (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_LEFT, .width = 30, .height = 30,
                                                 .edges.left = 7});
        uint32_t second = add(&t, parent, box(10, 10));
        lay_out(&t, parent, screen);
        check_rect(cases[i].parent, t.items[parent].box.rect);
        check_rect((cog_rect){7, 0, 30, 30}, t.items[floating].box.rect);
        check_rect(cases[i].second, t.items[second].box.rect);
    }
}

// Go's TestALineSharesNeitherRoomNorShortfallWithWhatIgnoresLayout, in a row 100 wide but the third case's 60.
TEST(layout_shares_neither_room_nor_shortfall_with_what_floats) {
    const cog_ui_element row = {.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .width = 100};
    const cog_ui_element stretched = {.width = 10, .height = 10, .stretch_x = 1};
    tree t = {};
    uint32_t weights = add(&t, NONE, row);
    uint32_t taking = add(&t, weights, stretched);
    uint32_t weighed = add(&t, weights, (cog_ui_element){.flags = COG_UI_FLOATING, .width = 10, .height = 10,
                                                         .stretch_x = 1});
    uint32_t shortfall = add(&t, NONE, row);
    uint32_t first = add(&t, shortfall, box(80, 10));
    uint32_t giving = add(&t, shortfall, (cog_ui_element){.flags = COG_UI_FLOATING, .width = 80, .height = 10});
    uint32_t last = add(&t, shortfall, box(20, 10));
    cog_ui_element narrow = row;
    narrow.width = 60;
    uint32_t least_row = add(&t, NONE, narrow);
    uint32_t holder = add(&t, least_row, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    add(&t, holder, (cog_ui_element){.flags = COG_UI_FLOATING, .min_width = 50});
    uint32_t wide = add(&t, least_row, box(100, 10));
    cog_ui_element aligned = row;
    aligned.align_x = COG_UI_STRETCH;
    uint32_t stretching = add(&t, NONE, aligned);
    uint32_t filled = add(&t, stretching, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t left_out = add(&t, stretching, (cog_ui_element){.flags = COG_UI_AUTO_SIZE | COG_UI_FLOATING});
    lay_out(&t, weights, screen);
    lay_out(&t, shortfall, screen);
    lay_out(&t, least_row, screen);
    lay_out(&t, stretching, screen);
    CHECK_EQ_FLOAT(100, t.items[taking].box.rect.w, 0);
    CHECK_EQ_FLOAT(10, t.items[weighed].box.rect.w, 0);
    CHECK_EQ_FLOAT(80, t.items[first].box.rect.w, 0);
    CHECK_EQ_FLOAT(80, t.items[giving].box.rect.w, 0);
    CHECK_EQ_FLOAT(20, t.items[last].box.rect.w, 0);
    CHECK_EQ_FLOAT(0, t.items[holder].box.rect.w, 0);
    CHECK_EQ_FLOAT(60, t.items[wide].box.rect.w, 0);
    CHECK_EQ_FLOAT(100, t.items[filled].box.rect.w, 0);
    CHECK_EQ_FLOAT(0, t.items[left_out].box.rect.w, 0);
}

// Go's TestAnElementThatIgnoresLayoutIsNeitherStretchedNorShrunk, in each layout. Content of 20 by 10 is a minimum; a
// spacer is stretched both ways.
TEST(layout_neither_stretches_nor_shrinks_what_floats) {
    const uint8_t layouts[] = {COG_UI_OVERLAY, COG_UI_HORIZONTAL, COG_UI_VERTICAL, COG_UI_GRID};
    for (size_t i = 0; i < sizeof layouts; i++) {
        tree t = {};
        uint32_t parent = add(&t, NONE,
                              (cog_ui_element){.layout = layouts[i], .width = 100, .height = 50,
                                               .align_x = COG_UI_STRETCH, .align_y = COG_UI_STRETCH});
        uint32_t large = add(&t, parent, (cog_ui_element){.flags = COG_UI_FLOATING, .width = 300, .height = 80});
        cog_ui_element content = least(20, 10);
        content.flags |= COG_UI_FLOATING;
        content.stretch_x = content.stretch_y = 1;
        uint32_t sized = add(&t, parent, content);
        uint32_t spacer = add(&t, parent, (cog_ui_element){.flags = COG_UI_FLOATING, .stretch_x = 1, .stretch_y = 1});
        lay_out(&t, parent, screen);
        check_rect((cog_rect){0, 0, 300, 80}, t.items[large].box.rect);
        check_rect((cog_rect){0, 0, 20, 10}, t.items[sized].box.rect);
        check_rect((cog_rect){0, 0, 0, 0}, t.items[spacer].box.rect);
    }
}

// Go's TestAnElementThatIgnoresLayoutIsPlacedInItsParentsWholeBox, v1's
// TestIgnoreLayoutChildResolvesAgainstPaddedParentRect, in each layout: at its edges in the box its padding is inside.
TEST(layout_places_what_floats_in_its_parents_whole_box) {
    const uint8_t layouts[] = {COG_UI_OVERLAY, COG_UI_HORIZONTAL, COG_UI_VERTICAL, COG_UI_GRID};
    for (size_t i = 0; i < sizeof layouts; i++) {
        tree t = {};
        uint32_t parent = add(&t, NONE,
                              (cog_ui_element){.flags = COG_UI_AUTO_SIZE | COG_UI_LEFT | COG_UI_TOP,
                                               .layout = layouts[i], .padding = {8, 8, 8, 8}});
        add(&t, parent, box(40, 20));
        uint32_t top_left = add(&t, parent,
                                (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_LEFT | COG_UI_TOP, .width = 10,
                                                 .height = 10});
        uint32_t bottom_right = add(&t, parent,
                                    (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_RIGHT | COG_UI_BOTTOM,
                                                     .width = 10, .height = 10});
        lay_out(&t, parent, screen);
        check_rect((cog_rect){0, 0, 10, 10}, t.items[top_left].box.rect);
        check_rect((cog_rect){46, 26, 10, 10}, t.items[bottom_right].box.rect);
    }
}

// Go's TestARootThatIgnoresLayoutIsNeitherStretchedNorShrunkIntoTheScreen.
TEST(layout_neither_stretches_nor_shrinks_a_floating_root_into_its_area) {
    tree t = {};
    uint32_t large = add(&t, NONE, (cog_ui_element){.flags = COG_UI_FLOATING, .width = 900, .height = 700});
    uint32_t spacer = add(&t, NONE, (cog_ui_element){.flags = COG_UI_FLOATING, .stretch_x = 1, .stretch_y = 1});
    uint32_t fill = add(&t, NONE, (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_FILL});
    lay_out(&t, large, screen);
    lay_out(&t, spacer, screen);
    lay_out(&t, fill, screen);
    check_rect((cog_rect){0, 0, 900, 700}, t.items[large].box.rect);
    check_rect((cog_rect){0, 0, 0, 0}, t.items[spacer].box.rect);
    check_rect(screen, t.items[fill].box.rect);
}

// Go's TestWhatIgnoresLayoutSitsOnNoBaselineAndGivesNone: what floats does not grow the row, is centred across it, and
// gives neither it nor a column a baseline as a first child.
TEST(layout_sits_what_floats_on_no_baseline_and_takes_none_from_it) {
    tree t = {};
    const cog_ui_element row = {.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_BASELINE};
    uint32_t first_row = add(&t, NONE, row);
    uint32_t low = add_glyphs(&t, first_row, 20, 5, (cog_ui_element){});
    uint32_t floating = add_glyphs(&t, first_row, 40, 30, (cog_ui_element){.flags = COG_UI_FLOATING});
    uint32_t high = add_glyphs(&t, first_row, 20, 15, (cog_ui_element){});
    uint32_t second_row = add(&t, NONE, row);
    uint32_t inner_row = add(&t, second_row, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    add_glyphs(&t, inner_row, 20, 18, (cog_ui_element){.flags = COG_UI_FLOATING});
    uint32_t in_row = add_glyphs(&t, inner_row, 20, 5, (cog_ui_element){});
    uint32_t column = add(&t, second_row, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    add_glyphs(&t, column, 20, 18, (cog_ui_element){.flags = COG_UI_FLOATING});
    uint32_t in_column = add_glyphs(&t, column, 20, 7, (cog_ui_element){});
    uint32_t last = add_glyphs(&t, second_row, 20, 10, (cog_ui_element){});
    lay_out(&t, first_row, screen);
    lay_out(&t, second_row, screen);
    check_rect((cog_rect){0, 0, 20, 30}, t.items[first_row].box.rect);
    check_rect((cog_rect){0, 10, 10, 20}, t.items[low].box.rect);
    check_rect((cog_rect){0, -5, 10, 40}, t.items[floating].box.rect);
    check_rect((cog_rect){10, 0, 10, 20}, t.items[high].box.rect);
    // The row and the column sit on their second children's baselines, at 5 and 7, and the last on its own at 10.
    CHECK_EQ_FLOAT(5, t.items[in_row].box.rect.y, 0);
    CHECK_EQ_FLOAT(3, t.items[in_column].box.rect.y, 0);
    CHECK_EQ_FLOAT(0, t.items[last].box.rect.y, 0);
}

// ---- staying on screen

// v1's small screen, which Go's tests of StayOnScreen lay out on.
static const cog_rect small_screen = {0, 0, 100, 50};

// Go's TestStayOnScreenSlidesAnElementBackInside and TestAnElementLargerThanTheScreenStaysAtItsStart.
TEST(layout_slides_what_stays_on_screen_back_inside_its_area) {
    const struct {
        float left, top;
        cog_rect expected;
    } cases[] = {
        {-30, 0, {0, 0, 40, 20}},  // past the left edge
        {90, 0, {60, 0, 40, 20}},  // past the right edge
        {0, -5, {0, 0, 40, 20}},   // past the top edge
        {0, 95, {0, 30, 40, 20}},  // past the bottom edge
        {10, 10, {10, 10, 40, 20}}, // already inside
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t root = add(&t, NONE,
                            (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_STAY_ON_SCREEN, .width = 40,
                                             .height = 20, .edges = {.left = cases[i].left, .top = cases[i].top}});
        lay_out(&t, root, small_screen);
        check_rect(cases[i].expected, t.items[root].box.rect);
    }
    tree t = {};
    uint32_t larger = add(&t, NONE,
                          (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_STAY_ON_SCREEN, .width = 160,
                                           .height = 80, .edges = {.left = 30, .top = 10}});
    lay_out(&t, larger, small_screen);
    check_rect((cog_rect){0, 0, 160, 80}, t.items[larger].box.rect);
}

// Go's TestWhatIsInsideMovesWithAnElementThatStaysOnScreen.
TEST(layout_moves_what_is_inside_with_what_stays_on_screen) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_STAY_ON_SCREEN, .width = 40, .height = 20,
                                         .edges.left = -30});
    uint32_t child = add(&t, root,
                         (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 10, .height = 10,
                                          .edges = {.left = 5, .top = 5}});
    lay_out(&t, root, small_screen);
    check_rect((cog_rect){0, 0, 40, 20}, t.items[root].box.rect);
    check_rect((cog_rect){5, 5, 10, 10}, t.items[child].box.rect);
}

// Go's TestStayOnScreenTakesAnElementOutOfLayout: a column neither grows for it nor gives it a place under its sibling.
TEST(layout_takes_what_stays_on_screen_out_of_its_parents_line) {
    tree t = {};
    uint32_t column = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    uint32_t first = add(&t, column, box(20, 10));
    uint32_t staying = add(&t, column,
                           (cog_ui_element){.flags = COG_UI_TOP | COG_UI_STAY_ON_SCREEN, .width = 20, .height = 10,
                                            .edges.top = -40});
    lay_out(&t, column, small_screen);
    check_rect((cog_rect){0, 0, 20, 10}, t.items[column].box.rect);
    check_rect((cog_rect){0, 0, 20, 10}, t.items[first].box.rect);
    check_rect((cog_rect){0, 0, 20, 10}, t.items[staying].box.rect);
}

// Go's TestAnElementStaysOnTheScreenAndNotInItsParent: it is the root's area an element stays in, wherever that starts.
TEST(layout_keeps_what_stays_on_screen_in_its_roots_area_and_not_its_parent) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 20, .height = 20,
                                         .edges = {.left = 10, .top = 5}});
    uint32_t left = add(&t, root,
                        (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_STAY_ON_SCREEN, .width = 40, .height = 10,
                                         .edges.left = -15});
    uint32_t far = add(&t, root,
                       (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_STAY_ON_SCREEN, .width = 40,
                                        .height = 10, .edges = {.left = 500, .top = 500}});
    lay_out(&t, root, (cog_rect){100, 200, 100, 50});
    check_rect((cog_rect){100, 205, 40, 10}, t.items[left].box.rect);
    check_rect((cog_rect){160, 240, 40, 10}, t.items[far].box.rect);
}

// Go's TestATooltipCentredOffTheScreenIsSlidBackOntoIt: a popup centred under its anchor, wider than it, near either
// side of the root's area slides back inside it.
TEST(layout_slides_a_popup_centred_off_its_area_back_onto_it) {
    const struct {
        cog_insets edges;
        cog_rect expected;
    } cases[] = {
        {{0, 0, 0, 0}, {0, 10, 60, 10}},
        {{40, 0, 0, 0}, {20, 10, 60, 10}},
        {{80, 40, 0, 0}, {40, 40, 60, 10}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t anchor = add(&t, NONE,
                              (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 20, .height = 10,
                                               .edges = cases[i].edges});
        uint32_t popup = add(&t, anchor,
                             (cog_ui_element){.flags = COG_UI_TOP | COG_UI_STAY_ON_SCREEN, .width = 60, .height = 10,
                                              .edges_share.top = 1, .align_self_x = COG_UI_CENTER});
        lay_out(&t, anchor, small_screen);
        check_rect(cases[i].expected, t.items[popup].box.rect);
    }
}

// ---- free roots

// Lays out the free root at root, expecting no mistake logged.
static void lay_out_free(tree *t, uint32_t root) {
    bool logged = false;
    ui_layout(&t->items[root], (cog_rect){}, 0, &logged);
}

// A free root lies at its own size from the origin, where its edges and shares do nothing, and nothing is rounded.
TEST(layout_lays_a_free_root_out_at_its_own_size_rounding_nothing) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_RIGHT | COG_UI_BOTTOM, .width = 100.25f, .height = 40,
                                         .width_share = 0.5f, .min_height_share = 1, .edges = {.right = 10, .bottom = 5},
                                         .padding.left = 0.5f});
    uint32_t child = add(&t, root,
                         (cog_ui_element){.width_share = 0.5f, .height = 10, .align_self_x = COG_UI_CENTER});
    uint32_t automatic = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    add(&t, automatic, box(30.5f, 10));
    add(&t, automatic, box(20, 12));
    lay_out_free(&t, root);
    lay_out_free(&t, automatic);
    check_rect((cog_rect){0, 0, 100.25f, 40}, t.items[root].box.rect);
    check_rect((cog_rect){0.5f, 0, 99.75f, 40}, t.items[root].box.content);
    check_rect((cog_rect){0.5f + 99.75f / 4, 0, 99.75f / 2, 10}, t.items[child].box.rect);
    check_rect((cog_rect){0, 0, 50.5f, 12}, t.items[automatic].box.rect);
}

// What stays on screen in a free root stays inside the root's own box.
TEST(layout_keeps_what_stays_on_screen_in_a_free_roots_own_box) {
    tree t = {};
    uint32_t root = add(&t, NONE, box(100, 50));
    uint32_t popup = add(&t, root,
                         (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_STAY_ON_SCREEN, .width = 40,
                                          .height = 20, .edges = {.left = 90, .top = -10}});
    lay_out_free(&t, root);
    check_rect((cog_rect){60, 0, 40, 20}, t.items[popup].box.rect);
}

// ---- whole pixels

// Checks rect against expected to a millionth of a unit, which dividing by the pixels to a unit can leave.
static void check_rect_near(cog_rect expected, cog_rect actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 1e-4f);
    CHECK_EQ_FLOAT(expected.y, actual.y, 1e-4f);
    CHECK_EQ_FLOAT(expected.w, actual.w, 1e-4f);
    CHECK_EQ_FLOAT(expected.h, actual.h, 1e-4f);
}

// Go's TestWhatTheAuthorSetsIsRoundedUpToWholePixels: at 150% a length of 7 is 10.5 pixels, so 11, for a size, a
// limit, padding, a gap and an edge alike. Changed: the pivot is a share, a tenth of 30 pixels.
TEST(layout_rounds_what_the_game_sets_up_to_whole_pixels) {
    const float seven = 11 / 1.5f;
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL,
                                        .padding = {7, 7, 7, 7}, .gap_x = 7});
    uint32_t sized = add(&t, row, box(7, 7));
    uint32_t least_set = add(&t, row, least(7, 7));
    uint32_t capped = add(&t, row, (cog_ui_element){.width = 100, .max_width = 7, .height = 7});
    uint32_t overlay = add(&t, NONE,
                           (cog_ui_element){.flags = COG_UI_TOP, .width = 100, .height = 100, .edges.top = 100});
    uint32_t placed = add(&t, overlay,
                          (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 20, .height = 20,
                                           .edges = {.left = 7, .top = 7}, .pivot.x = 0.1f});
    lay_out_at(&t, row, screen, 1.5f);
    lay_out_at(&t, overlay, screen, 1.5f);
    check_rect_near((cog_rect){seven, seven, seven, seven}, t.items[sized].box.rect);
    check_rect_near((cog_rect){33 / 1.5f, seven, seven, seven}, t.items[least_set].box.rect);
    check_rect_near((cog_rect){55 / 1.5f, seven, seven, seven}, t.items[capped].box.rect);
    check_rect_near((cog_rect){0, 0, 77 / 1.5f, 33 / 1.5f}, t.items[row].box.rect);
    // 11 pixels in, and the pivot's 3 back out, from 150 down.
    check_rect_near((cog_rect){8 / 1.5f, 161 / 1.5f, 20, 20}, t.items[placed].box.rect);
}

// Go's TestAShareIsRoundedUpToAWholePixel.
TEST(layout_rounds_a_share_up_to_a_whole_pixel) {
    tree t = {};
    uint32_t root = add(&t, NONE, box(100, 100));
    uint32_t child = add(&t, root, (cog_ui_element){.width_share = 0.333f, .height_share = 0.333f});
    lay_out_at(&t, root, screen, 1.5f);
    check_rect_near((cog_rect){0, 0, 50 / 1.5f, 50 / 1.5f}, t.items[child].box.rect);
}

// Go's TestAGivenRoomSplitsIntoWholePixelsThatAddUpToIt: the row's 101 units are 151.5 pixels, so 152, which its three
// children split into 51, 51 and 50.
TEST(layout_splits_a_room_into_whole_pixels_that_add_up_to_it) {
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.layout = COG_UI_HORIZONTAL, .width = 101, .height = 10, .align_y = COG_UI_STRETCH});
    uint32_t children[3];
    for (int i = 0; i < 3; i++) children[i] = add(&t, row, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .stretch_x = 1});
    lay_out_at(&t, row, screen, 1.5f);
    check_rect_near((cog_rect){0, 0, 152 / 1.5f, 10}, t.items[row].box.rect);
    check_rect_near((cog_rect){0, 0, 34, 10}, t.items[children[0]].box.rect);
    check_rect_near((cog_rect){34, 0, 34, 10}, t.items[children[1]].box.rect);
    check_rect_near((cog_rect){68, 0, 50 / 1.5f, 10}, t.items[children[2]].box.rect);
}

// Go's TestACentringOffsetRoundsDownToAWholePixel: a pixel is half a unit, so what is centred lies on half units and
// no finer, 15 of the 30 pixels spare, and then 7 of 15.
TEST(layout_rounds_a_centring_offset_down_to_a_whole_pixel) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.width = 25, .height = 17.5f, .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER});
    uint32_t child = add(&t, root, box(10, 10));
    lay_out_at(&t, root, screen, 2);
    check_rect_near((cog_rect){7.5f, 3.5f, 10, 10}, t.items[child].box.rect);
}

// Go's TestACentredRootAndItsChildLieOnWholePixels and TestAPlaceBetweenTwoPixelsRoundsDown: 41 is 61.5 pixels, so 62,
// and the place the pivot gives rounds down.
TEST(layout_rounds_a_place_its_pivot_gives_down_to_a_whole_pixel) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 41, .height = 41,
                                         .edges_share = {.left = 0.5f, .top = 0.5f}, .pivot = {0.5f, 0.5f}});
    uint32_t child = add(&t, root, (cog_ui_element){.flags = COG_UI_TOP, .width = 10, .height = 20, .edges.top = 10});
    uint32_t between = add(&t, NONE,
                           (cog_ui_element){.flags = COG_UI_LEFT, .width = 41, .height = 10, .edges_share.left = 0.5f,
                                            .pivot.x = 0.5f});
    lay_out_at(&t, root, (cog_rect){0, 0, 100, 100}, 1.5f);
    lay_out_at(&t, between, (cog_rect){0, 0, 100, 100}, 1);
    check_rect_near((cog_rect){44 / 1.5f, 44 / 1.5f, 62 / 1.5f, 62 / 1.5f}, t.items[root].box.rect);
    check_rect_near((cog_rect){44 / 1.5f, 59 / 1.5f, 10, 20}, t.items[child].box.rect);
    check_rect((cog_rect){29, 0, 41, 10}, t.items[between].box.rect);
}

// Go's TestTheSafeAreaIsCutInwardToWholePixels and TestPixelsCountFromTheScreensTopLeft: from 10.4 to 99.9 units is
// 15.6 to 149.85 pixels, so 16 to 149. Changed: pixels count from the viewport's top left, where Go's screen started, so
// an area of a fraction of a pixel from it is cut inward too.
TEST(layout_cuts_its_area_inward_to_whole_pixels_from_the_viewports_top_left) {
    tree t = {};
    uint32_t fill = add(&t, NONE, (cog_ui_element){.flags = COG_UI_FILL});
    uint32_t placed = add(&t, NONE,
                          (cog_ui_element){.flags = COG_UI_LEFT, .width = 10, .height = 10, .edges.left = 3.2f});
    lay_out_at(&t, fill, (cog_rect){10.4f, 10.4f, 89.5f, 89.5f}, 1.5f);
    lay_out_at(&t, placed, (cog_rect){0.25f, 0.75f, 100, 100}, 2);
    check_rect_near((cog_rect){16 / 1.5f, 16 / 1.5f, 133 / 1.5f, 133 / 1.5f}, t.items[fill].box.rect);
    // 1 pixel in, then 3.2 units, 6.4 pixels, rounded up to 7; 2 pixels down.
    check_rect_near((cog_rect){4, 1, 10, 10}, t.items[placed].box.rect);
}

// Go's TestAScreensSizeIsItsWholePixels: an area of part of a pixel more than whole ones is laid out as the whole ones,
// and one that arithmetic left a hair short of a whole pixel keeps it.
TEST(layout_lays_out_in_the_whole_pixels_of_its_area) {
    const struct {
        float pixels, width, expected;
    } cases[] = {{1, 100.5f, 100}, {1.5f, 101, 151 / 1.5f}, {1.5f, 853.333f, 1280 / 1.5f}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t root = add(&t, NONE, (cog_ui_element){.height = 10, .stretch_x = 1});
        lay_out_at(&t, root, (cog_rect){0, 0, cases[i].width, 100}, cases[i].pixels);
        check_rect_near((cog_rect){0, 0, cases[i].expected, 10}, t.items[root].box.rect);
    }
}

// Go's TestAnElementStaysOnTheScreensWholePixels.
TEST(layout_keeps_what_stays_on_screen_on_whole_pixels) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_STAY_ON_SCREEN, .width = 7, .height = 10,
                                         .edges.left = 200});
    lay_out_at(&t, root, (cog_rect){0, 0, 101, 100}, 1.5f);
    check_rect_near((cog_rect){140 / 1.5f, 0, 11 / 1.5f, 10}, t.items[root].box.rect);
}

// ---- whole pixels in wraps and grids

// Go's TestAWrappingHorizontalBreaksByWholePixels: 7 is 11 pixels at 150% and 35 is 53, so two boxes and their gaps
// fit a line and the third does not, where in units all three would.
TEST(layout_breaks_a_wrapping_horizontal_by_whole_pixels) {
    const float seven = 11 / 1.5f;
    tree t = {};
    cog_ui_element row = wrapping_row;
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, row.width = 35, row.gap_x = row.gap_y = 7;
    uint32_t root = add(&t, NONE, row);
    uint32_t first = add_boxes(&t, root, 3, 7, 7);
    lay_out_at(&t, root, screen, 1.5f);
    check_rect_near((cog_rect){22 / 1.5f, 0, seven, seven}, t.items[first + 1].box.rect);
    check_rect_near((cog_rect){0, 22 / 1.5f, seven, seven}, t.items[first + 2].box.rect);
    check_rect_near((cog_rect){0, 0, 53 / 1.5f, 22}, t.items[root].box.rect);
}

// Go's TestAWrappingVerticalBreaksIntoColumnsByWholePixels: each case's three pictures of 7 would stay in one column
// in units, and take two in pixels, where each is 11 tall: 32 pixels hold two of the three; 42 less 11 of padding hold
// two; and 54 hold two and a gap of 11, not a third and another.
TEST(layout_breaks_a_wrapping_vertical_into_columns_by_whole_pixels) {
    const float seven = 11 / 1.5f;
    const struct {
        float height, padding_top, gap_y;
    } cases[] = {{21, 0, 0}, {28, 7, 0}, {36, 0, 7}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        cog_ui_element column = wrapping_column;
        column.gap_x = 7, column.height = cases[i].height, column.padding.top = cases[i].padding_top;
        column.gap_y = cases[i].gap_y;
        uint32_t root = add(&t, NONE, column);
        add_picture(&t, root, 7, 7);
        uint32_t second = add_picture(&t, root, 7, 7), third = add_picture(&t, root, 7, 7);
        lay_out_at(&t, root, screen, 1.5f);
        float top = cases[i].padding_top > 0 ? seven : 0, gap = cases[i].gap_y > 0 ? seven : 0;
        check_rect_near((cog_rect){0, top + seven + gap, seven, seven}, t.items[second].box.rect);
        check_rect_near((cog_rect){22 / 1.5f, top, seven, seven}, t.items[third].box.rect);
    }
}

// Go's TestNarrowedColumnsAreWholePixels: columns of 60 pixels each narrow into 101, 51 and 50, and into 100.5 as the
// arithmetic leaves them rounding nothing.
TEST(layout_narrows_columns_into_whole_pixels) {
    const float pixels[] = {1.5f, 0};
    const cog_rect expected[][2] = {{{0, 0, 34, 30}, {34, 0, 50 / 1.5f, 30}}, {{0, 0, 33.5f, 30}, {33.5f, 0, 33.5f, 30}}};
    for (int i = 0; i < 2; i++) {
        tree t = {};
        cog_ui_element column = wrapping_column;
        column.flags = COG_UI_WRAP, column.height = 40, column.width = 67;
        uint32_t root = add(&t, NONE, column);
        uint32_t first = add_boxes(&t, root, 2, 40, 30);
        lay_out_at(&t, root, screen, pixels[i]);
        check_rect_near(expected[i][0], t.items[first].box.rect);
        check_rect_near(expected[i][1], t.items[first + 1].box.rect);
    }
}

// Go's TestALineHoldsWhatArithmeticsHairPutsPastIt: what would not count as sticking out, up to a hundredth of a unit,
// does not break a line, the two shrunk into it, rounding nothing.
TEST(layout_holds_in_a_line_what_arithmetics_hair_puts_past_it) {
    tree t = {};
    cog_ui_element row = wrapping_row;
    row.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, row.width = 100;
    uint32_t root = add(&t, NONE, row);
    uint32_t first = add_boxes(&t, root, 2, 50.004f, 10);
    lay_out_at(&t, root, screen, 0);
    check_rect_near((cog_rect){50, 0, 50, 10}, t.items[first + 1].box.rect);
}

// Go's TestARowSizedToItsContentIsNotBrokenByArithmetic: a row sized to its own content stays one line, whatever
// arithmetic leaves of a long sum of lengths, rounding nothing. Changed: rounding nothing is a free root's, which
// speaks units, so Go's 110% is left out.
TEST(layout_breaks_no_row_sized_to_its_content_by_arithmetic) {
    enum { MOST_CHILDREN = 290 };
    const struct {
        uint32_t count;
        float width, gap;
    } cases[] = {{52, 31.1f, 0.3f}, {155, 31.1f, 2.7f}, {MOST_CHILDREN, 0.9f, 0.3f}};
    static cog_ui_element elements[MOST_CHILDREN + 1];
    static ui_item items[MOST_CHILDREN + 1];
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        uint32_t count = cases[index].count;
        elements[0] = wrapping_row;
        elements[0].gap_x = cases[index].gap;
        items[0] = (ui_item){.element = &elements[0], .children = count, .length = count + 1, .baseline = -1};
        for (uint32_t i = 1; i <= count; i++) {
            elements[i] = box(cases[index].width, 10);
            items[i] = (ui_item){.element = &elements[i], .length = 1, .baseline = -1};
        }
        bool logged = false;
        ui_layout(items, (cog_rect){0, 0, 10000, 100}, 0, &logged);
        CHECK_EQ_FLOAT(10, items[0].box.rect.h, 0.01f);
    }
}

// Go's TestAGridsVisualsAndGapsLieOnWholePixels: 7 is 11 pixels at 150%, for what a sprite asks for and for a gap
// alike.
TEST(layout_puts_a_grids_sprites_and_gaps_on_whole_pixels) {
    const float seven = 11 / 1.5f;
    tree t = {};
    cog_ui_element grid = auto_grid;
    grid.columns = 2, grid.gap_x = grid.gap_y = 7;
    uint32_t root = add(&t, NONE, grid);
    uint32_t cells[4];
    for (int i = 0; i < 4; i++) cells[i] = add_picture(&t, root, 7, 7);
    lay_out_at(&t, root, screen, 1.5f);
    check_rect_near((cog_rect){22 / 1.5f, 0, seven, seven}, t.items[cells[1]].box.rect);
    check_rect_near((cog_rect){0, 22 / 1.5f, seven, seven}, t.items[cells[2]].box.rect);
    check_rect_near((cog_rect){22 / 1.5f, 22 / 1.5f, seven, seven}, t.items[cells[3]].box.rect);
    check_rect_near((cog_rect){0, 0, 22, 22}, t.items[root].box.rect);
}

// Go's TestAGridsColumnsSplitItsWidthIntoWholePixels: 101 units are 151.5 pixels, so 152, which less two gaps of 2 the
// columns split into 50, 49 and 49; rounding nothing they are as the arithmetic leaves them, 99 in three.
TEST(layout_splits_a_grids_width_into_whole_pixels) {
    const float pixels[] = {1.5f, 0};
    const cog_rect expected[][3] = {
        {{0, 0, 50 / 1.5f, 10}, {52 / 1.5f, 0, 49 / 1.5f, 10}, {103 / 1.5f, 0, 49 / 1.5f, 10}},
        {{0, 0, 33, 10}, {34, 0, 33, 10}, {68, 0, 33, 10}},
    };
    for (int i = 0; i < 2; i++) {
        tree t = {};
        uint32_t root = add(&t, NONE,
                            (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_GRID, .columns = 3,
                                             .width = 101, .gap_x = 1, .align_x = COG_UI_STRETCH});
        uint32_t cells[3];
        for (int j = 0; j < 3; j++) cells[j] = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 10});
        lay_out_at(&t, root, screen, pixels[i]);
        for (int j = 0; j < 3; j++) check_rect_near(expected[i][j], t.items[cells[j]].box.rect);
    }
}

// ---- ratios

// Go's TestAKeptRatioFillsTheAxisNothingElseSets, of an image 40 by 20 as a root in an area of 200 by 120. Changed: a
// ratio is kept where one side alone is AUTO, so the maximum width caps a width of 40.
TEST(layout_fills_the_auto_axis_by_a_kept_ratio) {
    const struct {
        cog_ui_element element;
        cog_rect expected;
    } cases[] = {
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 80}, {0, 0, 80, 40}},
        {{.flags = COG_UI_AUTO_WIDTH, .height = 30}, {0, 0, 60, 30}},
        {{.flags = COG_UI_AUTO_HEIGHT, .width_share = 0.5f}, {0, 0, 100, 50}},
        {{.flags = COG_UI_AUTO_WIDTH, .height_share = 0.5f}, {0, 0, 120, 60}},
        {{.width = 80, .height = 30}, {0, 0, 80, 30}},                          // both set
        {{.flags = COG_UI_AUTO_SIZE}, {0, 0, 40, 20}},                          // neither
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 40, .max_width = 20}, {0, 0, 20, 10}},
        {{.flags = COG_UI_AUTO_HEIGHT, .width = 25}, {0, 0, 25, 13}},           // a height rounded up
        {{.flags = COG_UI_AUTO_HEIGHT, .stretch_x = 1}, {0, 0, 200, 100}},      // a width stretched
        {{.flags = COG_UI_AUTO_WIDTH, .stretch_y = 1}, {0, 0, 200, 120}},       // a height stretched
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t image = add_image(&t, NONE, 40, 20, cases[i].element);
        lay_out(&t, image, (cog_rect){0, 0, 200, 120});
        check_rect(cases[i].expected, t.items[image].box.rect);
    }
}

// Go's TestStretchAcrossAndAKeptRatio, but for "a height known two elements down": a height an element will be
// stretched to is known before the widths only where the element itself is stretched. Changed: an image stretched by
// its weight is AUTO along the other axis alone, and one stretched by its parent's alignment AUTO along both, keeping
// no ratio.
TEST(layout_keeps_a_ratio_across_a_stretch) {
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.layout = COG_UI_HORIZONTAL, .width = 200, .height = 30, .align_y = COG_UI_STRETCH});
    uint32_t in_row = add_image(&t, row, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .stretch_y = 1});
    uint32_t column = add(&t, NONE,
                          (cog_ui_element){.layout = COG_UI_VERTICAL, .width = 30, .height = 200, .align_x = COG_UI_STRETCH});
    uint32_t in_column = add_image(&t, column, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .stretch_x = 1});
    uint32_t overlay = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 30});
    uint32_t in_overlay = add_image(&t, overlay, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .stretch_y = 1});
    uint32_t sized_row = add(&t, NONE,
                             (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL,
                                              .align_y = COG_UI_STRETCH});
    uint32_t in_sized_row = add_image(&t, sized_row, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t picture_row = add(&t, NONE,
                               (cog_ui_element){.layout = COG_UI_HORIZONTAL, .width = 200, .height = 30,
                                                .align_y = COG_UI_STRETCH});
    uint32_t picture = add_visual(&t, picture_row, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t set_row = add(&t, NONE,
                           (cog_ui_element){.layout = COG_UI_HORIZONTAL, .width = 200, .height = 30,
                                            .align_y = COG_UI_STRETCH});
    uint32_t width_set = add_image(&t, set_row, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 25});
    lay_out(&t, row, screen);
    lay_out(&t, column, screen);
    lay_out(&t, overlay, screen);
    lay_out(&t, sized_row, screen);
    lay_out(&t, picture_row, screen);
    lay_out(&t, set_row, screen);
    check_rect((cog_rect){0, 0, 60, 30}, t.items[in_row].box.rect);
    check_rect((cog_rect){0, 0, 30, 15}, t.items[in_column].box.rect);
    check_rect((cog_rect){0, 0, 60, 30}, t.items[in_overlay].box.rect);
    check_rect((cog_rect){0, 0, 40, 20}, t.items[in_sized_row].box.rect);
    check_rect((cog_rect){0, 0, 40, 30}, t.items[picture].box.rect);
    check_rect((cog_rect){0, 0, 25, 30}, t.items[width_set].box.rect);
}

// Go's TestAnImageTakesNoHeightFromItsSiblings: a height that is a share of a room not known gives no width.
TEST(layout_gives_an_image_no_height_from_its_siblings) {
    tree t = {};
    uint32_t row = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .gap_x = 8});
    uint32_t image = add_image(&t, row, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height_share = 1});
    uint32_t picture = add_visual(&t, row, 300, 23, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    lay_out(&t, row, screen);
    check_rect((cog_rect){0, 0, 348, 23}, t.items[row].box.rect);
    check_rect((cog_rect){0, 0, 40, 23}, t.items[image].box.rect);
    check_rect((cog_rect){48, 0, 300, 23}, t.items[picture].box.rect);
}

// Go's TestAColumnIsAsTallAsAnImageOfARelativeWidthTurnsOutToBe: a ratio gives a height from the final width always.
TEST(layout_counts_the_height_a_ratio_gives_from_the_final_width) {
    tree t = {};
    uint32_t column = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL, .gap_y = 8});
    uint32_t image = add_image(&t, column, 20, 40, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width_share = 1});
    uint32_t picture = add_visual(&t, column, 23, 300, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    lay_out(&t, column, screen);
    check_rect((cog_rect){0, 0, 23, 354}, t.items[column].box.rect);
    check_rect((cog_rect){0, 0, 23, 46}, t.items[image].box.rect);
    check_rect((cog_rect){0, 54, 23, 300}, t.items[picture].box.rect);
}

// Go's TestARowHoldsAnImageOfAShareOfItsOwnHeight.
TEST(layout_holds_an_image_of_a_share_of_its_rows_own_height) {
    tree t = {};
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_HORIZONTAL, .height = 50,
                                        .padding = {4, 5, 4, 5}});
    uint32_t image = add_image(&t, row, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height_share = 1});
    lay_out(&t, row, screen);
    check_rect((cog_rect){0, 0, 88, 50}, t.items[row].box.rect);
    check_rect((cog_rect){4, 5, 80, 40}, t.items[image].box.rect);
}

// Go's TestAWidthFollowsASetHeightHeldWithinItsRoomAndItsLimits and TestAHeightShrunkAfterTheWidthsLeavesTheWidth: a
// width follows the height the element will have, not the one set on it, where its room or a limit is known to make
// it another; down a column its siblings decide, so the height set is what is known.
TEST(layout_takes_a_width_from_a_set_height_held_within_its_room_and_limits) {
    const struct {
        uint8_t layout;
        cog_ui_element image;
        cog_rect expected;
    } cases[] = {
        {COG_UI_OVERLAY, {}, {0, 0, 100, 50}},                               // shrunk into an overlay
        {COG_UI_OVERLAY, {.flags = COG_UI_KEEP_HEIGHT}, {0, 0, 200, 100}},  // not shrinking
        {COG_UI_OVERLAY, {.flags = COG_UI_FLOATING}, {0, 0, 200, 100}},     // floating
        {COG_UI_VERTICAL, {}, {0, 0, 200, 50}},                              // along a column
        {COG_UI_OVERLAY, {.max_height = 50}, {0, 0, 100, 50}},
        {COG_UI_OVERLAY, {.max_height_share = 0.5f}, {0, 0, 50, 25}},       // a share of the parent's 50
        {COG_UI_OVERLAY, {.min_height = 150}, {0, 0, 300, 150}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t parent = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = cases[i].layout, .height = 50});
        cog_ui_element element = cases[i].image;
        element.flags |= COG_UI_AUTO_WIDTH;
        element.height = 100;
        uint32_t image = add_image(&t, parent, 40, 20, element);
        lay_out(&t, parent, screen);
        check_rect(cases[i].expected, t.items[image].box.rect);
    }
}

// Go's TestARatioKeepsTheHeightKnownBeforeTheWidths.
TEST(layout_keeps_the_height_known_before_the_widths_beside_a_wider_minimum) {
    tree t = {};
    uint32_t overlay = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 80});
    uint32_t image = add_image(&t, overlay, 40, 20,
                               (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_KEEP_HEIGHT, .stretch_y = 1,
                                                .min_width = 400});
    lay_out(&t, overlay, screen);
    check_rect((cog_rect){0, 0, 400, 80}, t.items[image].box.rect);
}

// Go's TestTheVisualsRatioIsKeptInsideThePaddingAndTheAuthorsOfTheWholeBox: a sprite's ratio is kept inside the
// padding, as its size is, and aspect is of the whole box, as width and height are.
TEST(layout_keeps_a_sprites_ratio_inside_the_padding_and_aspect_of_the_whole_box) {
    const cog_insets padding = {10, 10, 10, 10};
    tree t = {};
    uint32_t column = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    uint32_t by_width = add_image(&t, column, 40, 20,
                                  (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 100, .padding = padding});
    uint32_t by_height = add_image(&t, column, 40, 20,
                                   (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 60, .padding = padding});
    uint32_t aspect_image = add_image(&t, column, 40, 20,
                                      (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 100, .aspect = 4,
                                                       .padding = padding});
    uint32_t tall = add(&t, column,
                        (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 60, .aspect = 0.5f, .padding = padding});
    uint32_t wide = add(&t, column, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 30, .aspect = 2});
    lay_out(&t, column, screen);
    check_rect((cog_rect){0, 0, 100, 60}, t.items[by_width].box.rect);
    check_rect((cog_rect){0, 60, 100, 60}, t.items[by_height].box.rect);
    check_rect((cog_rect){0, 120, 100, 25}, t.items[aspect_image].box.rect);
    check_rect((cog_rect){0, 145, 30, 60}, t.items[tall].box.rect);
    check_rect((cog_rect){0, 205, 30, 15}, t.items[wide].box.rect);
}

// Go's TestARatioThatIsInfiniteOrNotAboveZeroIsNone: the sprite's own is kept where aspect gives none, and a sprite of
// no height keeps none. Changed: an infinite aspect is a mistake, counted as 0 and logged, under mistakes below.
TEST(layout_keeps_no_ratio_by_an_aspect_not_above_zero) {
    const float aspects[] = {0, -2};
    for (size_t i = 0; i < sizeof aspects / sizeof aspects[0]; i++) {
        tree t = {};
        uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
        uint32_t plain = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 30, .aspect = aspects[i]});
        uint32_t image = add_image(&t, root, 40, 20,
                                   (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 80, .aspect = aspects[i]});
        uint32_t flat = add_image(&t, root, 40, 0, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 80});
        lay_out(&t, root, screen);
        check_rect((cog_rect){0, 0, 30, 0}, t.items[plain].box.rect);
        check_rect((cog_rect){0, 0, 80, 40}, t.items[image].box.rect);
        check_rect((cog_rect){0, 40, 80, 0}, t.items[flat].box.rect);
    }
}

// Go's TestAnImageIgnoringItsVisualsSizeKeepsItsRatio. Changed: an ignored sprite gives no ratio either.
TEST(layout_keeps_no_ratio_of_an_ignored_sprite) {
    tree t = {};
    uint32_t column = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = 100});
    uint32_t image = add_image(&t, column, 400, 200,
                               (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_IGNORE_SPRITE, .stretch_x = 1});
    lay_out(&t, column, screen);
    check_rect((cog_rect){0, 0, 100, 0}, t.items[image].box.rect);
}

// Go's TestAHeightGivenByTwoEdgesGivesAKeptRatioItsWidth, in the parent's whole box for what floats.
TEST(layout_takes_a_width_from_a_height_two_edges_give) {
    tree t = {};
    uint32_t overlay = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 40});
    uint32_t between = add_image(&t, overlay, 40, 20,
                                 (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_FILL_Y,
                                                  .edges = {.top = 5, .bottom = 5}});
    uint32_t row = add(&t, NONE,
                       (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_HORIZONTAL, .height = 40,
                                        .padding = {0, 10, 0, 10}});
    uint32_t floating = add_image(&t, row, 40, 20,
                                  (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_FILL_Y | COG_UI_FLOATING,
                                                   .edges_share.top = 0.25f});
    uint32_t root = add_image(&t, NONE, 40, 20,
                              (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_FILL_Y,
                                               .edges = {.top = 100, .bottom = 470}});
    lay_out(&t, overlay, screen);
    lay_out(&t, row, screen);
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 5, 60, 30}, t.items[between].box.rect);
    check_rect((cog_rect){0, 10, 60, 30}, t.items[floating].box.rect);
    check_rect((cog_rect){0, 100, 60, 30}, t.items[root].box.rect);
}

// Go's TestALengthGivenByTwoEdgesCountsAsSet, its first and last cases: the ratio fills the other axis from it.
TEST(layout_counts_a_length_two_edges_give_as_set_for_a_ratio) {
    tree t = {};
    uint32_t overlay = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 100});
    uint32_t between = add_image(&t, overlay, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_FILL_X});
    uint32_t filled = add(&t, NONE, box(100, 10));
    uint32_t fill = add_image(&t, filled, 40, 20, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_FILL});
    lay_out(&t, overlay, screen);
    lay_out(&t, filled, screen);
    check_rect((cog_rect){0, 0, 100, 50}, t.items[between].box.rect);
    check_rect((cog_rect){0, 0, 100, 50}, t.items[overlay].box.rect);
    check_rect((cog_rect){0, 0, 100, 10}, t.items[fill].box.rect);
}

// Go's TestARatioTakesItsWidthFromAHeightRoundedUp: a height a share of a limit holds is whole before a width is taken
// from it.
TEST(layout_takes_a_width_from_a_height_rounded_up) {
    tree t = {};
    uint32_t overlay = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 100});
    uint32_t element = add(&t, overlay,
                           (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 10, .min_height_share = 1.0f / 3,
                                            .aspect = 3});
    lay_out(&t, overlay, screen);
    check_rect((cog_rect){0, 0, 102, 34}, t.items[element].box.rect);
}

// Go's TestAMaximumHeightCapsTheWidthARatioGives, of an image 200 by 100 as a root of the screen, its height set to
// the image's. Changed: a maximum width does nothing to a height that is not AUTO, and with both sizes set no ratio is
// kept, so those cases are left out.
TEST(layout_caps_the_width_a_ratio_gives_by_the_maximum_height) {
    const struct {
        cog_ui_element element;
        cog_rect expected;
    } cases[] = {
        {{.max_height = 50}, {0, 0, 100, 50}},
        {{.max_height = 150}, {0, 0, 200, 100}},                               // one it does not reach
        {{.max_height = 50, .padding = {10, 5, 10, 5}}, {0, 0, 100, 50}},      // inside its padding
        {{.max_height = 50, .aspect = 1}, {0, 0, 50, 50}},
        {{.min_height = 80, .max_height = 50}, {0, 0, 160, 80}},
        {{.min_width = 150, .max_height = 50}, {0, 0, 150, 50}},
        {{.max_height_share = 0.1f}, {0, 0, 120, 60}},
        {{.max_height = 50, .max_height_share = 0.1f}, {0, 0, 100, 50}},
        {{.min_height_share = 0.15f, .max_height_share = 0.1f}, {0, 0, 180, 90}},
        {{.max_height_share = 0.1f, .aspect = 1}, {0, 0, 60, 60}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        cog_ui_element element = cases[i].element;
        element.flags = COG_UI_AUTO_WIDTH;
        element.height = 100;
        uint32_t image = add_image(&t, NONE, 200, 100, element);
        lay_out(&t, image, screen);
        check_rect(cases[i].expected, t.items[image].box.rect);
    }
}

// Go's TestARelativeMaximumCapsWhatARatioGivesWhereItIsKnown, but for the height a row is stretched to: a cell is not
// known while its grid is sized, so there it caps nothing.
TEST(layout_caps_what_a_ratio_gives_by_a_share_where_its_room_is_known) {
    tree t = {};
    const cog_ui_element tall = {.flags = COG_UI_AUTO_WIDTH, .height = 100, .max_height_share = 0.5f};
    uint32_t overlay = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 100});
    uint32_t in_overlay = add_image(&t, overlay, 200, 100, tall);
    uint32_t column = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_VERTICAL, .height = 100});
    uint32_t in_column = add_image(&t, column, 200, 100, tall);
    uint32_t outer = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height = 200});
    uint32_t inner = add(&t, outer,
                         (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .height_share = 0.5f, .padding = {0, 20, 0, 20}});
    uint32_t in_inner = add_image(&t, inner, 200, 100, tall);
    uint32_t padded_row = add(&t, NONE,
                              (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_HORIZONTAL, .height = 100,
                                               .padding = {10, 10, 10, 10}});
    cog_ui_element floating = tall;
    floating.flags |= COG_UI_FLOATING;
    uint32_t in_padded_row = add_image(&t, padded_row, 200, 100, floating);
    uint32_t sized_row = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    uint32_t in_sized_row = add_image(&t, sized_row, 200, 100, tall);
    const cog_ui_element wide = {.flags = COG_UI_AUTO_HEIGHT, .width = 200, .max_width_share = 0.5f};
    uint32_t narrow = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 100});
    uint32_t in_narrow = add_image(&t, narrow, 200, 100, wide);
    uint32_t narrow_row = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .width = 100});
    uint32_t in_narrow_row = add_image(&t, narrow_row, 200, 100, wide);
    uint32_t grid = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .layout = COG_UI_GRID, .height = 100});
    uint32_t in_cell = add_image(&t, grid, 200, 100, tall);
    uint32_t square = add(&t, NONE, (cog_ui_element){.layout = COG_UI_HORIZONTAL, .width = 100, .height = 100});
    uint32_t in_square = add_image(&t, square, 40, 20,
                                   (cog_ui_element){.flags = COG_UI_AUTO_WIDTH, .stretch_y = 1, .max_width_share = 0.5f});
    const uint32_t roots[] = {overlay, column, outer, padded_row, sized_row, grid, narrow, narrow_row, square};
    for (size_t i = 0; i < sizeof roots / sizeof roots[0]; i++) lay_out(&t, roots[i], screen);
    check_rect((cog_rect){0, 0, 100, 50}, t.items[in_overlay].box.rect);
    check_rect((cog_rect){0, 0, 100, 50}, t.items[in_column].box.rect);
    check_rect((cog_rect){0, 20, 60, 30}, t.items[in_inner].box.rect);
    check_rect((cog_rect){0, 0, 100, 50}, t.items[in_padded_row].box.rect);
    // In a height its content gives the share caps the height alone.
    check_rect((cog_rect){0, 0, 200, 50}, t.items[in_sized_row].box.rect);
    check_rect((cog_rect){0, 0, 200, 50}, t.items[in_cell].box.rect);
    check_rect((cog_rect){0, 0, 50, 25}, t.items[in_narrow].box.rect);
    check_rect((cog_rect){0, 0, 50, 25}, t.items[in_narrow_row].box.rect);
    check_rect((cog_rect){0, 0, 50, 100}, t.items[in_square].box.rect);
}

// ---- mistakes

TEST(layout_counts_negative_sizes_and_padding_as_zero) {
    const cog_ui_element root = {.width = -5, .height = 30, .padding = {-4, 40, 0, 0}};
    ui_item items[] = {{.element = &root, .length = 1}};
    bool logged = false;
    ui_layout(items, (cog_rect){0, 0, 640, 200}, 1, &logged);
    check_rect((cog_rect){0, 0, 0, 30}, items[0].box.rect);
    check_rect((cog_rect){0, 40, 0, 0}, items[0].box.content);
}

// A size counts as 0 only once its share is added.
TEST(layout_counts_a_negative_size_as_zero_once_its_share_is_added) {
    const struct {
        float exact, share, width;
    } cases[] = {{-40, 0, 0}, {-40, 0.5f, 10}, {-40, 0.2f, 0}, {40, -0.2f, 20}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t root = add(&t, NONE, box(100, 10));
        uint32_t child =
            add(&t, root, (cog_ui_element){.width = cases[i].exact, .width_share = cases[i].share, .height = 10});
        lay_out(&t, root, screen);
        CHECK_EQ_FLOAT(cases[i].width, t.items[child].box.rect.w, 0);
    }
}

// What cog logged while a test of mistakes ran.
static struct {
    uint32_t count;
    char last[256];
} heard;

static void hear(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    heard.count++;
    snprintf(heard.last, sizeof heard.last, "%s", message);
}

TEST(layout_counts_a_value_not_finite_as_zero_and_logs_the_first_with_its_entity) {
    heard.count = 0;
    core_api->on_log(hear, nullptr);
    tree t = {};
    uint32_t root = add(&t, NONE, box(100, 100));
    uint32_t child = add(&t, root, (cog_ui_element){.width = NAN, .height = INFINITY, .edges.left = -INFINITY});
    bool logged = false;
    ui_layout(t.items, screen, 1, &logged);
    ui_layout(t.items, screen, 1, &logged);
    check_rect((cog_rect){0, 0, 0, 0}, t.items[child].box.rect);
    CHECK(logged);
    CHECK_EQ_UINT(1, heard.count);
    CHECK(strstr(heard.last, "entity 2: ") && strstr(heard.last, "not a finite number"));
}

// A layout or an alignment that is none of cog's counts as 0, an overlay and start, the first logged with its entity.
TEST(layout_counts_an_unknown_layout_or_alignment_as_zero_and_logs_the_first) {
    heard.count = 0;
    core_api->on_log(hear, nullptr);
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = 9, .align_x = 8});
    uint32_t first = add(&t, root, box(10, 10));
    uint32_t second = add(&t, root, (cog_ui_element){.width = 20, .height = 5, .align_self_y = 200});
    bool logged = false;
    ui_layout(t.items, screen, 1, &logged);
    check_rect((cog_rect){0, 0, 20, 10}, t.items[root].box.rect);
    check_rect((cog_rect){0, 0, 10, 10}, t.items[first].box.rect);
    check_rect((cog_rect){0, 0, 20, 5}, t.items[second].box.rect);
    CHECK(logged);
    CHECK_EQ_UINT(1, heard.count);
    CHECK(strstr(heard.last, "entity 1: its layout"));
}

// An aspect that is not finite counts as 0, which keeps the sprite's ratio, and is logged with its entity.
TEST(layout_counts_an_aspect_not_finite_as_zero_and_logs_it) {
    heard.count = 0;
    core_api->on_log(hear, nullptr);
    tree t = {};
    uint32_t image = add_image(&t, NONE, 40, 20,
                               (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 80, .aspect = INFINITY});
    bool logged = false;
    ui_layout(t.items, screen, 1, &logged);
    check_rect((cog_rect){0, 0, 80, 40}, t.items[image].box.rect);
    CHECK_EQ_UINT(1, heard.count);
    CHECK(strstr(heard.last, "entity 1: aspect is not a finite number"));
}
