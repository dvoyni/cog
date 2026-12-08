// The natives of host's Java class, which hostactivity_android.c holds.

#include <android/native_activity.h>

// hostRegisterActivityNatives registers the natives of host's Java class,
// loaded through the activity's class loader, since FindClass on Java's main
// thread looks through the system's, and does nothing when the APK holds no
// such class. The entry point calls it once in the process, at the first
// ANativeActivity_onCreate: the class, and so its natives, outlive every
// activity.
void hostRegisterActivityNatives(ANativeActivity* activity);
