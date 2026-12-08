// The entry point: NativeActivity loads the game's library and calls
// ANativeActivity_onCreate, which sets the activity's callbacks and, at its
// first call in the process, starts the game's main.main through
// hostStartProgram, entrypoint_android.go, as docs/design.md's "Android: the
// entry point and logs" says. Android never unloads the library, so a later
// call, for an activity the system made again, starts nothing. Before
// main.main starts, it records the activity's state in host's android
// subpackage, android/activity_android.c, which the subpackage's AssetFS and
// DataPath answer from.

#include <dlfcn.h>
#include <jni.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>

#include <android/log.h>
#include <android/native_activity.h>

#include "_cgo_export.h"
#include "android/activity_android.h"
#include "hostactivity_android.h"

// programStarted is set once main.main started: it runs once per process.
static int programStarted;

// callObjectMethod calls the object's method of that name and signature
// and answers what it returns, or NULL, clearing the exception, when the
// method is missing or throws.
static jobject callObjectMethod(JNIEnv* env, jobject object, const char* name, const char* signature, ...) {
	jclass class = (*env)->GetObjectClass(env, object);
	jmethodID method = (*env)->GetMethodID(env, class, name, signature);
	(*env)->DeleteLocalRef(env, class);
	if (method == NULL) {
		(*env)->ExceptionClear(env);
		return NULL;
	}
	va_list arguments;
	va_start(arguments, signature);
	jobject result = (*env)->CallObjectMethodV(env, object, method, arguments);
	va_end(arguments);
	if ((*env)->ExceptionCheck(env)) {
		(*env)->ExceptionClear(env);
		return NULL;
	}
	return result;
}

// copyJavaString answers a copy of the string's UTF-16 code units, its chars
// freed with free, and deletes its local reference. A NULL string answers
// empty text.
static javaText copyJavaString(JNIEnv* env, jstring string) {
	javaText text = {NULL, 0};
	if (string == NULL) {
		return text;
	}
	text.length = (*env)->GetStringLength(env, string);
	text.chars = malloc(text.length * sizeof(uint16_t));
	(*env)->GetStringRegion(env, string, 0, text.length, (jchar*)text.chars);
	(*env)->DeleteLocalRef(env, string);
	return text;
}

// readLaunchArguments answers the launch intent's string-array extra
// cog.args, its count in count, each text's chars and the array freed with
// free, or NULL with a count of zero when the intent has none.
static javaText* readLaunchArguments(JNIEnv* env, jobject activity, int32_t* count) {
	*count = 0;
	jobject intent = callObjectMethod(env, activity, "getIntent", "()Landroid/content/Intent;");
	if (intent == NULL) {
		return NULL;
	}
	jstring name = (*env)->NewStringUTF(env, "cog.args");
	jobjectArray array = callObjectMethod(env, intent, "getStringArrayExtra", "(Ljava/lang/String;)[Ljava/lang/String;", name);
	(*env)->DeleteLocalRef(env, name);
	(*env)->DeleteLocalRef(env, intent);
	if (array == NULL) {
		return NULL;
	}
	*count = (*env)->GetArrayLength(env, array);
	javaText* arguments = calloc(*count, sizeof(javaText));
	for (int32_t i = 0; i < *count; i++) {
		arguments[i] = copyJavaString(env, (*env)->GetObjectArrayElement(env, array, i));
	}
	(*env)->DeleteLocalRef(env, array);
	return arguments;
}

// readCacheFolder answers the absolute path of the activity's cache folder,
// Context.getCacheDir, or empty text when it has none.
static javaText readCacheFolder(JNIEnv* env, jobject activity) {
	jobject folder = callObjectMethod(env, activity, "getCacheDir", "()Ljava/io/File;");
	if (folder == NULL) {
		return (javaText){NULL, 0};
	}
	jstring path = callObjectMethod(env, folder, "getAbsolutePath", "()Ljava/lang/String;");
	(*env)->DeleteLocalRef(env, folder);
	return copyJavaString(env, path);
}

