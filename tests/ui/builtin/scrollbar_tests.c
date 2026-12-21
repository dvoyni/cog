// Scrollbars in layout, at ui's private seam (architecture.md, UI, Scroll areas; Testing): a track over its area's
// bottom or right edge, as long as the area but for the other bar, as thick as the game sets it; its thumb as much of
// it as shows of the content, within its limits, as far along as the area has scrolled, on whole pixels where its root
// rounds; both left out, with all inside them, while there is nothing to scroll; nothing of them sizing the area; and
// the area cutting them. They are Go's tests at 6986f91c (libs/ui/scrollbar_test.go), each named where it is ported,
// with its numbers, but where cog changed, which each says. Throughout: cog has no IDs or parts, so a bar is the game's
// own track and thumb, children marked COG_UI_TRACK_X, _TRACK_Y and COG_UI_THUMB, found as items, and an area's
// position is item->scroll, given before the layout; Go's elements were as large as their content where cog's need
// AUTO, and a Go element with no size set was sized by its content, which in cog is an AUTO one; and a Go picture is a
// stand-in sprite of that size. What the pointer does to bars is drag_scroll_tests.c's.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "test.h"

#include <math.h>
#include <stdio.h>

enum { NONE = UINT32_MAX, MOST = 32 };

static const cog_rect screen = {0, 0, 800, 600};

typedef struct tree {
    ui_item items[MOST];
    cog_ui_element elements[MOST];
    uint32_t parents[MOST];
    uint32_t count;
} tree;

// Adds element under the item at parent, NONE for a root, giving its index, as layout_tests.c does.
static uint32_t add(tree *t, uint32_t parent, cog_ui_element element) {
    uint32_t i = t->count++;
    t->elements[i] = element;
    t->items[i] = (ui_item){.entity = {i + 1, 1}, .element = &t->elements[i], .length = 1, .baseline = -1};
    t->parents[i] = parent;
    if (parent != NONE) t->items[parent].children++;
    for (uint32_t p = parent; p != NONE; p = t->parents[p]) t->items[p].length++;
    return i;
}

// Adds under parent a stand-in for a sprite width by height, AUTO, keeping its ratio: Go's picture that does.
static uint32_t add_image(tree *t, uint32_t parent, float width, float height, cog_ui_element element) {
    element.flags |= COG_UI_AUTO_SIZE;
    uint32_t i = add(t, parent, element);
    t->items[i].visual = (cog_vec2){width, height};
    t->items[i].visual_ratio = width / height;
    return i;
}

static void lay_out_at(tree *t, cog_rect area, float pixels) {
    bool logged = false;
    ui_layout(t->items, area, pixels, &logged);
    CHECK(!logged);
}

static void lay_out(tree *t) {
    lay_out_at(t, screen, 1);
}

static void check_rect(cog_rect expected, cog_rect actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0.001);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0.001);
    CHECK_EQ_FLOAT(expected.w, actual.w, 0.001);
    CHECK_EQ_FLOAT(expected.h, actual.h, 0.001);
}

// Checks that what of the case name lies at expected.
static void check_named(const char *name, const char *what, cog_rect expected, cog_rect actual, int line) {
    char message[200];
    snprintf(message, sizeof message, "%s: the %s lies at {%g, %g, %g, %g}, want {%g, %g, %g, %g}", name, what,
             (double)actual.x, (double)actual.y, (double)actual.w, (double)actual.h, (double)expected.x,
             (double)expected.y, (double)expected.w, (double)expected.h);
    test_check(fabsf(actual.x - expected.x) <= 0.001f && fabsf(actual.y - expected.y) <= 0.001f &&
                   fabsf(actual.w - expected.w) <= 0.001f && fabsf(actual.h - expected.h) <= 0.001f,
               __FILE__, line, message);
}

