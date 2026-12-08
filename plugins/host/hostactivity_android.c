// The natives of host's Java class, com.dvoyni.cog.HostActivity,
// redist/android/lib/HostActivity.java, as docs/design.md's "Android: the
// Java class" says: each copies what Java hands it into C storage and calls
// one Go export, on Java's main thread. And host's calls into the class,
// from any thread.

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

// textEdited is HostActivity.textEdited: the on-screen keyboard deleted
// that many characters from the end of the hidden field's text host was last
// told, then appended inserted, UTF-8.
static void textEdited(JNIEnv* env, jclass class, jint deleted, jbyteArray inserted) {
	jsize length = (*env)->GetArrayLength(env, inserted);
	jbyte* bytes = (*env)->GetByteArrayElements(env, inserted, NULL);
	hostRecordTextEdit(deleted, (char*)bytes, length);
	(*env)->ReleaseByteArrayElements(env, inserted, bytes, JNI_ABORT);
}

// showKeyboard and hideKeyboard are HostActivity's methods of those names,
// which hostRegisterActivityNatives finds, NULL where the APK holds no such
// class.
static jmethodID showKeyboard;

static jmethodID hideKeyboard;

void hostRegisterActivityNatives(ANativeActivity* activity) {
	static const JNINativeMethod natives[] = {
		{"insetsChanged", "([I)V", (void*)insetsChanged},
		{"textEdited", "(I[B)V", (void*)textEdited},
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
		showKeyboard = (*env)->GetMethodID(env, hostActivityClass, "showKeyboard", "()V");
		hideKeyboard = (*env)->GetMethodID(env, hostActivityClass, "hideKeyboard", "()V");
		(*env)->DeleteLocalRef(env, hostActivityClass);
	}
	(*env)->DeleteLocalRef(env, name);
	(*env)->DeleteLocalRef(env, loaderClass);
	(*env)->DeleteLocalRef(env, loader);
	(*env)->DeleteLocalRef(env, activityClass);
}

bool hostSetKeyboardShown(ANativeActivity* activity, bool shown) {
	jmethodID method = shown ? showKeyboard : hideKeyboard;
	if (method == NULL) {
		return false;
	}
	JavaVM* vm = activity->vm;
	JNIEnv* env;
	jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
	bool attached = status == JNI_EDETACHED;
	if (attached) {
		status = (*vm)->AttachCurrentThread(vm, &env, NULL);
	}
	if (status != JNI_OK) {
		return false;
	}
	(*env)->CallVoidMethod(env, activity->clazz, method);
	bool called = !(*env)->ExceptionCheck(env);
	(*env)->ExceptionClear(env);
	if (attached) {
		(*vm)->DetachCurrentThread(vm);
	}
	return called;
}
