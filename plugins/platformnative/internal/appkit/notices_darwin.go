//go:build amd64 || arm64

package appkit

// NoticeKind says what a Notice tells.
type NoticeKind uint8

const (
	// NoticeCloseRequested tells the user's close of a window: its close
	// button, which keeps the window open.
	NoticeCloseRequested NoticeKind = iota + 1
)

// Notice is what a Go method AppKit called received, kept for the pump: its
// kind, and the tag of the window it is of, as OpenWindow was given it.
type Notice struct {
	Kind NoticeKind
	Tag  uintptr
}

// initialNoticeCapacity is how many notices the buffer holds before it
// first grows.
const initialNoticeCapacity = 16

// notices holds what the Go methods received since the pump last cleared
// it, in the order they received it.
var notices = make([]Notice, 0, initialNoticeCapacity)

// Notices answers what the Go methods received since ClearNotices, in
// order, valid until the next call of the binding.
func Notices() []Notice { return notices }

// ClearNotices empties the notices, keeping their buffer.
func ClearNotices() { notices = notices[:0] }

// windowShouldClose is the window delegates' windowShouldClose:, AppKit's
// question at the user's close: it keeps the close as a notice, and answers
// NO, so the window stays until the game closes it.
func windowShouldClose(delegate, _, _ uintptr) uintptr {
	words[0], words[1] = delegate, windowDelegateTag
	notices = append(notices, Notice{Kind: NoticeCloseRequested, Tag: call(objectGetIvar, 2)})
	return 0
}