// Go's declareList: count rows of 20 by 20 in a vertical up to most high, 50 wide, that scrolls along Y, under a root
// the size of the screen, the list at left, top; its index.
static uint32_t list_of(tree *t, uint32_t count, float most, float left, float top) {
    uint32_t root = add(t, NONE, (cog_ui_element){.width = 800, .height = 600});
    const uint32_t flags = COG_UI_AUTO_HEIGHT | COG_UI_SCROLL_Y | COG_UI_LEFT | COG_UI_TOP;
    uint32_t list = add(t, root, (cog_ui_element){.flags = flags,
                                                  .layout = COG_UI_VERTICAL,
                                                  .width = 50,
                                                  .max_height = most,
                                                  .edges = {.left = left, .top = top}});
    for (uint32_t i = 0; i < count; i++) add(t, list, (cog_ui_element){.width = 20, .height = 20});
    return list;
}

// Go's declareBarredList: of ten rows half show, with a track 10 wide, which with its thumb is added in *track and
// *thumb.
static uint32_t barred_list(tree *t, uint32_t count, float left, float top, uint32_t *track, uint32_t *thumb) {
    uint32_t list = list_of(t, count, 100, left, top);
    *track = add(t, list, (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 10});
    *thumb = add(t, *track, (cog_ui_element){.flags = COG_UI_THUMB});
    return list;
}

// ---- a thumb is as much of its track as shows of the content
// Go's TestAThumbIsAsMuchOfItsTrackAsShowsOfTheContent: an area 100 by 100 whose content is a box 20 wide and of the
// case's height. Its "never less than its content lets it be" has a child of a least height in the thumb for Go's
// 9-slice of one, and its track "as thick as its picture" is AUTO, as Go's track with a picture was; a Go thumb with a
// picture and no width set filled its track across, as a cog thumb with no width set does.

typedef struct thumb_case {
    const char *name;
    float content;
    cog_insets padding;
    cog_ui_element track, thumb;
    cog_vec2 track_picture; // a picture in the track, 0 for none
    float thumb_child;      // the least height of a child of the thumb, 0 for none
    cog_rect track_rect, thumb_rect;
} thumb_case;

