//go:build amd64 || arm64

package host

/*
#include <android/window.h>

#include "hostactivity_android.h"
*/
import "C"

import (
	"errors"
	"fmt"
	"unicode/utf16"
	"unsafe"
)

// nativeActivity is an activity NativeActivity made, as host calls it: the
// ANativeActivity it finishes, and host's own global reference to its Java
// object, host's Java class, which its JNI calls are made on.
type nativeActivity struct {
	activity *C.ANativeActivity
	java     C.jobject
}

// finish asks Android to finish the activity.
func (a nativeActivity) finish() {
	C.ANativeActivity_finish(a.activity)
}

// openURL opens url with the app that takes it through the Java class's
// openURL, Intent.ACTION_VIEW, on the calling thread, and answers an error
// where no app takes it or Java throws, which logcat tells, and
// errors.ErrUnsupported in an APK with no host Java class.
func (a nativeActivity) openURL(url string) error {
	codeUnits := utf16.Encode([]rune(url))
	switch C.hostOpenURL(a.java, (*C.uint16_t)(unsafe.SliceData(codeUnits)), C.int32_t(len(codeUnits))) {
	case C.hostURLOpened:
		return nil
	case C.hostURLNotTaken:
		return fmt.Errorf("host: no app opens %s", url)
	case C.hostURLUnsupported:
		return errors.ErrUnsupported
	default:
		return fmt.Errorf("host: Android could not open %s, as logcat says", url)
	}
}

// setKeyboardShown calls the Java class's showKeyboard, where shown is true,
// or hideKeyboard, which post to Java's main thread, and answers whether it
// called it: false in an APK with no host Java class.
func (a nativeActivity) setKeyboardShown(shown bool) bool {
	return bool(C.hostSetKeyboardShown(a.java, C.bool(shown)))
}

// requestOrientations calls the Java class's requestOrientations, which
// posts setRequestedOrientation(screenOrientation) to Java's main thread.
func (a nativeActivity) requestOrientations(screenOrientation int32) {
	C.hostRequestOrientations(a.java, C.int32_t(screenOrientation))
}

// setScreenKeptOn adds FLAG_KEEP_SCREEN_ON to the activity's window, where
// keptOn is true, or clears it, through ANativeActivity_setWindowFlags, which
// posts the change to Java's main thread from any thread.
func (a nativeActivity) setScreenKeptOn(keptOn bool) {
	if keptOn {
		C.ANativeActivity_setWindowFlags(a.activity, C.AWINDOW_FLAG_KEEP_SCREEN_ON, 0)
	} else {
		C.ANativeActivity_setWindowFlags(a.activity, 0, C.AWINDOW_FLAG_KEEP_SCREEN_ON)
	}
}

// deleteReference deletes host's global reference to the activity's Java object.
// Java's main thread calls it.
func (a nativeActivity) deleteReference() {
	C.hostDeleteActivityReference(a.java)
}
