//go:build amd64 || arm64

package win32

import (
	"structs"
	"syscall"
	"unicode/utf16"
	"unsafe"
)

// Window is a window's handle, its HWND.
type Window uintptr

// rectangle is a RECT: a rectangle's edges, in pixels.
type rectangle struct {
	_      structs.HostLayout
	left   int32
	top    int32
	right  int32
	bottom int32
}

// DefaultDPI is the DPI of a window at scale 1.
const DefaultDPI = 96

// The style of every window, overlapped, resizable and clipping what is
// beside and inside it, the position Windows picks, the flags of a resize
// that leaves the position, the order and the activation as they are, and
// the commands that show a window, activating it, and hide it, as Win32
// gives them.
const (
	windowStyle      = 0x00CF0000 | 0x04000000 | 0x02000000
	defaultPosition  = 0x80000000
	resizeFlags      = 0x0002 | 0x0004 | 0x0010
	showWindowNormal = 1
	hideWindow       = 0
)

// The rectangle Windows writes and reads, and the title CreateWindow and
// SetTitle hand it, kept here since Windows reaches them through pointers.
var (
	windowRectangle rectangle
	titleText       []uint16
)

// CreateWindow makes a hidden window of the class RegisterWindowClass
// registered, titled title, where Windows places it, at a size of Windows's
// choosing, which SetClientSize sets. Its window procedure is called during
// the call, before the window is answered. It answers why Windows made none.
func CreateWindow(title string) (Window, error) {
	setTitleText(title)
	window, _, err := syscall.SyscallN(createWindowEx.address, 0, uintptr(unsafe.Pointer(&classNameText[0])), uintptr(unsafe.Pointer(&titleText[0])), windowStyle,
		defaultPosition, defaultPosition, defaultPosition, defaultPosition, 0, 0, Instance(), 0)
	if window == 0 {
		return 0, err
	}
	return Window(window), nil
}

// DestroyWindow destroys window at once, its window procedure called during
// the call, and answers why it could not.
func DestroyWindow(window Window) error {
	if destroyed, _, err := syscall.SyscallN(destroyWindow.address, uintptr(window)); destroyed == 0 {
		return err
	}
	return nil
}

// ShowWindow shows window, activating it.
func ShowWindow(window Window) {
	_, _, _ = syscall.SyscallN(showWindow.address, uintptr(window), showWindowNormal)
}

// HideWindow hides window, activating another.
func HideWindow(window Window) {
	_, _, _ = syscall.SyscallN(showWindow.address, uintptr(window), hideWindow)
}

// SetTitle titles window title, and answers why Windows could not. It
// allocates nothing once the title's text has room.
func SetTitle(window Window, title string) error {
	setTitleText(title)
	if set, _, err := syscall.SyscallN(setWindowText.address, uintptr(window), uintptr(unsafe.Pointer(&titleText[0]))); set == 0 {
		return err
	}
	return nil
}

// SetForegroundWindow raises window over the others and gives it the focus,
// where Windows lets the process take the foreground.
func SetForegroundWindow(window Window) {
	_, _, _ = syscall.SyscallN(setForegroundWindow.address, uintptr(window))
}

// DPI answers window's DPI, that of the monitor it is on; DefaultDPI is scale
// 1.
func DPI(window Window) uint32 {
	dpi, _, _ := syscall.SyscallN(getDPIForWindow.address, uintptr(window))
	return uint32(dpi)
}

// SetClientSize resizes window so that its client area is width by height
// pixels, its frame added at its DPI, leaving its position as it is, and
// answers why Windows could not.
func SetClientSize(window Window, width, height int32) error {
	windowRectangle = rectangle{right: width, bottom: height}
	if adjusted, _, err := syscall.SyscallN(adjustWindowRectExForDPI.address, uintptr(unsafe.Pointer(&windowRectangle)), windowStyle, 0, 0, uintptr(DPI(window))); adjusted == 0 {
		return err
	}
	if resized, _, err := syscall.SyscallN(setWindowPosition.address, uintptr(window), 0, 0, 0,
		uintptr(windowRectangle.right-windowRectangle.left), uintptr(windowRectangle.bottom-windowRectangle.top), resizeFlags); resized == 0 {
		return err
	}
	return nil
}

// ClientSize answers the size of window's client area, in pixels.
func ClientSize(window Window) (width, height int32) {
	windowRectangle = rectangle{}
	_, _, _ = syscall.SyscallN(getClientRect.address, uintptr(window), uintptr(unsafe.Pointer(&windowRectangle)))
	return windowRectangle.right, windowRectangle.bottom
}

// setTitleText makes titleText title, in UTF-16 ending in a zero.
func setTitleText(title string) {
	titleText = titleText[:0]
	for _, character := range title {
		titleText = utf16.AppendRune(titleText, character)
	}
	titleText = append(titleText, 0)
}
