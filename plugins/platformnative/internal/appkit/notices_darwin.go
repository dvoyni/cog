//go:build amd64 || arm64

package appkit

// NoticeKind says what a Notice tells.
type NoticeKind uint8

const (
	// NoticeCloseRequested tells the user's close of a window: its close
	// button, which keeps the window open.
	NoticeCloseRequested NoticeKind = iota + 1
	// NoticeFullscreenBegan tells that AppKit began taking a window into
	// fullscreen or out of it, its animation running until
	// NoticeFullscreenEnded, whether the game asked it or the user.
	NoticeFullscreenBegan
	// NoticeFullscreenEnded tells that the animation NoticeFullscreenBegan
	// told ended, the window in fullscreen or out of it, or left as it was
	// where AppKit failed.
	NoticeFullscreenEnded
	// NoticeResized tells that a window's frame changed size, or that it was
	// minimized into the Dock or restored from it.
	NoticeResized
	// NoticeRescaled tells that a window's backing scale may have changed.
	NoticeRescaled
	// NoticeFocused tells that a window became the key window, the one with
	// the keyboard's focus, and NoticeUnfocused that it stopped being it.
	NoticeFocused
	NoticeUnfocused
	// NoticeScreenChanged tells that a window moved to another screen, or
	// that the screens changed their modes or arrangement.
	NoticeScreenChanged
	// NoticeQuitRequested tells the user's quit of the application, ⌘Q or a
	// Quit of a menu, which keeps it running: it is of no window, its tag 0.
	NoticeQuitRequested
	// NoticeSessionEnding tells the end of the user's session, a logout, a
	// restart or a shutdown, which the system waits on until EndSession: it
	// is of no window, its tag 0.
	NoticeSessionEnding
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
	tell(NoticeCloseRequested, delegate)
	return 0
}

// windowFullscreenBegan is the window delegates' windowWillEnterFullScreen:
// and windowWillExitFullScreen:, which AppKit calls as its animation begins:
// it keeps the beginning as a notice.
func windowFullscreenBegan(delegate, _, _ uintptr) { tell(NoticeFullscreenBegan, delegate) }

// windowFullscreenEnded is the window delegates' windowDidEnterFullScreen:,
// windowDidExitFullScreen: and their two failures, which AppKit calls as its
// animation ends: it keeps the end as a notice.
func windowFullscreenEnded(delegate, _, _ uintptr) { tell(NoticeFullscreenEnded, delegate) }

// tell keeps a notice of kind of the window whose delegate is delegate.
func tell(kind NoticeKind, delegate uintptr) {
	words[0], words[1] = delegate, windowDelegateTag
	notices = append(notices, Notice{Kind: kind, Tag: call(objectGetIvar, 2)})
}
