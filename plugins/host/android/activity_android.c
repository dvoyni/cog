// Records the activity's state for AssetFS and DataPath, activity_android.go,
// as ../docs/design.md's "Android: assets and the data path" says. Every JNI
// call of the package is here.

#include <jni.h>
#include <stdlib.h>
#include <string.h>

#include <android/asset_manager_jni.h>

#include "activity_android.h"

AAssetManager* hostAndroidAssetManager;
char* hostAndroidAPKPath;
char* hostAndroidDataPath;

// callObjectMethod calls the object's method of that name and signature,
// which takes no argument, and answers what it returns, or NULL, clearing the
// exception, when the method is missing or throws.
static jobject callObjectMethod(JNIEnv* env, jobject object, const char* name, const char* signature) {
	jclass class = (*env)->GetObjectClass(env, object);
	jmethodID method = (*env)->GetMethodID(env, class, name, signature);
	(*env)->DeleteLocalRef(env, class);
	if (method == NULL) {
		(*env)->ExceptionClear(env);
		return NULL;
	}
	jobject result = (*env)->CallObjectMethod(env, object, method);
	if ((*env)->ExceptionCheck(env)) {
		(*env)->ExceptionClear(env);
		return NULL;
	}
	return result;
}

// copyJavaString answers a copy of the string in modified UTF-8, freed with
// free, and deletes its local reference, or NULL for a NULL string.
static char* copyJavaString(JNIEnv* env, jstring string) {
	if (string == NULL) {
		return NULL;
	}
	const char* chars = (*env)->GetStringUTFChars(env, string, NULL);
	char* copy = chars == NULL ? NULL : strdup(chars);
	if (chars != NULL) {
		(*env)->ReleaseStringUTFChars(env, string, chars);
	}
	(*env)->DeleteLocalRef(env, string);
	return copy;
}

// hostAndroidRecordActivity holds a global reference to the application
// context's Java AssetManager, not the activity's, so the asset manager
// outlives every activity Android makes again, and copies the APK's path,
// Context.getPackageCodePath, and the internal data path, which the activity
// frees as it goes. What it cannot read stays NULL.
void hostAndroidRecordActivity(ANativeActivity* activity) {
	JNIEnv* env = activity->env;
	jobject application = callObjectMethod(env, activity->clazz, "getApplicationContext", "()Landroid/content/Context;");
	jobject assets = NULL;
	if (application != NULL) {
		assets = callObjectMethod(env, application, "getAssets", "()Landroid/content/res/AssetManager;");
		(*env)->DeleteLocalRef(env, application);
	}
	if (assets != NULL) {
		jobject assetsReference = (*env)->NewGlobalRef(env, assets);
		(*env)->DeleteLocalRef(env, assets);
		hostAndroidAssetManager = AAssetManager_fromJava(env, assetsReference);
	}
	hostAndroidAPKPath = copyJavaString(env, callObjectMethod(env, activity->clazz, "getPackageCodePath", "()Ljava/lang/String;"));
	if (activity->internalDataPath != NULL) {
		hostAndroidDataPath = strdup(activity->internalDataPath);
	}
}
