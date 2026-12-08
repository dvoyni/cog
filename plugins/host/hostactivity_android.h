// The natives of host's Java class, which hostactivity_android.c holds.

#include <stdint.h>

#include <android/native_activity.h>

// hostRegisterActivityNatives registers the natives of host's Java class,
// loaded through the activity's class loader, since FindClass on Java's main
// thread looks through the system's, and does nothing when the APK holds no
// such class. The entry point calls it once in the process, at the first
// ANativeActivity_onCreate: the class, and so its natives, outlive every
// activity.
void hostRegisterActivityNatives(ANativeActivity* activity);

// hostRequestOrientations asks activity's Java class to turn the activity
// only to screenOrientation, one of ActivityInfo's SCREEN_ORIENTATION_
// values, through its requestOrientations, which posts it to Java's main
// thread. It attaches the calling thread to the VM for the call where it is
// not, and does nothing where the activity is not host's Java class.
void hostRequestOrientations(ANativeActivity* activity, int32_t screenOrientation);