TEST(ui_scrollbar_has_a_thumb_as_much_of_its_track_as_shows_of_the_content) {
    const thumb_case cases[] = {
        {"half", 200, {0}, {.width = 10}, {0}, {0}, 0, {90, 0, 10, 100}, {90, 0, 10, 50}},
        {"a hair less than all", 101, {0}, {.width = 10}, {0}, {0}, 0, {90, 0, 10, 100}, {90, 0, 10, 100}},
        {"never less than the track is thick", 1e6f, {0}, {.width = 10, .padding = {.left = 2, .right = 2}}, {0},
         {0}, 0, {90, 0, 10, 100}, {92, 0, 6, 10}},
        {"never less than its minimum", 1e6f, {0}, {.width = 10}, {.min_height = 30, .max_height = 20}, {0}, 0,
         {90, 0, 10, 100}, {90, 0, 10, 30}},
        {"its minimum less than the track is thick", 1e6f, {0}, {.width = 10}, {.min_height = 4}, {0}, 0,
         {90, 0, 10, 100}, {90, 0, 10, 4}},
        {"its minimum a share of the track", 1e6f, {0}, {.width = 10, .padding = {.top = 20}},
         {.min_height_share = 0.25f}, {0}, 0, {90, 0, 10, 100}, {90, 20, 10, 20}},
        {"never less than what is inside it lets it be", 1e6f, {0}, {.width = 10}, {.flags = COG_UI_AUTO_HEIGHT},
         {0}, 24, {90, 0, 10, 100}, {90, 0, 10, 24}},
        {"no more than its maximum", 200, {0}, {.width = 10}, {.max_height = 7}, {0}, 0, {90, 0, 10, 100},
         {90, 0, 10, 7}},
        {"no more than the track", 200, {0}, {.width = 10}, {.min_height = 500}, {0}, 0, {90, 0, 10, 100},
         {90, 0, 10, 100}},
        {"within the track's padding, of what shows in the area's", 160, {30, 10, 30, 10},
         {.width = 10, .padding = {.top = 10, .right = 3, .bottom = 10, .left = 1}}, {0}, {0}, 0, {90, 0, 10, 100},
         {91, 10, 6, 40}},
        {"as thick as it is set", 200, {0}, {.width = 10}, {.width = 4}, {0}, 0, {90, 0, 10, 100}, {90, 0, 4, 50}},
        {"a track as thick as its picture", 200, {0},
         {.flags = COG_UI_AUTO_WIDTH, .padding = {.left = 1, .right = 1}}, {0}, {6, 300}, 0, {92, 0, 8, 100},
         {93, 0, 6, 50}},
        {"a track a share of the area", 200, {.left = 10, .right = 10}, {.width_share = 0.2f}, {0}, {0}, 0,
         {80, 0, 20, 100}, {80, 0, 20, 50}},
        {"a track within its limits", 200, {0}, {.width = 10, .min_width = 20}, {0}, {0}, 0, {80, 0, 20, 100},
         {80, 0, 20, 50}},
        {"a track and a thumb no thicker than their maximums", 200, {0}, {.width = 30, .max_width = 10},
         {.max_width = 4}, {0}, 0, {90, 0, 10, 100}, {90, 0, 4, 50}},
        {"whatever else is set", 200, {0},
         {.flags = COG_UI_FILL, .width = 10, .height = 30, .max_height = 40, .align_x = COG_UI_CENTER, .stretch_x = 1},
         {.flags = COG_UI_FILL, .height = 80, .aspect = 3, .align_y = COG_UI_END, .stretch_y = 1}, {0}, 0,
         {90, 0, 10, 100}, {90, 0, 10, 50}},
    };
    for (uint32_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        const thumb_case *test = &cases[c];
        tree t = {0};
        uint32_t area = add(&t, NONE,
                            (cog_ui_element){
                                .flags = COG_UI_SCROLL_Y, .width = 100, .height = 100, .padding = test->padding});
        add(&t, area, (cog_ui_element){.width = 20, .height = test->content});
        cog_ui_element track_element = test->track;
        track_element.flags |= COG_UI_TRACK_Y;
        uint32_t track = test->track_picture.x
                             ? add_image(&t, area, test->track_picture.x, test->track_picture.y, track_element)
                             : add(&t, area, track_element);
        cog_ui_element thumb_element = test->thumb;
        thumb_element.flags |= COG_UI_THUMB;
        uint32_t thumb = add(&t, track, thumb_element);
        if (test->thumb_child)
            add(&t, thumb, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .min_height = test->thumb_child});
        lay_out(&t);
        CHECK(!t.items[track].left_out);
        check_named(test->name, "track", test->track_rect, t.items[track].box.rect, __LINE__);
        check_named(test->name, "thumb", test->thumb_rect, t.items[thumb].box.rect, __LINE__);
    }
}

// ---- a bar along X lies at the bottom
// Go's TestAScrollbarAlongXLiesAtTheBottom: its track's wrapping text, two lines of 20, is a box 40 high.

TEST(ui_scrollbar_along_x_lies_at_the_bottom) {
    tree t = {0};
    uint32_t area = add(&t, NONE, (cog_ui_element){.flags = COG_UI_SCROLL_X, .width = 100, .height = 100});
    add(&t, area, (cog_ui_element){.width = 200, .height = 20});
    uint32_t track =
        add(&t, area, (cog_ui_element){.flags = COG_UI_TRACK_X | COG_UI_AUTO_HEIGHT, .padding = {1, 1, 1, 1}});
    add(&t, track, (cog_ui_element){.width = 30, .height = 40});
    uint32_t thumb = add(&t, track, (cog_ui_element){.flags = COG_UI_THUMB});
    lay_out(&t);
    check_rect((cog_rect){0, 58, 100, 42}, t.items[track].box.rect);
    check_rect((cog_rect){1, 59, 49, 40}, t.items[thumb].box.rect);
}

// ---- a bar keeps no ratio
// Go's TestAScrollbarKeepsNoRatio.

