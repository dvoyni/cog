//go:build amd64 || arm64

package host

/*
#include <android/native_activity.h>
#include <android/native_window.h>
*/
import "C"

import (
	"sync"
	"unsafe"
)

// activityWindow is what NativeActivity's callbacks, made on Java's main
// thread, tell of the activity's native window, for the pump on the kernel's
// main thread to read: the window, which host holds a reference to, nil
// until Android first gives one, and its sizes, read from it and from the
// activity's configuration. mutex guards the rest against the pump's reads.
type activityWindow struct {
	mutex  sync.Mutex
	window *C.ANativeWindow
	sizes  androidSizes
}

// shownWindow is the activity's native window: one for the process, kept
// whichever plugin, if any, has a window open.
var shownWindow activityWindow

// read answers the window w holds, as a native handle's Window, 0 for none,
// and its sizes, under its mutex.
func (w *activityWindow) read() (uintptr, androidSizes) {
	w.mutex.Lock()
	defer w.mutex.Unlock()
	return uintptr(unsafe.Pointer(w.window)), w.sizes
}

// hostNativeWindowCreated is NativeActivity's onNativeWindowCreated: it
// takes a reference to window, keeps window as the activity's, its sizes
// read, and lets go of the one held before. Only Java's main thread writes
// shownWindow, so it reads it there without the mutex, and holds the mutex
// only to write, never through a call to Android.
//
//export hostNativeWindowCreated
func hostNativeWindowCreated(activity *C.ANativeActivity, window *C.ANativeWindow) {
	C.ANativeWindow_acquire(window)
	sizes := readSizes(activity, window)
	held := shownWindow.window
	shownWindow.mutex.Lock()
	shownWindow.window = window
	shownWindow.sizes = sizes
	shownWindow.mutex.Unlock()
	if held != nil {
		C.ANativeWindow_release(held)
	}
}

// hostReadWindowSizes reads the sizes of the activity's native window again,
// as its size, its content rect or the activity's configuration changed: on
// NativeActivity's onNativeWindowResized, onContentRectChanged and
// onConfigurationChanged. Before the first window it does nothing. It reads
// shownWindow's window without the mutex, as hostNativeWindowCreated does.
//
//export hostReadWindowSizes
func hostReadWindowSizes(activity *C.ANativeActivity) {
	if shownWindow.window == nil {
		return
	}
	sizes := readSizes(activity, shownWindow.window)
	shownWindow.mutex.Lock()
	shownWindow.sizes = sizes
	shownWindow.mutex.Unlock()
}