// readResizedWindowSizes is onNativeWindowResized: the window's sizes are
// read again, as hostReadWindowSizes, activitywindow_android.go, reads them.
static void readResizedWindowSizes(ANativeActivity* activity, ANativeWindow* window) {
	hostReadWindowSizes(activity);
}

// readContentWindowSizes is onContentRectChanged: the window's sizes are
// read again, the content rect aside, as hostReadWindowSizes reads them.
static void readContentWindowSizes(ANativeActivity* activity, const ARect* rect) {
	hostReadWindowSizes(activity);
}

// isActivityFinishing answers the activity's isFinishing(), or false, clearing
// the exception, when the method is missing or throws.
static jboolean isActivityFinishing(JNIEnv* env, jobject activity) {
	jclass class = (*env)->GetObjectClass(env, activity);
	jmethodID method = (*env)->GetMethodID(env, class, "isFinishing", "()Z");
	(*env)->DeleteLocalRef(env, class);
	if (method == NULL) {
		(*env)->ExceptionClear(env);
		return JNI_FALSE;
	}
	jboolean finishing = (*env)->CallBooleanMethod(env, activity, method);
	if ((*env)->ExceptionCheck(env)) {
		(*env)->ExceptionClear(env);
		return JNI_FALSE;
	}
	return finishing;
}

// changeConfiguration is onConfigurationChanged: the window's sizes are read
// again, as hostReadWindowSizes reads them, and the keys' labels, as a
// keyboard may have come or gone, by hostReloadKeyboardLabels,
// androidkeyboard_android.go.
static void changeConfiguration(ANativeActivity* activity) {
	hostReadWindowSizes(activity);
	hostReloadKeyboardLabels();
}

// endActivity is onDestroy: hostEndActivity, programend_android.go, is told
// whether the activity is finishing.
static void endActivity(ANativeActivity* activity) {
	hostEndActivity(activity, isActivityFinishing(activity->env, activity->clazz));
}

JNIEXPORT void ANativeActivity_onCreate(ANativeActivity* activity, void* savedState, size_t savedStateSize) {
	activity->callbacks->onStart = hostRecordActivityStart;
	activity->callbacks->onStop = hostRecordActivityStop;
	activity->callbacks->onNativeWindowCreated = hostNativeWindowCreated;
	activity->callbacks->onNativeWindowDestroyed = hostLoseNativeWindow;
	activity->callbacks->onNativeWindowResized = readResizedWindowSizes;
	activity->callbacks->onContentRectChanged = readContentWindowSizes;
	activity->callbacks->onConfigurationChanged = changeConfiguration;
	activity->callbacks->onWindowFocusChanged = hostRecordFocus;
	activity->callbacks->onLowMemory = hostRecordLowMemory;
	activity->callbacks->onDestroy = endActivity;
	hostKeepActivity(activity);
	activity->callbacks->onInputQueueCreated = hostInputQueueCreated;
	activity->callbacks->onInputQueueDestroyed = hostInputQueueDestroyed;
	if (programStarted) {
		return;
	}
	// In a c-shared library the runtime and every init have run as it
	// loaded, but not main.main, which the library lists as a symbol.
	void* mainPC = dlsym(RTLD_DEFAULT, "main.main");
	if (mainPC == NULL) {
		__android_log_write(ANDROID_LOG_FATAL, "CogLog", "the library has no main.main: build the game's main package with -buildmode=c-shared, as cogship does");
		abort();
	}
	programStarted = 1;
	JNIEnv* env = activity->env;
	hostAndroidRecordActivity(activity);
	hostRegisterActivityNatives(activity);
	int32_t argumentCount;
	javaText* arguments = readLaunchArguments(env, activity->clazz, &argumentCount);
	javaText cacheFolder = readCacheFolder(env, activity->clazz);
	hostStartProgram((uintptr_t)mainPC, arguments, argumentCount, cacheFolder);
	for (int32_t i = 0; i < argumentCount; i++) {
		free((void*)arguments[i].chars);
	}
	free(arguments);
	free((void*)cacheFolder.chars);
}