TEST(ui_scrollbar_keeps_no_ratio) {
    tree t = {0};
    uint32_t area =
        add(&t, NONE, (cog_ui_element){.flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y, .width = 100, .height = 100});
    add(&t, area, (cog_ui_element){.width = 200, .height = 200});
    uint32_t track_x = add_image(&t, area, 20, 5, (cog_ui_element){.flags = COG_UI_TRACK_X});
    uint32_t thumb_x = add_image(&t, track_x, 5, 20, (cog_ui_element){.flags = COG_UI_THUMB});
    uint32_t track_y = add_image(&t, area, 5, 20, (cog_ui_element){.flags = COG_UI_TRACK_Y});
    uint32_t thumb_y = add_image(&t, track_y, 20, 5, (cog_ui_element){.flags = COG_UI_THUMB});
    lay_out(&t);
    check_rect((cog_rect){0, 95, 95, 5}, t.items[track_x].box.rect);
    check_rect((cog_rect){0, 95, 48, 5}, t.items[thumb_x].box.rect);
    check_rect((cog_rect){95, 0, 5, 95}, t.items[track_y].box.rect);
    check_rect((cog_rect){95, 0, 5, 48}, t.items[thumb_y].box.rect);
}

// ---- what is inside a part is laid out in it
// Go's TestWhatIsInsideAPartIsLaidOutInIt: its spacer is an element stretching by 1.

TEST(ui_scrollbar_lays_out_what_is_inside_its_parts_in_them) {
    tree t = {0};
    uint32_t list = list_of(&t, 10, 100, 0, 0);
    uint32_t track = add(&t, list, (cog_ui_element){.flags = COG_UI_TRACK_Y, .layout = COG_UI_VERTICAL, .width = 10});
    add(&t, track, (cog_ui_element){.stretch_y = 1});
    uint32_t in_track = add(&t, track, (cog_ui_element){.width_share = 0.5f, .height_share = 0.1f});
    const cog_ui_element thumb_element = {
        .flags = COG_UI_THUMB, .align_x = COG_UI_CENTER, .align_y = COG_UI_END, .padding = {1, 1, 1, 1}};
    uint32_t thumb = add(&t, track, thumb_element);
    uint32_t in_thumb = add(&t, thumb, (cog_ui_element){.width_share = 0.5f, .height_share = 0.5f});
    t.items[list].scroll.y = 100;
    lay_out(&t);
    check_rect((cog_rect){40, 90, 5, 10}, t.items[in_track].box.rect);
    check_rect((cog_rect){43, 75, 4, 24}, t.items[in_thumb].box.rect);
}

// ---- a thumb is as far along its track as the area has scrolled
// Go's TestAThumbIsAsFarAlongItsTrackAsTheAreaHasScrolled.

TEST(ui_scrollbar_has_its_thumb_as_far_along_as_the_area_has_scrolled) {
    const float positions[] = {0, 40, 100, 500}, wants[] = {0, 20, 50, 50};
    for (uint32_t i = 0; i < 4; i++) {
        tree t = {0};
        uint32_t track, thumb;
        uint32_t list = barred_list(&t, 10, 5, 7, &track, &thumb);
        t.items[list].scroll.y = positions[i];
        lay_out(&t);
        check_rect((cog_rect){45, 7, 10, 100}, t.items[track].box.rect);
        check_rect((cog_rect){45, 7 + wants[i], 10, 50}, t.items[thumb].box.rect);
    }
}

// ---- each of two bars stops short of the other
// Go's TestEachOfTwoScrollbarsStopsShortOfTheOther, and its declareBarredCanvas.

static uint32_t barred_canvas(tree *t, float width, uint32_t parts[4]) {
    uint32_t area =
        add(t, NONE, (cog_ui_element){.flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y, .width = width, .height = 100});
    add(t, area, (cog_ui_element){.width = 200, .height = 200});
    parts[0] = add(t, area, (cog_ui_element){.flags = COG_UI_TRACK_X, .height = 10});
    parts[1] = add(t, parts[0], (cog_ui_element){.flags = COG_UI_THUMB});
    parts[2] = add(t, area, (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 10});
    parts[3] = add(t, parts[2], (cog_ui_element){.flags = COG_UI_THUMB});
    return area;
}

