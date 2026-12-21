// CogActivity outside an app: a plain executable, as run through adb shell, has no activity, so nothing binds the
// class and no call into it is made (architecture.md, Platform code). What an app does, binding it once and calling it
// from any thread while it lives, is checked by hand in an APK, since adb shell runs no activity.

#include "platform/builtin/platform.h"
#include "test.h"

#if defined(__ANDROID__)

static void count_call(JNIEnv *, jobject, void *payload) {
    (*(int *)payload)++;
}

TEST(outside_an_app_cog_activity_is_never_bound_and_no_call_reaches_it) {
    CHECK(!cog_android_is_app());
    CHECK_EQ_UINT(0, cog_android_natives_registration_count());
    int calls = 0;
    CHECK(!cog_android_call_activity(count_call, &calls));
    CHECK_EQ_INT(0, calls);
}

#endif
