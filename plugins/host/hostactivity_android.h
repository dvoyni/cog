// The natives of host's Java class, and host's calls into it, which
// hostactivity_android.c holds.

#ifndef HOST_HOSTACTIVITY_ANDROID_H
#define HOST_HOSTACTIVITY_ANDROID_H

#include <stdbool.h>
#include <stdint.h>

#include <jni.h>
#include <android/native_activity.h>

// hostRegisterActivityNatives keeps the activity's Java VM and registers the
// natives of host's Java class, loaded through the activity's class loader,
// since FindClass on Java's main thread looks through the system's, finding
// the methods host calls, and registers nothing when the APK holds no such
// class. The entry point calls it once in the process, at the first
// ANativeActivity_onCreate: the VM, the class, and so its natives and method
// IDs, outlive every activity.
void hostRegisterActivityNatives(ANativeActivity* activity);

// hostNewActivityReference answers a new global reference to the activity's
// Java object, host's own, which host's calls below are made on. Java's main
// thread calls it, at the activity's ANativeActivity_onCreate.
jobject hostNewActivityReference(ANativeActivity* activity);

// hostDeleteActivityReference deletes host's global reference to an
// activity's Java object. Java's main thread calls it.
void hostDeleteActivityReference(jobject activity);

// hostURLOpening is how hostOpenURL ends.
typedef enum {
	// hostURLOpened: an app took the URL.
	hostURLOpened,
	// hostURLNotTaken: no app takes it, as an ActivityNotFoundException says.
	hostURLNotTaken,
	// hostURLFailed: Java threw another exception, which went to logcat, or
	// the thread could not attach to Java's VM.
	hostURLFailed,
	// hostURLUnsupported: the APK holds no host Java class to open it.
	hostURLUnsupported,
} hostURLOpening;

// hostOpenURL opens the URL of those UTF-16 code units through the activity's
// HostActivity.openURL, activity host's global reference to it, on the
// calling thread, attaching it to Java's VM for the call where it is not. The
// activity must stay alive through the call.
hostURLOpening hostOpenURL(jobject activity, const uint16_t* url, int32_t length);

// hostSetKeyboardShown calls the activity's HostActivity.showKeyboard, where
// shown is true, or hideKeyboard, which post to Java's main thread, activity
// host's global reference to it, from any thread, attaching it to the Java
// VM for the call where it is not, and answers whether it called it: false
// where the APK holds no such class, its activity the framework's
// NativeActivity.
bool hostSetKeyboardShown(jobject activity, bool shown);

// hostRequestOrientations asks activity's Java class to turn the activity
// only to screenOrientation, one of ActivityInfo's SCREEN_ORIENTATION_
// values, through its requestOrientations, which posts it to Java's main
// thread, activity host's global reference to it. It attaches the calling
// thread to the VM for the call where it is not, and does nothing where the
// APK holds no such class.
void hostRequestOrientations(jobject activity, int32_t screenOrientation);

#endif
