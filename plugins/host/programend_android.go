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
	"sync"
	"sync/atomic"
	"time"
)

// programEnd is how the game's program and the activity end each other, as
// docs/design.md's "Android: the app's end" says: the activity alive, which
// host finishes as main.main returns, under mutex; a channel closed as
// main.main returns, which an activity's onDestroy the game did not ask for
// waits on; and how long that onDestroy waits, as SessionEndTimeout.
type programEnd struct {
	mutex    sync.Mutex
	activity *C.ANativeActivity
	returned chan struct{}
	timeout  atomic.Int64
}

// endingProgram is the game's program's end: one for the process, as
// main.main runs once in it.
var endingProgram = programEnd{returned: make(chan struct{})}

// finishActivity tells that main.main returned, and finishes the activity
// alive, if any, so its onDestroy ends the process. The kernel's main thread
// calls it, as main.main returns there.
func (e *programEnd) finishActivity() {
	close(e.returned)
	e.mutex.Lock()
	defer e.mutex.Unlock()
	if e.activity == nil {
		return
	}
	C.ANativeActivity_finish(e.activity)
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

// hostKeepActivity is called at every ANativeActivity_onCreate: activity is
// the one alive, which host finishes as main.main returns.
//
//export hostKeepActivity
func hostKeepActivity(activity *C.ANativeActivity) {
	endingProgram.mutex.Lock()
	defer endingProgram.mutex.Unlock()
	endingProgram.activity = activity
}

// hostEndActivity is NativeActivity's onDestroy, finishing whether the
// activity's isFinishing() answered true. An activity finished as main.main
// returned, or once it has, ends the process with exit 0. One finishing that
// the game did not ask for, such as a swipe from the recent apps, records a
// forced close request and waits until main.main returns or
// Config.SessionEndTimeout has passed, then ends the process with exit 0. One
// not finishing, which Android makes again, is no end.
//
//export hostEndActivity
func hostEndActivity(activity *C.ANativeActivity, finishing C.bool) {
	endingProgram.mutex.Lock()
	if endingProgram.activity == activity {
		endingProgram.activity = nil
	}
	endingProgram.mutex.Unlock()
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
