//go:build cgo

package gogpu

/*
#include <jni.h>
#include <stdint.h>

// The answers of startViewActivity.
enum { urlOpened, urlTakenByNothing, urlRefused, urlNoJavaVM };

// refuseURL clears the exception a failed JNI call left, and answers
// urlRefused.
static int refuseURL(JNIEnv* env) {
	(*env)->ExceptionClear(env);
	return urlRefused;
}

// startView starts an activity on new Intent(Intent.ACTION_VIEW,
// Uri.parse(url)) from activity, url being urlLength UTF-16 units.
static int startView(JNIEnv* env, jobject activity, const jchar* url, jsize urlLength) {
	jclass uriClass = (*env)->FindClass(env, "android/net/Uri");
	if (uriClass == NULL) return refuseURL(env);
	jmethodID parse = (*env)->GetStaticMethodID(env, uriClass, "parse", "(Ljava/lang/String;)Landroid/net/Uri;");
	if (parse == NULL) return refuseURL(env);
	jstring text = (*env)->NewString(env, url, urlLength);
	if (text == NULL) return refuseURL(env);
	jobject uri = (*env)->CallStaticObjectMethod(env, uriClass, parse, text);
	if ((*env)->ExceptionCheck(env)) return refuseURL(env);
	jclass intentClass = (*env)->FindClass(env, "android/content/Intent");
	if (intentClass == NULL) return refuseURL(env);
	jmethodID newIntent = (*env)->GetMethodID(env, intentClass, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
	if (newIntent == NULL) return refuseURL(env);
	jstring action = (*env)->NewStringUTF(env, "android.intent.action.VIEW");
	if (action == NULL) return refuseURL(env);
	jobject intent = (*env)->NewObject(env, intentClass, newIntent, action, uri);
	if (intent == NULL) return refuseURL(env);
	jclass activityClass = (*env)->GetObjectClass(env, activity);
	jmethodID startActivity = (*env)->GetMethodID(env, activityClass, "startActivity", "(Landroid/content/Intent;)V");
	if (startActivity == NULL) return refuseURL(env);
	(*env)->CallVoidMethod(env, activity, startActivity, intent);
	if (!(*env)->ExceptionCheck(env)) return urlOpened;
	jthrowable thrown = (*env)->ExceptionOccurred(env);
	(*env)->ExceptionClear(env);
	jclass notFound = (*env)->FindClass(env, "android/content/ActivityNotFoundException");
	if (notFound == NULL) return refuseURL(env);
	return (*env)->IsInstanceOf(env, thrown, notFound) ? urlTakenByNothing : urlRefused;
}

// startViewActivity attaches the calling thread to javaVM when it is not,
// starts the view of url there from activity, a jobject, and answers how it
// went, every reference it made freed.
static int startViewActivity(uintptr_t javaVM, uintptr_t activity, const jchar* url, jsize urlLength) {
	JavaVM* vm = (JavaVM*)javaVM;
	JNIEnv* env = NULL;
	int attached = 0;
	jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
	if (status == JNI_EDETACHED) {
		if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return urlNoJavaVM;
		attached = 1;
	} else if (status != JNI_OK) {
		return urlNoJavaVM;
	}
	int result = urlRefused;
	if ((*env)->PushLocalFrame(env, 16) == JNI_OK) {
		result = startView(env, (jobject)activity, url, urlLength);
		(*env)->PopLocalFrame(env, NULL);
	} else {
		(*env)->ExceptionClear(env);
	}
	if (attached) (*vm)->DetachCurrentThread(vm);
	return result;
}
*/
import "C"

import (
	"errors"
	"fmt"
	"unicode/utf16"
	"unsafe"

	host "github.com/dvoyni/gogpu"
)

// errNoActivity is what Open answers while no activity lives: before the
// first is created, and from an activity's destruction to its recreation.
var errNoActivity = errors.New("gogpu: no Android activity lives to open a URL from")

// errNoJavaVM is what Open answers when its thread could not reach the Java
// VM.
var errNoJavaVM = errors.New("gogpu: the thread could not reach the Java VM to open a URL")

// urlOpener is the plugin's platform.URLSocket on Android, built with cgo
// alone: it starts an activity on an Intent.ACTION_VIEW of the URL from the
// fork's current activity, through JNI. It shares nothing with the plugin, so
// it holds no reference to it.
type urlOpener struct{}

// Open starts the browser or the app that takes url, from any goroutine. It
// answers an error when no app takes it, when Android refuses to start one,
// and errNoActivity while no activity lives.
func (urlOpener) Open(url string) error {
	activity, ok := host.CurrentAndroidActivity()
	if !ok {
		return errNoActivity
	}
	urlUnits := utf16.Encode([]rune(url))
	var firstUnit *C.jchar
	if len(urlUnits) > 0 {
		firstUnit = (*C.jchar)(unsafe.Pointer(&urlUnits[0]))
	}
	switch C.startViewActivity(C.uintptr_t(activity.JavaVM), C.uintptr_t(activity.JavaObject), firstUnit, C.jsize(len(urlUnits))) {
	case C.urlOpened:
		return nil
	case C.urlTakenByNothing:
		return fmt.Errorf("gogpu: no app on the device opens %q", url)
	case C.urlNoJavaVM:
		return errNoJavaVM
	default:
		return fmt.Errorf("gogpu: Android refused to start an activity for %q", url)
	}
}
