// The layout function over its flat array, at ui's private seam (architecture.md, UI, Layout; Testing): the flat array
// walked down a subtree and past it; sizing, zero being zero, AUTO, shares added to exact values, limits, set edges and
// fills with two opposite edges deciding, and the pivot; and mistakes counted as 0, the first logged. Most are Go's
// sizing and edge tests at 6986f91c (libs/ui/sizing_test.go, relativesize_test.go and placement_test.go) in an overlay,
// with their numbers, but where cog's rules changed, which each says. Those of rows, columns, stretch, shrink, floating
// and rounding come with their own tickets.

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
    t->items[i] = (ui_item){.entity = {i + 1, 1}, .element = &t->elements[i], .length = 1};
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

TEST(layout_sizes_an_element_with_no_auto_flag_by_its_values_alone) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){});
    uint32_t child = add(&t, root, box(50, 40));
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

// Go's TestIgnoreChildrenSizeKeepsTheChildrenFromSizingAnElement: the children are laid out in it all the same, here
// at their own sizes, since shrinking is not yet.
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
    check_rect((cog_rect){3, 3, 500, 40}, t.items[inside].box.rect);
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
// the share adds to the exact width, 300 where Go replaced it, 100.
TEST(layout_keeps_what_counts_towards_the_parent_apart_from_its_share) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    uint32_t exact = add(&t, root, (cog_ui_element){.width = 200, .width_share = 0.5f, .height = 10});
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
