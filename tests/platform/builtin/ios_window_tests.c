// iOS's window through platform's private header: the safe area the view's insets leave in pixels at its scale, and the
// orientations the view controller tells UIKit for each cog_orientation within those the bundle's Info.plist lists,
// the bundle's kept, with an error naming both, where they share none (architecture.md, Window). What UIKit does with
// them, the island's insets, the turn, its resize and the display, is checked by hand in a Simulator app, since a
// process xcrun simctl spawn runs opens no window.

#include "platform/builtin/platform.h"
#include "test.h"

#if TARGET_OS_IOS

static void check_safe_area(cog_rect expected, cog_rect area) {
    CHECK_EQ_FLOAT(expected.x, area.x, 0);
    CHECK_EQ_FLOAT(expected.y, area.y, 0);
    CHECK_EQ_FLOAT(expected.w, area.w, 0);
    CHECK_EQ_FLOAT(expected.h, area.h, 0);
}

TEST(ios_insets_at_scale_3_leave_a_portrait_iphones_safe_area_below_its_island_and_above_its_home_indicator) {
    // An iPhone 17's: 402×874 points, the island's inset 62 points and the home indicator's 34.
    cog_rect area = cog_ios_safe_area((cog_size){1206, 2622}, 3, (cog_insets){.top = 62, .bottom = 34});
    check_safe_area((cog_rect){0, 186, 1206, 2622 - 186 - 102}, area);
}

TEST(ios_insets_at_scale_3_leave_a_landscape_iphones_safe_area_without_both_sides_and_above_its_home_indicator) {
    cog_rect area = cog_ios_safe_area((cog_size){2622, 1206}, 3, (cog_insets){.left = 62, .right = 62, .bottom = 20});
    check_safe_area((cog_rect){186, 0, 2622 - 2 * 186, 1206 - 60}, area);
}

TEST(ios_insets_turn_into_whole_pixels_at_a_scale_that_is_not_whole_and_none_leave_the_whole_window) {
    // A third of a point at scale 3 is a pixel; at 2.608, a zoomed Plus iPhone's native scale, 20 points are 52.16.
    check_safe_area((cog_rect){142, 0, 1000 - 142, 500},
                    cog_ios_safe_area((cog_size){1000, 500}, 3, (cog_insets){.left = 142.0f / 3}));
    check_safe_area((cog_rect){0, 52, 1080, 1920 - 52},
                    cog_ios_safe_area((cog_size){1080, 1920}, 2.608f, (cog_insets){.top = 20}));
    check_safe_area((cog_rect){0, 0, 640, 480}, cog_ios_safe_area((cog_size){640, 480}, 2, (cog_insets){}));
}

// UIInterfaceOrientationMask's bits.
constexpr uint32_t portrait = 1 << 1, upside_down = 1 << 2, landscape_right = 1 << 3, landscape_left = 1 << 4;
constexpr uint32_t landscape = landscape_left | landscape_right;

TEST(ios_landscape_supports_both_landscape_sides_portrait_portrait_alone_and_any_every_orientation_the_bundle_lists) {
    uint32_t bundle = portrait | upside_down | landscape;
    CHECK_EQ_UINT(landscape, cog_ios_supported_orientations(COG_ORIENTATION_LANDSCAPE, bundle));
    CHECK_EQ_UINT(portrait, cog_ios_supported_orientations(COG_ORIENTATION_PORTRAIT, bundle));
    CHECK_EQ_UINT(bundle, cog_ios_supported_orientations(COG_ORIENTATION_ANY, bundle));
    CHECK_EQ_UINT(portrait | landscape_left, cog_ios_supported_orientations(COG_ORIENTATION_ANY, portrait | landscape_left));
}

TEST(ios_an_orientation_supports_only_those_of_its_sides_the_bundle_lists) {
    CHECK_EQ_UINT(landscape_right, cog_ios_supported_orientations(COG_ORIENTATION_LANDSCAPE, portrait | landscape_right));
    CHECK_EQ_UINT(portrait, cog_ios_supported_orientations(COG_ORIENTATION_PORTRAIT, portrait | upside_down));
}

TEST(ios_an_orientation_sharing_none_with_the_bundle_keeps_the_bundles_and_logs_an_error_naming_both) {
    EXPECT_ERROR("platform_api->set_window_orientation: landscape shares no orientation with the bundle's Info.plist, which "
                 "lists portrait, portrait upside down, so the window keeps the bundle's");
    EXPECT_ERROR("platform_api->set_window_orientation: portrait shares no orientation with the bundle's Info.plist, which "
                 "lists landscape left, landscape right, so the window keeps the bundle's");
    CHECK_EQ_UINT(portrait | upside_down, cog_ios_supported_orientations(COG_ORIENTATION_LANDSCAPE, portrait | upside_down));
    CHECK_EQ_UINT(landscape, cog_ios_supported_orientations(COG_ORIENTATION_PORTRAIT, landscape));
}

#endif
