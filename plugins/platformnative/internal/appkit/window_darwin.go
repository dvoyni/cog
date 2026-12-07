//go:build amd64 || arm64

package appkit

import (
	"errors"
	"unsafe"
)

// The window's style, its backing, its tabbing and its collection behaviour,
// as SDL makes its windows.
const (
	styleTitled                 = 1 << 0
	styleClosable               = 1 << 1
	styleMiniaturizable         = 1 << 2
	styleResizable              = 1 << 3
	backingStoreBuffered        = 2
	tabbingModeDisallowed       = 2
	collectionFullScreenPrimary = 1 << 7
	windowStyle                 = styleTitled | styleClosable | styleMiniaturizable | styleResizable
)

// setWindowArguments sets the arguments every window shares, which their
// invocations keep: initWithContentRect:'s style, backing and no deferring,
// and setFrame:display:'s display.
func setWindowArguments() {
	styleArgument, backingArgument, deferArgument, displayArgument = windowStyle, backingStoreBuffered, 0, 1
	invokeInitWithContentRect.set(3, unsafe.Pointer(&styleArgument))
	invokeInitWithContentRect.set(4, unsafe.Pointer(&backingArgument))
	invokeInitWithContentRect.set(5, unsafe.Pointer(&deferArgument))
	invokeSetFrameDisplay.set(3, unsafe.Pointer(&displayArgument))
}

// errNoWindow is what OpenWindow answers where AppKit made no window.
var errNoWindow = errors.New("appkit: AppKit made no window")

// Window is a window OpenWindow opened: the NSWindow, the CAMetalLayer its
// content view hosts, which the caller owns, and its delegate.
type Window struct {
	window, layer, delegate uintptr
}

// OpenWindow opens a window of width by height points, titled title, its
// delegate telling its notices by tag and ending its responder chain, and
// its content view hosting a CAMetalLayer at the window's backing scale,
// which the caller owns from then on and releases with Release once nothing
// draws into it, and a tracking area queuing the pointer's crossings of it. The window is centred
// on the screen, and shown as Show shows it unless hidden.
func OpenWindow(tag uintptr, title string, width, height float64, hidden bool) (Window, error) {
	pool := PushPool()
	defer PopPool(pool)
	startText()
	rectArgument = cgRect{size: cgSize{width: width, height: height}}
	invokeInitWithContentRect.set(2, unsafe.Pointer(&rectArgument))
	invokeInitWithContentRect.invoke(send(classNSWindow, selAlloc))
	invokeInitWithContentRect.result(unsafe.Pointer(&objectResult))
	window := objectResult
	if window == 0 {
		return Window{}, errNoWindow
	}
	send1(window, selSetReleasedWhenClosed, 0)
	send1(window, selSetTabbingMode, tabbingModeDisallowed)
	send1(window, selSetCollectionBehavior, collectionFullScreenPrimary)
	send1(window, selSetAcceptsMouseMovedEvents, 1)
	send1(window, selSetTitle, nsString(title))
	delegate := send(windowDelegateClass, selNew)
	words[0], words[1], words[2] = delegate, windowDelegateTag, tag
	call(objectSetIvar, 3)
	send1(window, selSetDelegate, delegate)
	send1(window, selSetNextResponder, delegate)
	observeScreens(delegate)
	opened := Window{window: window, layer: send(classCAMetalLayer, selNew), delegate: delegate}
	opened.MatchLayerScale()
	view := newContentView(window)
	send1(view, selSetLayer, opened.layer)
	send1(view, selSetWantsLayer, 1)
	trackMouse(view)
	send(window, selCenter)
	if !hidden {
		opened.Show()
	}
	return opened, nil
}

// Close closes w, its delegate cleared, from its responder chain too, its
// observations ended and the editing of its field stopped first, so it tells
// nothing more, and releases it and its delegate. Its layer, the caller's,
// stays.
func (w Window) Close() {
	pool := PushPool()
	defer PopPool(pool)
	unobserveScreens(w.delegate)
	w.SetEdited(false)
	send1(w.window, selSetDelegate, 0)
	send1(w.window, selSetNextResponder, 0)
	send1(w.window, selSetContentView, 0)
	send(w.window, selClose)
	Release(w.window)
	Release(w.delegate)
}

// Layer answers the CAMetalLayer w's content view hosts.
func (w Window) Layer() uintptr { return w.layer }

// ContentSize answers the size of w's content, in points.
func (w Window) ContentSize() (width, height float64) {
	frame := invokeFrame.rectOf(send(w.window, selContentView))
	return frame.size.width, frame.size.height
}

// BackingScaleFactor answers how many pixels a point of w covers.
func (w Window) BackingScaleFactor() float64 {
	return invokeBackingScaleFactor.floatOf(w.window)
}

// PerformClose clicks w's close button as the user does, which tells w's
// delegate the user's close.
func (w Window) PerformClose() {
	send1(w.window, selPerformClose, 0)
}