TEST(ui_scrollbar_stops_short_of_the_other_where_both_show) {
    tree t = {0};
    uint32_t parts[4];
    barred_canvas(&t, 100, parts);
    lay_out(&t);
    check_rect((cog_rect){0, 90, 90, 10}, t.items[parts[0]].box.rect);
    check_rect((cog_rect){0, 90, 45, 10}, t.items[parts[1]].box.rect);
    check_rect((cog_rect){90, 0, 10, 90}, t.items[parts[2]].box.rect);
    check_rect((cog_rect){90, 0, 10, 45}, t.items[parts[3]].box.rect);

    // But not of one that does not show.
    t = (tree){0};
    barred_canvas(&t, 300, parts);
    lay_out(&t);
    CHECK(t.items[parts[0]].left_out);
    check_rect((cog_rect){290, 0, 10, 100}, t.items[parts[2]].box.rect);

    // There may be no room left.
    t = (tree){0};
    barred_canvas(&t, 4, parts);
    lay_out(&t);
    check_rect((cog_rect){0, 90, 0, 10}, t.items[parts[0]].box.rect);
    check_rect((cog_rect){0, 90, 0, 10}, t.items[parts[1]].box.rect);
    check_rect((cog_rect){-6, 0, 10, 90}, t.items[parts[2]].box.rect);
}

// ---- a bar shows only while there is something to scroll
// Go's TestAScrollbarShowsOnlyWhileThereIsSomethingToScroll and TestAScrollbarGoesOnceThereIsNothingToScroll: left
// out of layout with no box, with what is inside it, and wholly clipped away, which the pointer hits nothing of, as
// pointer_tests.c shows of what is; its going with no reset is a layout of the same items again.

TEST(ui_scrollbar_shows_only_while_there_is_something_to_scroll) {
    for (uint32_t c = 0; c < 4; c++) {
        tree t = {0};
        uint32_t area;
        if (c == 0 || c == 3) {
            area = list_of(&t, c == 0 ? 5 : 10, 100, 0, 0);
        } else if (c == 1) {
            // No area.
            area = add(&t, NONE, (cog_ui_element){.width = 50, .height = 100});
            add(&t, area, (cog_ui_element){.width = 20, .height = 200});
        } else {
            // It scrolls along the other axis alone.
            area = add(&t, NONE, (cog_ui_element){.flags = COG_UI_SCROLL_X, .width = 50, .height = 100});
            add(&t, area, (cog_ui_element){.width = 200, .height = 200});
        }
        uint32_t track = add(&t, area, (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 10});
        uint32_t thumb = add(&t, track, (cog_ui_element){.flags = COG_UI_THUMB});
        uint32_t inside = add(&t, thumb, (cog_ui_element){.width = 5, .height = 5});
        if (c == 3) {
            lay_out(&t);
            CHECK(!t.items[track].left_out);
            t.elements[area].max_height = 300;
        }
        lay_out(&t);
        ui_clip(t.items);
        const uint32_t hidden[] = {track, thumb, inside};
        for (uint32_t i = 0; i < 3; i++) {
            CHECK(t.items[hidden[i]].left_out);
            check_rect((cog_rect){0}, t.items[hidden[i]].box.rect);
            CHECK(t.items[hidden[i]].clipped);
            CHECK_EQ_FLOAT(0, t.items[hidden[i]].clip.w * t.items[hidden[i]].clip.h, 0);
        }
    }
}

// ---- a bar sizes nothing
// Go's TestAScrollbarSizesNothing.

TEST(ui_scrollbar_sizes_nothing) {
    tree t = {0};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 800, .height = 600});
    uint32_t list = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE | COG_UI_SCROLL_Y,
                                                   .layout = COG_UI_VERTICAL,
                                                   .max_height = 100});
    uint32_t first = add(&t, list, (cog_ui_element){.width = 20, .height = 20});
    for (uint32_t i = 1; i < 10; i++) add(&t, list, (cog_ui_element){.width = 20, .height = 20});
    uint32_t track = add(&t, list, (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 300});
    add(&t, track, (cog_ui_element){.flags = COG_UI_THUMB, .width = 400});
    lay_out(&t);
    check_rect((cog_rect){0, 0, 20, 100}, t.items[list].box.rect);
    check_rect((cog_rect){0, 0, 20, 20}, t.items[first].box.rect);
    CHECK_EQ_FLOAT(100, t.items[list].range.y, 0);
}

// ---- a bar is cut to its area
// Go's TestAScrollbarIsDrawnOverTheContentAndCutToTheArea: the track reaches past the area, which cuts it, and what is
// inside it and the thumb back into it. cog draws in tree order, so a bar given after the content draws over it, which
// scene's own tests show of any element; Go drew the bars last whatever their order.

