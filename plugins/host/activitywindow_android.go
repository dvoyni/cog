//go:build amd64 || arm64

package host

/*
#include <stdint.h>
#include <android/native_activity.h>
#include <android/native_window.h>
*/
import "C"

import (
	"fmt"
	"os"
	"sync/atomic"
	"time"
	"unsafe"

	"github.com/dvoyni/cog/kernel"
)

// releaseTimeout is how long onNativeWindowDestroyed waits for the release
// of the native window Android takes back, under Android's 5 s for a
// callback.
const releaseTimeout = 2 * time.Second

// activityWindow is the activity's native window as NativeActivity's
// callbacks, made on Java's main thread, tell of it, and which they append
// to receivedRecords for the pump. window, sizes, stopped and losses are
// Java's main thread's alone: the window host holds a reference to, nil
// until Android gives one and once it takes it back; its sizes, read from it
// and from the activity's configuration; whether the activity is stopped;
// and how many windows Android took back. released carries, from the
// kernel's main thread, the number of each loss whose window was released.
// logger is the kernel's logger host logs a release's timeout through, nil
// before any host plugin was made.
type activityWindow struct {
	window   *C.ANativeWindow
	sizes    androidSizes
	stopped  bool
	losses   uint64
	released chan uint64
	logger   atomic.Pointer[kernel.Logger]
}

// shownWindow is the activity's native window: one for the process, kept
// whichever plugin, if any, has a window open.
var shownWindow = activityWindow{released: make(chan uint64, 1)}

// acknowledgeRelease tells Java's main thread that the window of the loss
// numbered loss was released, dropping an acknowledgement it no longer
// waits for. Only the kernel's main thread calls it.
func (w *activityWindow) acknowledgeRelease(loss uint64) {
	select {
	case <-w.released:
	default:
	}
	w.released <- loss
}

// recordSizes records the window's sizes as the game sees them: zero, at the
// scale last read, while the activity is stopped or has no window.
func (w *activityWindow) recordSizes() {
	sizes := w.sizes
	if w.window == nil || w.stopped {
		sizes = androidSizes{scale: w.sizes.scale}
	}
	receivedRecords.Push(androidRecord{kind: androidRecordResize, sizes: sizes})
}

// awaitRelease waits until the loss numbered loss is acknowledged, dropping
// the acknowledgements of earlier ones, or main.main has returned, leaving
// no kernel to release it, or releaseTimeout has passed, when it logs that a
// surface still held the window, as logWarning logs.
func (w *activityWindow) awaitRelease(loss uint64) {
	timeout := time.NewTimer(releaseTimeout)
	defer timeout.Stop()
	for {
		select {
		case released := <-w.released:
			if released == loss {
				return
			}
		case <-endingProgram.returned:
			return
		case <-timeout.C:
			w.logWarning("host: Android took the activity's native window back while a surface still held it", "waited", releaseTimeout)
			return
		}
	}
}

// logWarning logs message with the value of key, through the kernel's logger
// host logs through, or to stderr before any host plugin was made.
func (w *activityWindow) logWarning(message, key string, value any) {
	if logger := w.logger.Load(); logger != nil {
		logger.LogWarn(message, key, value)
		return
	}
	fmt.Fprintf(os.Stderr, "%s: %s %v\n", message, key, value)
}

// hostNativeWindowCreated is NativeActivity's onNativeWindowCreated: it
// takes a reference to window and keeps window as the activity's, its sizes
// read, and records it and, unless the activity is stopped, its sizes.
//
//export hostNativeWindowCreated
func hostNativeWindowCreated(activity *C.ANativeActivity, window *C.ANativeWindow) {
	C.ANativeWindow_acquire(window)
	shownWindow.window = window
	shownWindow.sizes = readSizes(activity, window)
	receivedRecords.Push(androidRecord{kind: androidRecordWindowCreated, window: uintptr(unsafe.Pointer(window))})
	shownWindow.recordSizes()
}

// hostLoseNativeWindow is NativeActivity's onNativeWindowDestroyed: it
// forgets window, records the zero sizes and window's loss, and waits,
// holding no lock, until the kernel's main thread released it, or
// releaseTimeout has passed, when it logs that a surface still held it. Once
// it returns, Android may destroy window.
//
//export hostLoseNativeWindow
func hostLoseNativeWindow(_ *C.ANativeActivity, window *C.ANativeWindow) {
	shownWindow.window = nil
	shownWindow.losses++
	loss := shownWindow.losses
	shownWindow.recordSizes()
	receivedRecords.Push(androidRecord{kind: androidRecordWindowDestroyed, window: uintptr(unsafe.Pointer(window)), loss: loss})
	shownWindow.awaitRelease(loss)
}

// hostReadWindowSizes reads the sizes of the activity's native window again,
// as its size, its content rect or the activity's configuration changed: on
// NativeActivity's onNativeWindowResized, onContentRectChanged and
// onConfigurationChanged; and records them unless the activity is stopped.
// Without a window it does nothing.
//
//export hostReadWindowSizes
func hostReadWindowSizes(activity *C.ANativeActivity) {
	if shownWindow.window == nil {
		return
	}
	shownWindow.sizes = readSizes(activity, shownWindow.window)
	shownWindow.recordSizes()
}

// hostRecordActivityStop is NativeActivity's onStop: it records the zero sizes,
// then the suspend.
//
//export hostRecordActivityStop
func hostRecordActivityStop(*C.ANativeActivity) {
	shownWindow.stopped = true
	shownWindow.recordSizes()
	receivedRecords.Push(androidRecord{kind: androidRecordSuspended})
}

// hostRecordActivityStart is NativeActivity's onStart: after a stop, it records
// the resume, then the window's sizes. The first start, which no stop
// precedes, records nothing.
//
//export hostRecordActivityStart
func hostRecordActivityStart(*C.ANativeActivity) {
	if !shownWindow.stopped {
		return
	}
	shownWindow.stopped = false
	receivedRecords.Push(androidRecord{kind: androidRecordResumed})
	shownWindow.recordSizes()
}

// hostRecordFocus is NativeActivity's onWindowFocusChanged: it records the
// window's gain of the focus, or its loss where focused is 0.
//
//export hostRecordFocus
func hostRecordFocus(_ *C.ANativeActivity, focused C.int) {
	receivedRecords.Push(androidRecord{kind: androidRecordFocus, focused: focused != 0})
}

// trimMemoryBackground is Android's ComponentCallbacks2.TRIM_MEMORY_BACKGROUND,
// the lowest level of onTrimMemory that is low memory.
const trimMemoryBackground = 40

// hostRecordLowMemory is NativeActivity's onLowMemory: it records low memory.
//
//export hostRecordLowMemory
func hostRecordLowMemory(*C.ANativeActivity) {
	receivedRecords.Push(androidRecord{kind: androidRecordLowMemory})
}

// hostRecordTrimMemory is the activity's onTrimMemory, which NativeActivity
// does not forward and host's Java class does, through its trimMemory native,
// hostactivity_android.c: it records low memory at level
// TRIM_MEMORY_BACKGROUND and above. TRIM_MEMORY_UI_HIDDEN, below, is the
// suspend.
//
//export hostRecordTrimMemory
func hostRecordTrimMemory(level C.int32_t) {
	if level >= trimMemoryBackground {
		receivedRecords.Push(androidRecord{kind: androidRecordLowMemory})
	}
}
