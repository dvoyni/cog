// The natives of host's Java class, com.dvoyni.cog.HostActivity,
// redist/android/lib/HostActivity.java, as docs/design.md's "Android: the
// Java class" says: each copies what Java hands it into C storage and calls
// one Go export, on Java's main thread; and host's one call into the class,
// hostRequestOrientations.

#include <jni.h>
#include <stdint.h>

#include "_cgo_export.h"
#include "hostactivity_android.h"

// insetsChanged is HostActivity.insetsChanged: what covers the window's
// edges, in pixels, the display cutout's left, top, right and bottom insets,
// then the visible system bars', then the on-screen keyboard's, then the
// width and the height of the window they are for, zero where Android does
// not tell it.
static void insetsChanged(JNIEnv* env, jclass class, jintArray insets) {
	int32_t values[14];
	(*env)->GetIntArrayRegion(env, insets, 0, sizeof(values) / sizeof(values[0]), (jint*)values);
	hostRecordInsets(values);
}

// rotationChanged is HostActivity.rotationChanged: the display's rotation,
// one of Surface's ROTATION_ values, and whether the display is wider than
// tall at ROTATION_0.
static void rotationChanged(JNIEnv* env, jclass class, jint rotation, jboolean naturalLandscape) {
	hostRecordRotation(rotation, naturalLandscape);
}

// trimMemory is HostActivity.trimMemory: the level of a trim of memory
// Android asked, one of ComponentCallbacks2's TRIM_MEMORY_ levels.
static void trimMemory(JNIEnv* env, jclass class, jint level) {
	hostRecordTrimMemory(level);
}

void hostRegisterActivityNatives(ANativeActivity* activity) {
	static const JNINativeMethod natives[] = {
		{"insetsChanged", "([I)V", (void*)insetsChanged},
		{"trimMemory", "(I)V", (void*)trimMemory},
		{"rotationChanged", "(IZ)V", (void*)rotationChanged},
	};
	JNIEnv* env = activity->env;
	jclass activityClass = (*env)->GetObjectClass(env, activity->clazz);
	jmethodID getClassLoader = (*env)->GetMethodID(env, activityClass, "getClassLoader", "()Ljava/lang/ClassLoader;");
	jobject loader = (*env)->CallObjectMethod(env, activity->clazz, getClassLoader);
	jclass loaderClass = (*env)->GetObjectClass(env, loader);
	jmethodID loadClass = (*env)->GetMethodID(env, loaderClass, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
	jstring name = (*env)->NewStringUTF(env, "com.dvoyni.cog.HostActivity");
	jclass hostActivityClass = (*env)->CallObjectMethod(env, loader, loadClass, name);
	if ((*env)->ExceptionCheck(env)) {
		// An APK with no dex, whose activity is the framework's NativeActivity.
		(*env)->ExceptionClear(env);
	} else {
		(*env)->RegisterNatives(env, hostActivityClass, natives, sizeof(natives) / sizeof(natives[0]));
		(*env)->DeleteLocalRef(env, hostActivityClass);
	}
	(*env)->DeleteLocalRef(env, name);
	(*env)->DeleteLocalRef(env, loaderClass);
	(*env)->DeleteLocalRef(env, loader);
	(*env)->DeleteLocalRef(env, activityClass);
}

void hostRequestOrientations(ANativeActivity* activity, int32_t screenOrientation) {
	JavaVM* vm = activity->vm;
	JNIEnv* env;
	int attached = 0;
	if ((*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6) == JNI_EDETACHED) {
		if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) {
			return;
		}
		attached = 1;
	}
	jclass class = (*env)->GetObjectClass(env, activity->clazz);
	jmethodID method = (*env)->GetMethodID(env, class, "requestOrientations", "(I)V");
	(*env)->DeleteLocalRef(env, class);
	if (method == NULL) {
		// An activity that is the framework's NativeActivity.
		(*env)->ExceptionClear(env);
	} else {
		(*env)->CallVoidMethod(env, activity->clazz, method, (jint)screenOrientation);
		(*env)->ExceptionClear(env);
	}
	if (attached) {
		(*vm)->DetachCurrentThread(vm);
	}
}