TEST(ui_scrollbar_is_cut_to_its_area) {
    tree t = {0};
    uint32_t area = add(&t, NONE, (cog_ui_element){.flags = COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .width = 50,
                                                   .height = 100});
    add(&t, area, (cog_ui_element){.width = 50, .height = 220});
    uint32_t track = add(&t, area, (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 60});
    uint32_t in_track = add(&t, track, (cog_ui_element){.width = 15, .height = 5});
    uint32_t thumb = add(&t, track, (cog_ui_element){.flags = COG_UI_THUMB});
    lay_out(&t);
    ui_clip(t.items);
    check_rect((cog_rect){-10, 0, 60, 100}, t.items[track].box.rect);
    CHECK(t.items[track].clipped);
    check_rect((cog_rect){0, 0, 50, 100}, t.items[track].clip);
    CHECK(t.items[in_track].clipped);
    check_rect((cog_rect){0, 0, 50, 100}, t.items[in_track].clip);
    CHECK(t.items[thumb].clipped);
}

// ---- a thumb lies on whole pixels
// Go's TestAThumbLiesOnWholePixels: at 1.5 pixels a unit, and its end reaches the track's at the area's end.

TEST(ui_scrollbar_lays_its_thumb_on_whole_pixels) {
    const float positions[] = {0, 13.37f, 33, 47, 1000};
    for (uint32_t i = 0; i < 5; i++) {
        tree t = {0};
        uint32_t list = list_of(&t, 7, 100, 0, 0);
        uint32_t track = add(&t, list, (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 7});
        uint32_t thumb = add(&t, track, (cog_ui_element){.flags = COG_UI_THUMB});
        t.items[list].scroll.y = positions[i];
        lay_out_at(&t, screen, 1.5f);
        cog_rect box = t.items[thumb].box.rect;
        const float lengths[] = {box.x, box.y, box.w, box.h};
        for (uint32_t l = 0; l < 4; l++) {
            float pixels = lengths[l] * 1.5f;
            CHECK_EQ_FLOAT(roundf(pixels), pixels, 0.001);
        }
        if (positions[i] == 1000) CHECK_EQ_FLOAT(100, box.y + box.h, 0.001);
    }
}

// ---- a free root's thumb is not rounded
// Go's TestAFloatingPointThumbIsNotRounded: a free root, which rounds nothing, for its tree of floating point
// positions.

TEST(ui_scrollbar_rounds_no_thumb_of_a_free_root) {
    tree t = {0};
    uint32_t area = add(&t, NONE, (cog_ui_element){.flags = COG_UI_SCROLL_Y, .width = 50, .height = 100});
    add(&t, area, (cog_ui_element){.width = 20, .height = 300});
    uint32_t track = add(&t, area, (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 5});
    uint32_t thumb = add(&t, track, (cog_ui_element){.flags = COG_UI_THUMB});
    t.items[area].scroll.y = 50;
    lay_out_at(&t, (cog_rect){0}, 0);
    check_rect((cog_rect){45, 50.0f / 3, 5, 100.0f / 3}, t.items[thumb].box.rect);
}

// ---- a bar is out of its area's lines and unmoved by its scroll
// Not Go's: a track among a vertical's children, given before them, takes no place in its line, and stays put as its
// area scrolls, which Go's bars, no children, never could.

TEST(ui_scrollbar_takes_no_place_in_its_areas_lines_and_stays_put_as_it_scrolls) {
    tree t = {0};
    uint32_t area = add(&t, NONE, (cog_ui_element){.flags = COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .width = 50,
                                                   .height = 100});
    uint32_t track = add(&t, area, (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 10, .height = 30});
    uint32_t row = add(&t, area, (cog_ui_element){.width = 50, .height = 300});
    t.items[area].scroll.y = 50;
    lay_out(&t);
    check_rect((cog_rect){0, -50, 50, 300}, t.items[row].box.rect);
    check_rect((cog_rect){40, 0, 10, 100}, t.items[track].box.rect);
    CHECK_EQ_FLOAT(200, t.items[area].range.y, 0);
}
