//go:build amd64 || arm64

package host

import (
	"github.com/dvoyni/cog/kernel/container"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// androidRecordKind says what an androidRecord tells.
type androidRecordKind uint8

const (
	// androidRecordWindowCreated tells that Android gave the activity a
	// native window: window, which host holds a reference to.
	androidRecordWindowCreated androidRecordKind = iota + 1
	// androidRecordWindowDestroyed tells that Android takes window back:
	// the reference host holds to it is released once nothing uses it, and
	// the loss numbered loss acknowledged to Java's main thread, waiting.
	androidRecordWindowDestroyed
	// androidRecordResize tells the window's sizes as the game sees them:
	// zero, at the scale last read, while the activity is stopped or has no
	// native window.
	androidRecordResize
	// androidRecordSuspended tells that the activity stopped.
	androidRecordSuspended
	// androidRecordResumed tells that the activity started again after it
	// stopped.
	androidRecordResumed
	// androidRecordCloseRequested tells that the activity is finishing
	// though the game did not ask it to, such as at a swipe from the recent
	// apps: a forced close request of the window open.
	androidRecordCloseRequested
	// androidRecordLowMemory tells that the system is short of memory.
	androidRecordLowMemory
	// androidRecordTouchDown tells that the first finger or stylus touched
	// the window at position, in pixels.
	androidRecordTouchDown
	// androidRecordTouchMove tells that the touch moved to position, in
	// pixels.
	androidRecordTouchMove
	// androidRecordTouchUp tells that the touch lifted at position, in
	// pixels.
	androidRecordTouchUp
	// androidRecordTouchCancel tells that the touch was cancelled, as a
	// system gesture takes it.
	androidRecordTouchCancel
	// androidRecordKey tells that key was pressed, or released where pressed
	// is false, its key event's meta state metaState.
	androidRecordKey
	// androidRecordInsets tells what covers the window's edges: insets.
	androidRecordInsets
	// androidRecordText tells that character was typed, by a keyboard while a
	// text field was edited, or by the on-screen keyboard.
	androidRecordText
	// androidRecordLayoutChanged tells that the keys' labels changed, as a
	// keyboard came, went or changed layout: keyboardLabels holds them.
	androidRecordLayoutChanged
	// androidRecordFocus tells that the activity's window gained the focus,
	// or lost it where focused is false.
	androidRecordFocus
	// androidRecordOrientation tells which way the display faces:
	// orientation.
	androidRecordOrientation
	// androidRecordActivityDestroyed tells that the activity ended while
	// the process lives, for Android to make it again: what the on-screen
	// keyboard covered went with it.
	androidRecordActivityDestroyed
	// androidRecordActivityCreated tells that Android made an activity, the
	// first or one made again, for host to make its requests again on it.
	androidRecordActivityCreated
)

// androidRecord is one thing Android told host on a thread of its own, for
// the pump to decode on the kernel's main thread. It is pointer-free.
type androidRecord struct {
	kind androidRecordKind
	// window is an androidRecordWindowCreated's or
	// androidRecordWindowDestroyed's ANativeWindow*, and loss the
	// androidRecordWindowDestroyed's number.
	window uintptr
	loss   uint64
	// sizes is an androidRecordResize's.
	sizes androidSizes
	// position is a touch's, in pixels from the window's top left.
	position platform.Point
	// key, pressed and metaState are an androidRecordKey's.
	key       input.Key
	pressed   bool
	metaState int32
	// character is an androidRecordText's.
	character rune
	// focused is an androidRecordFocus's.
	focused bool
	// insets is an androidRecordInsets's.
	insets androidInsets
	// orientation is an androidRecordOrientation's.
	orientation androidOrientation
}

// receivedRecords is the records Android's threads push, in the order they were
// pushed, until the pump drains them: one for the process, as the threads
// pushing to it are.
var receivedRecords container.Queue[androidRecord]
