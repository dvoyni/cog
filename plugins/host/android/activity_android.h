// The activity's state, which activity_android.c records and the package's
// Go files read.

#include <android/asset_manager.h>
#include <android/native_activity.h>

// hostAndroidAssetManager is the asset manager of the Java AssetManager the
// package holds a JNI global reference to, NULL until recorded.
extern AAssetManager* hostAndroidAssetManager;

// hostAndroidAPKPath is the APK's absolute path, NULL until recorded.
extern char* hostAndroidAPKPath;

// hostAndroidDataPath is the app's internal data path, NULL until recorded.
extern char* hostAndroidDataPath;

// hostAndroidRecordActivity records the activity's state. host's entry point
// calls it at the first ANativeActivity_onCreate in the process, on Java's
// main thread, before the game's main.main starts.
void hostAndroidRecordActivity(ANativeActivity* activity);
