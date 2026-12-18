// The layout function over its flat array, at ui's private seam (architecture.md, UI, Layout; Testing): a root at its
// area's top left at its exact size, children of exact sizes laid over their parent's content box from its top left,
// down a subtree and past it to the next child, and negative sizes and padding counting as 0.

#include "ui/ui.h"
#include "cog.h"
#include "test.h"

static void check_rect(cog_rect expected, cog_rect actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
    CHECK_EQ_FLOAT(expected.w, actual.w, 0);
    CHECK_EQ_FLOAT(expected.h, actual.h, 0);
}

TEST(layout_places_a_root_at_its_area_top_left) {
    const cog_ui_element root = {.width = 200, .height = 100};
    ui_item items[] = {{.element = &root, .length = 1}};
    ui_layout(items, (cog_rect){30, 40, 640, 200});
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
    ui_layout(items, (cog_rect){0, 0, 640, 200});
    check_rect((cog_rect){0, 0, 300, 200}, items[0].box.rect);
    check_rect((cog_rect){10, 20, 290, 180}, items[0].box.content);
    check_rect((cog_rect){10, 20, 100, 50}, items[1].box.rect);
    check_rect((cog_rect){15, 25, 90, 40}, items[1].box.content);
    check_rect((cog_rect){15, 25, 20, 10}, items[2].box.rect);
    check_rect((cog_rect){10, 20, 80, 60}, items[3].box.rect);
    check_rect((cog_rect){11, 22, 8, 6}, items[4].box.rect);
    check_rect((cog_rect){11, 22, 9, 7}, items[5].box.rect);
}

TEST(layout_counts_negative_sizes_and_padding_as_zero) {
    const cog_ui_element root = {.width = -5, .height = 30, .padding = {-4, 40, 0, 0}};
    ui_item items[] = {{.element = &root, .length = 1}};
    ui_layout(items, (cog_rect){0, 0, 640, 200});
    check_rect((cog_rect){0, 0, 0, 30}, items[0].box.rect);
    check_rect((cog_rect){0, 40, 0, 0}, items[0].box.content);
}
