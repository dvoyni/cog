// The layout function over its flat array, at ui's private seam (architecture.md, UI, Layout; Testing): the flat array
// walked down a subtree and past it; sizing, zero being zero, AUTO, shares added to exact values, limits, set edges and
// fills with two opposite edges deciding, and the pivot; horizontals and verticals with their padding and gaps, all
// seven alignments, a baseline among them, stretching by weights along and across a line, and shrinking from the
// largest but for KEEP; and mistakes counted as 0, the first logged. Most are Go's tests at 6986f91c
// (libs/ui/sizing_test.go, relativesize_test.go, placement_test.go, alignment_test.go, baseline_test.go and
// layout_test.go), with their numbers, but where cog's rules changed, which each says. No size is rounded to whole
// pixels yet, so where Go's tests rounded, these have the fractions. Those of wrapping, grids, text, floating, ratios and
// rounding come with their own tickets.

#include "ui/ui.h"
#include "cog.h"
#include "test.h"

#include <math.h>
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

// Lays out the root at root in area, expecting no mistake logged.
static void lay_out(tree *t, uint32_t root, cog_rect area) {
    bool logged = false;
    ui_layout(&t->items[root], area, &logged);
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

// Checks that the items at first and after lie as expected along the axis at axis_index, to a thousandth, since
// shares of thirds are fractions.
static void check_extents(const tree *t, uint32_t first, uint32_t axis_index, const extent *expected, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        cog_rect rect = t->items[first + i].box.rect;
        CHECK_EQ_FLOAT(expected[i].start, axis_index == 0 ? rect.x : rect.y, 0.001f);
        CHECK_EQ_FLOAT(expected[i].length, axis_index == 0 ? rect.w : rect.h, 0.001f);
    }
}

// ---- the flat array

TEST(layout_places_a_root_at_its_area_top_left) {
    const cog_ui_element root = {.width = 200, .height = 100};
    ui_item items[] = {{.element = &root, .length = 1}};
    bool logged = false;
    ui_layout(items, (cog_rect){30, 40, 640, 200}, &logged);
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
    ui_layout(items, (cog_rect){0, 0, 640, 200}, &logged);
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

// Go's TestARelativeEdgeIsAShareOfTheParentsContentBox. Changed: the share adds to the exact edge beside it, where Go
// replaced it; and the shares are of whole numbers here, since layout rounds nothing yet.
TEST(layout_adds_an_edge_share_of_the_parents_content_box_to_the_exact_edge) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 210, .height = 110, .padding = {5, 5, 5, 5}});
    uint32_t child = add(&t, root,
                         (cog_ui_element){.flags = COG_UI_FILL,
                                          .edges = {.left = 3, .bottom = 0.5f},
                                          .edges_share = {.left = 0.1f, .top = 0.25f, .right = 0.25f}});
    lay_out(&t, root, screen);
    check_rect((cog_rect){28, 30, 127, 74.5f}, t.items[child].box.rect);
}

// Go's TestFillCoversTheContentBoxAndTheWholeParentWhenItIgnoresLayout, floating left to its own ticket.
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

// Go's TestLayoutSelectsAnElementsLayout, but for the grid, which comes with its own ticket.
TEST(layout_places_children_by_the_elements_layout) {
    const struct {
        uint8_t layout;
        float width, height;
    } cases[] = {{COG_UI_OVERLAY, 30, 20}, {COG_UI_HORIZONTAL, 40, 20}, {COG_UI_VERTICAL, 30, 25}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tree t = {};
        uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = cases[i].layout});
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

// Go's mainAxisCases: three children 10 long in a room of 100. Changed: the stretched thirds and the room around are
// fractions, where Go rounded them to whole pixels.
static const extent along_line[ALIGNMENT_COUNT][3] = {
    {{0, 10}, {10, 10}, {20, 10}},
    {{0, 10}, {10, 10}, {20, 10}},
    {{35, 10}, {45, 10}, {55, 10}},
    {{70, 10}, {80, 10}, {90, 10}},
    {{0, 100.0f / 3}, {100.0f / 3, 100.0f / 3}, {200.0f / 3, 100.0f / 3}},
    {{0, 10}, {45, 10}, {90, 10}},
    {{70.0f / 6, 10}, {45, 10}, {70.0f / 6 * 5 + 20, 10}},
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
// maximum lets past 25. Changed: centring leaves a half, where Go rounded down.
static const extent across_line[ALIGNMENT_COUNT][3] = {
    {{0, 10}, {0, 20}, {0, 10}},       {{0, 10}, {0, 20}, {0, 10}},       {{15.5f, 10}, {10.5f, 20}, {15.5f, 10}},
    {{31, 10}, {21, 20}, {31, 10}},    {{0, 41}, {0, 20}, {0, 25}},       {{0, 41}, {0, 20}, {0, 25}},
    {{15.5f, 10}, {10.5f, 20}, {15.5f, 10}},
    // No child has a baseline, and one with none is centred.
    {{15.5f, 10}, {10.5f, 20}, {15.5f, 10}},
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

// ---- mistakes

TEST(layout_counts_negative_sizes_and_padding_as_zero) {
    const cog_ui_element root = {.width = -5, .height = 30, .padding = {-4, 40, 0, 0}};
    ui_item items[] = {{.element = &root, .length = 1}};
    bool logged = false;
    ui_layout(items, (cog_rect){0, 0, 640, 200}, &logged);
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
    cog_on_log(hear, nullptr);
    tree t = {};
    uint32_t root = add(&t, NONE, box(100, 100));
    uint32_t child = add(&t, root, (cog_ui_element){.width = NAN, .height = INFINITY, .edges.left = -INFINITY});
    bool logged = false;
    ui_layout(t.items, screen, &logged);
    ui_layout(t.items, screen, &logged);
    check_rect((cog_rect){0, 0, 0, 0}, t.items[child].box.rect);
    CHECK(logged);
    CHECK_EQ_UINT(1, heard.count);
    CHECK(strstr(heard.last, "entity 2: width"));
}

// A layout or an alignment that is none of cog's counts as 0, an overlay and start, the first logged with its entity.
TEST(layout_counts_an_unknown_layout_or_alignment_as_zero_and_logs_the_first) {
    heard.count = 0;
    cog_on_log(hear, nullptr);
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = 9, .align_x = 8});
    uint32_t first = add(&t, root, box(10, 10));
    uint32_t second = add(&t, root, (cog_ui_element){.width = 20, .height = 5, .align_self_y = 200});
    bool logged = false;
    ui_layout(t.items, screen, &logged);
    check_rect((cog_rect){0, 0, 20, 10}, t.items[root].box.rect);
    check_rect((cog_rect){0, 0, 10, 10}, t.items[first].box.rect);
    check_rect((cog_rect){0, 0, 20, 5}, t.items[second].box.rect);
    CHECK(logged);
    CHECK_EQ_UINT(1, heard.count);
    CHECK(strstr(heard.last, "entity 1: its layout"));
}
