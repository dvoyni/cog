//go:build amd64 || arm64

package appkit

import "unsafe"

// styleFullScreen is NSWindowStyleMaskFullScreen, the bit of a window's
// style AppKit sets while the window is in fullscreen or entering it.
const styleFullScreen = 1 << 14

// utf8Encoding is NSUTF8StringEncoding.
const utf8Encoding = 4

// canActivate is set by StartApplication where NSApp answers activate,
// macOS 14's cooperative activation.
var canActivate bool

// displayArgument is setFrame:display:'s second argument, YES, set once by
// setWindowArguments.
var displayArgument byte

// Show shows w, brings the application forward and makes w key, as SDL
// raises a window: activateIgnoringOtherApps:YES, then activate where macOS
// has it, then makeKeyAndOrderFront:. A binary started by a process with no
// terminal in front may still stay behind other windows.
func (w Window) Show() {
	send1(application, selActivateIgnoringOtherApps, 1)
	if canActivate {
		send(application, selActivate)
	}
	send1(w.window, selMakeKeyAndOrderFront, 0)
}

// Hide hides w: orderOut:, or close where w is minimized, which orderOut:
// leaves in the Dock. The close restores w, which AppKit tells its delegate
// nothing of, so Hide keeps the NoticeResized it lacks. Show shows w again.
func (w Window) Hide() {
	if w.Minimized() {
		send(w.window, selClose)
		tell(NoticeResized, w.delegate)
		return
	}
	send1(w.window, selOrderOut, 0)
}

// Visible answers whether AppKit shows w.
func (w Window) Visible() bool {
	return boolResult(send(w.window, selIsVisible))
}

// SetTitle titles w title.
func (w Window) SetTitle(title string) {
	pool := PushPool()
	defer PopPool(pool)
	startText()
	send1(w.window, selSetTitle, nsString(title))
}

// Title answers the title AppKit shows on w. It allocates the string.
func (w Window) Title() string {
	pool := PushPool()
	defer PopPool(pool)
	title := send(w.window, selTitle)
	length := int(send1(title, selLengthOfBytesUsingEncoding, utf8Encoding))
	startText()
	copied := reserveText(length + 1)
	send3(title, selGetCStringMaxLengthEncoding, uintptr(unsafe.Pointer(&copied[0])), uintptr(length+1), utf8Encoding)
	return string(copied[:length])
}

// Fullscreen answers whether w is in fullscreen or entering it.
func (w Window) Fullscreen() bool {
	return send(w.window, selStyleMask)&styleFullScreen != 0
}

// ToggleFullscreen takes w into fullscreen, a Space of its own, or out of
// it: AppKit sets or clears the fullscreen bit at once, and animates the
// rest. It ignores a toggle asked during the animation into fullscreen, and
// a toggle during the animation out of it leaves the window out of
// fullscreen with a failure, so the caller waits for the animation's end.
// w's delegate tells the animation's beginning and end.
func (w Window) ToggleFullscreen() {
	send1(w.window, selToggleFullScreen, 0)
}

// SetContentSize sizes w's content to width by height points, its frame's
// top left corner kept in place. In fullscreen AppKit applies the size at
// once and loses it as w leaves, so the caller keeps it until then.
func (w Window) SetContentSize(width, height float64) {
	frame := invokeFrame.rectOf(w.window)
	rectArgument = cgRect{size: cgSize{width: width, height: height}}
	invokeFrameRectForContent.set(2, unsafe.Pointer(&rectArgument))
	invokeFrameRectForContent.invoke(w.window)
	invokeFrameRectForContent.result(unsafe.Pointer(&rectResult))
	rectArgument = cgRect{
		origin: cgPoint{x: frame.origin.x, y: frame.origin.y + frame.size.height - rectResult.size.height},
		size:   rectResult.size,
	}
	invokeSetFrameDisplay.set(2, unsafe.Pointer(&rectArgument))
	invokeSetFrameDisplay.invoke(w.window)
}
