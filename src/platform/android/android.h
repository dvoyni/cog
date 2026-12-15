// What Android's files in platform/android/ offer each other.

#ifndef COG_PLATFORM_ANDROID_H
#define COG_PLATFORM_ANDROID_H

#include <android/native_activity.h>
#include <jni.h>

// The activity alive, NULL where none lives, as in a plain executable or between an onDestroy and the next onCreate,
// locked until cog_android_activity_unlock: Android's UI thread destroys it not meanwhile, nor swaps it for another.
// From any thread: run.c's.
ANativeActivity *cog_android_activity_lock(void);
void cog_android_activity_unlock(void);

// On the UI thread, as Android makes an activity, the activity's lock held: what the device calls keep for every
// activity, keep-awake, set on this one: device.c's.
void cog_android_device_take_activity(ANativeActivity *activity);

// The one place each device call reaches Android, on cog's main thread with the activity locked: the real calls,
// device.c's, unless a test puts stand-ins in place. cog_android_start_activity calls the activity's
// startActivity(intent), and cog_android_vibrate the vibrator's vibrate(VibrationEffect.createOneShot(milliseconds,
// amplitude)), amplitude from 1 to 255 or -1, Vibrator.DEFAULT_AMPLITUDE. Either may leave a Java exception pending,
// which the caller logs.
extern void (*cog_android_start_activity)(JNIEnv *env, jobject activity, jobject intent);
extern void (*cog_android_vibrate)(JNIEnv *env, jobject vibrator, jlong milliseconds, jint amplitude);

#endif
