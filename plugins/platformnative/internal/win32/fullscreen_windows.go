//go:build amd64 || arm64

package win32

import (
	"syscall"
	"unsafe"
)

// FloatingRectangle is where a window was on the desktop as it went
// fullscreen, in pixels, its frame included, for LeaveFullscreen to put it
// back.
type FloatingRectangle rectangle

// The style of a window fullscreen, a popup that can be minimized, clipping
// what is beside and inside it, the style of a maximized window, the flags of
// a move that redraws the frame and leaves the activation and the order of
// owned windows as they are, the same leaving the window's own order as it
// is, and the top of the order, as Win32 gives them.
const (
	fullscreenStyle     = 0x80000000 | 0x00020000 | 0x04000000 | 0x02000000
	maximizedStyle      = 0x01000000
	fullscreenMoveFlags = 0x0020 | 0x0010 | 0x0200
	floatingMoveFlags   = fullscreenMoveFlags | 0x0004
	topOfTheOrder       = 0
)

// EnterFullscreen makes window borderless, a popup no longer maximized, and
// moves it over the rect of its monitor, the one MonitorOf answers, on top of
// the windows not topmost, leaving it shown or hidden as it is. It answers
// where the window was, for LeaveFullscreen, and why Windows could not.
func EnterFullscreen(window Window) (FloatingRectangle, error) {
	floating := FloatingRectangle(windowRect(window))
	monitor := MonitorOf(window)
	if err := replaceStyle(window, windowStyle|maximizedStyle, fullscreenStyle); err != nil {
		return floating, err
	}
	monitorRead = monitorInformation{}
	monitorRead.size = uint32(unsafe.Sizeof(monitorRead))
	if read, _, err := syscall.SyscallN(getMonitorInfo.address, uintptr(monitor), uintptr(unsafe.Pointer(&monitorRead))); read == 0 {
		return floating, err
	}
	covered := monitorRead.monitor
	if moved, _, err := syscall.SyscallN(setWindowPosition.address, uintptr(window), topOfTheOrder, uintptr(covered.left), uintptr(covered.top),
		uintptr(covered.right-covered.left), uintptr(covered.bottom-covered.top), fullscreenMoveFlags); moved == 0 {
		return floating, err
	}
	return floating, nil
}

// LeaveFullscreen gives window back the style of every window, and puts it
// back where it was, at floating, leaving it shown or hidden as it is, and
// answers why Windows could not.
func LeaveFullscreen(window Window, floating FloatingRectangle) error {
	if err := replaceStyle(window, fullscreenStyle, windowStyle); err != nil {
		return err
	}
	if moved, _, err := syscall.SyscallN(setWindowPosition.address, uintptr(window), topOfTheOrder, uintptr(floating.left), uintptr(floating.top),
		uintptr(floating.right-floating.left), uintptr(floating.bottom-floating.top), floatingMoveFlags); moved == 0 {
		return err
	}
	return nil
}

// replaceStyle clears removed from window's style and sets added, keeping
// the rest, whether it is shown among them, and answers why Windows could
// not.
func replaceStyle(window Window, removed, added uintptr) error {
	style, _, _ := syscall.SyscallN(getWindowLongPointer.address, uintptr(window), styleIndex)
	if previous, _, err := syscall.SyscallN(setWindowLongPointer.address, uintptr(window), styleIndex, style&^removed|added); previous == 0 {
		return err
	}
	return nil
}
