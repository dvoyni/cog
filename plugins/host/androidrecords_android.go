//go:build amd64 || arm64

package host

import "github.com/dvoyni/cog/kernel/container"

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
}

// receivedRecords is the records Android's threads push, in the order they were
// pushed, until the pump drains them: one for the process, as the threads
// pushing to it are.
var receivedRecords container.Queue[androidRecord]
