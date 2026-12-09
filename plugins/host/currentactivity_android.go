//go:build amd64 || arm64

package host

/*
#include "hostactivity_android.h"
*/
import "C"

import (
	"sync"
	"unsafe"
)

// currentActivityState is the activity alive, which Android may destroy and
// make again while the process lives, as docs/design.md's "Android: an
// activity made again" says, under mutex: the kernel's threads call it, and
// Java's main thread swaps it. aliveActivity is nil while none lives, and
// aliveActivityID is its ANativeActivity's address. A finish and the URLs to
// open asked while none lives are held for the next, in finishHeld and
// heldURLs; the requests host made, the on-screen keyboard shown and the
// screen orientation asked, zero for none, are kept for every activity, made
// again on one Android made again; and screenKeptOn is whether host keeps the
// screen on, every activity made keeping it on while it is.
type currentActivityState struct {
	mutex             sync.Mutex
	aliveActivity     javaActivity
	aliveActivityID   uintptr
	finishHeld        bool
	heldURLs          []string
	keyboardShown     bool
	screenOrientation int32
	screenKeptOn      bool
}

// currentActivity is the activity alive: one for the process, as the
// library is never unloaded.
var currentActivity currentActivityState

// finish finishes the activity alive, or, while none lives, the next one as
// Android makes it.
func (s *currentActivityState) finish() {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	if s.aliveActivity == nil {
		s.finishHeld = true
		return
	}
	s.aliveActivity.finish()
}

// openURL opens url through the activity alive, as javaActivity's openURL
// answers, or, while none lives, holds it for the next one as Android makes
// it, answering nil: the call waits for no activity.
func (s *currentActivityState) openURL(url string) error {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	if s.aliveActivity == nil {
		s.heldURLs = append(s.heldURLs, url)
		return nil
	}
	return s.aliveActivity.openURL(url)
}

// setKeyboardShown keeps whether the on-screen keyboard is shown, for every
// activity, shows or hides it over the activity alive, and answers whether it
// asked: true while none lives, the next activity showing it.
func (s *currentActivityState) setKeyboardShown(shown bool) bool {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	s.keyboardShown = shown
	if s.aliveActivity == nil {
		return true
	}
	return s.aliveActivity.setKeyboardShown(shown)
}

// requestOrientations keeps screenOrientation, one of ActivityInfo's
// SCREEN_ORIENTATION_ values, as the one asked of every activity, and asks it
// of the activity alive, if any.
func (s *currentActivityState) requestOrientations(screenOrientation int32) {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	s.screenOrientation = screenOrientation
	if s.aliveActivity != nil {
		s.aliveActivity.requestOrientations(screenOrientation)
	}
}

// setScreenKeptOn keeps whether host keeps the screen on, for every activity
// made after, and keeps the activity alive's screen on, where keptOn is
// true, or lets it sleep, unless it does already.
func (s *currentActivityState) setScreenKeptOn(keptOn bool) {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	if keptOn == s.screenKeptOn {
		return
	}
	s.screenKeptOn = keptOn
	if s.aliveActivity != nil {
		s.aliveActivity.setScreenKeptOn(keptOn)
	}
}

// repeatRequests makes the requests host made again of the activity alive,
// if any: the on-screen keyboard shown and the orientations asked. The pump
// calls it as it decodes an activity Android made again.
func (s *currentActivityState) repeatRequests() {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	if s.aliveActivity == nil {
		return
	}
	if s.keyboardShown {
		s.aliveActivity.setKeyboardShown(true)
	}
	if s.screenOrientation != 0 {
		s.aliveActivity.requestOrientations(s.screenOrientation)
	}
}

// keep makes activity, whose ANativeActivity is at id, the one alive,
// deleting the reference to one still alive, keeps its screen on while host
// keeps the screen on, and makes on it the finish and the URLs held,
// logging each URL it cannot open; then it records the activity made, for the
// pump to make host's requests again on it, which asks nothing of the first,
// made before the game runs. Java's main thread calls it, at the activity's
// ANativeActivity_onCreate.
func (s *currentActivityState) keep(id uintptr, activity javaActivity) {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	if s.aliveActivity != nil {
		s.aliveActivity.deleteReference()
	}
	s.aliveActivity = activity
	s.aliveActivityID = id
	if s.screenKeptOn {
		activity.setScreenKeptOn(true)
	}
	for _, url := range s.heldURLs {
		if err := activity.openURL(url); err != nil {
			shownWindow.logWarning("host: opening a URL asked while no activity lived", "error", err)
		}
	}
	s.heldURLs = nil
	if s.finishHeld {
		s.finishHeld = false
		activity.finish()
	}
	receivedRecords.Push(androidRecord{kind: androidRecordActivityCreated})
}

// end forgets the activity whose ANativeActivity is at id, if it is the one
// alive, deleting the reference to it. Where it is not finishing, as Android makes it again,
// it records its end, for the pump. Java's main thread calls it, at the
// activity's onDestroy.
func (s *currentActivityState) end(id uintptr, finishing bool) {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	if s.aliveActivityID != id {
		return
	}
	s.aliveActivity.deleteReference()
	s.aliveActivity = nil
	s.aliveActivityID = 0
	if !finishing {
		receivedRecords.Push(androidRecord{kind: androidRecordActivityDestroyed})
	}
}

// javaActivity is an activity as host calls it: nativeActivity, an activity
// NativeActivity made.
type javaActivity interface {
	// finish asks Android to finish the activity.
	finish()
	// openURL opens url with the app that takes it, and answers an error
	// where none takes it or Android fails to.
	openURL(url string) error
	// setKeyboardShown shows the on-screen keyboard over the activity, where
	// shown is true, or hides it, and answers whether it asked.
	setKeyboardShown(shown bool) bool
	// requestOrientations asks Android to turn the activity only to
	// screenOrientation, one of ActivityInfo's SCREEN_ORIENTATION_ values.
	requestOrientations(screenOrientation int32)
	// setScreenKeptOn keeps the screen on while the activity's window is
	// shown, where keptOn is true, or lets it sleep after the system's
	// screen timeout.
	setScreenKeptOn(keptOn bool)
	// deleteReference deletes host's reference to the activity's Java
	// object.
	deleteReference()
}

// hostKeepActivity is called at every ANativeActivity_onCreate: activity is
// the one alive, as keep makes it, through a new global reference to its
// Java object.
//
//export hostKeepActivity
func hostKeepActivity(activity *C.ANativeActivity) {
	currentActivity.keep(uintptr(unsafe.Pointer(activity)), nativeActivity{activity: activity, java: C.hostNewActivityReference(activity)})
}
