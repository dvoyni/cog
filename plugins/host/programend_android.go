//go:build amd64 || arm64

package host

/*
#include <android/native_activity.h>

// hostEndLogs sends to logcat what the game printed and logcat_android.c's
// thread has not read yet, waiting a moment at most. It is
// logcat_android.c's.
void hostEndLogs(void);
*/
import "C"

import (
	"os"
	"sync/atomic"
	"time"
	"unsafe"
)

// programEnd is how the game's program and the activity end each other, as
// docs/design.md's "Android: the app's end" says: a channel closed as
// main.main returns, which an activity's onDestroy the game did not ask for
// waits on; and how long that onDestroy waits, as SessionEndTimeout. The
// activity host finishes as main.main returns is currentActivity's.
type programEnd struct {
	returned chan struct{}
	timeout  atomic.Int64
}

// endingProgram is the game's program's end: one for the process, as
// main.main runs once in it.
var endingProgram = programEnd{returned: make(chan struct{})}

// finishActivity tells that main.main returned, and finishes the activity
// alive, or the next one Android makes where none lives, so its onDestroy
// ends the process. The kernel's main thread calls it, as main.main returns
// there.
func (e *programEnd) finishActivity() {
	close(e.returned)
	currentActivity.finish()
}

// awaitReturn waits until main.main returns, or the timeout, zero meaning
// defaultSessionEndTimeout, has passed.
func (e *programEnd) awaitReturn() {
	timeout := time.Duration(e.timeout.Load())
	if timeout == 0 {
		timeout = defaultSessionEndTimeout
	}
	timer := time.NewTimer(timeout)
	defer timer.Stop()
	select {
	case <-e.returned:
	case <-timer.C:
	}
}

// defaultSessionEndTimeout is how long an activity's onDestroy the game did
// not ask for waits for main.main to return where Config.SessionEndTimeout is
// zero.
const defaultSessionEndTimeout = 5 * time.Second

// hostEndActivity is NativeActivity's onDestroy, finishing whether the
// activity's isFinishing() answered true. An activity finished as main.main
// returned, or once it has, ends the process with exit 0. One finishing that
// the game did not ask for, such as a swipe from the recent apps, records a
// forced close request and waits until main.main returns or
// Config.SessionEndTimeout has passed, then ends the process with exit 0. One
// not finishing, which Android makes again, is no end. Either way it is no
// longer the activity alive.
//
//export hostEndActivity
func hostEndActivity(activity *C.ANativeActivity, finishing C.bool) {
	currentActivity.end(uintptr(unsafe.Pointer(activity)), bool(finishing))
	if !finishing {
		return
	}
	select {
	case <-endingProgram.returned:
	default:
		receivedRecords.Push(androidRecord{kind: androidRecordCloseRequested})
		endingProgram.awaitReturn()
	}
	C.hostEndLogs()
	os.Exit(0)
}
