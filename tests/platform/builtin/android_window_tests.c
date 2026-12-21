// Android's window settings through the platform's private header: the ActivityInfo orientation each cog_orientation
// asks for, and the calls fullscreen makes at each API level, with API 29's View flags (architecture.md, Window).
// What the calls do in an app, the turn, the bars hidden and shown, and the display's size, refresh rate and density
// read through JNI, is checked by hand in an APK, since adb shell runs no activity.

#include "platform/builtin/platform.h"
#include "test.h"

#if defined(__ANDROID__)

TEST(each_orientation_asks_for_its_user_orientation_within_the_players_rotation_lock) {
    // ActivityInfo's SCREEN_ORIENTATION_FULL_USER, _USER_LANDSCAPE and _USER_PORTRAIT.
    CHECK_EQ_INT(13, cog_android_screen_orientation(COG_ORIENTATION_ANY));
    CHECK_EQ_INT(11, cog_android_screen_orientation(COG_ORIENTATION_LANDSCAPE));
    CHECK_EQ_INT(12, cog_android_screen_orientation(COG_ORIENTATION_PORTRAIT));
}

TEST(fullscreen_goes_through_the_insets_controller_from_api_30_and_the_immersive_sticky_flags_at_api_29) {
    CHECK_EQ_INT(COG_ANDROID_FULLSCREEN_IMMERSIVE_FLAGS, cog_android_fullscreen_calls_at(29));
    CHECK_EQ_INT(COG_ANDROID_FULLSCREEN_INSETS_CONTROLLER, cog_android_fullscreen_calls_at(30));
    CHECK_EQ_INT(COG_ANDROID_FULLSCREEN_INSETS_CONTROLLER, cog_android_fullscreen_calls_at(35));
}

TEST(api_29s_fullscreen_flags_hide_both_bars_sticky_with_a_stable_layout_and_none_show_them) {
    // View's SYSTEM_UI_FLAG_ IMMERSIVE_STICKY, LAYOUT_FULLSCREEN, LAYOUT_HIDE_NAVIGATION, LAYOUT_STABLE, FULLSCREEN and
    // HIDE_NAVIGATION.
    CHECK_EQ_INT(0x1000 | 0x400 | 0x200 | 0x100 | 0x4 | 0x2, cog_android_system_ui_flags(true));
    CHECK_EQ_INT(0, cog_android_system_ui_flags(false));
}

#endif
