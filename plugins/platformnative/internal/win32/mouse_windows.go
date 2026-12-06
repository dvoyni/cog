//go:build amd64 || arm64

package win32

import (
	"structs"
	"syscall"
	"unsafe"
)

// The mouse's messages besides the move and the leave, as Win32 gives them:
// each button's going down and up, the wheels, and the loss of the mouse's
// capture. The class asks no double clicks, so none arrives.
const (
	// MessageLeftButtonDown is WM_LBUTTONDOWN, posted as the left button
	// goes down over a window or one capturing the mouse, its lParam where,
	// as MessagePoint reads it.
	MessageLeftButtonDown = 0x0201
	// MessageLeftButtonUp is WM_LBUTTONUP, as the left button goes up.
	MessageLeftButtonUp = 0x0202
	// MessageRightButtonDown is WM_RBUTTONDOWN.
	MessageRightButtonDown = 0x0204
	// MessageRightButtonUp is WM_RBUTTONUP.
	MessageRightButtonUp = 0x0205
	// MessageMiddleButtonDown is WM_MBUTTONDOWN.
	MessageMiddleButtonDown = 0x0207
	// MessageMiddleButtonUp is WM_MBUTTONUP.
	MessageMiddleButtonUp = 0x0208
	// MessageMouseWheel is WM_MOUSEWHEEL, sent as the wheel turns, its
	// wParam's high word the turn in WheelDelta's, positive away from the
	// user, and its lParam where the pointer is on the screen.
	MessageMouseWheel = 0x020A
	// MessageExtraButtonDown is WM_XBUTTONDOWN, its wParam's high word
	// ExtraButton1 or ExtraButton2.
	MessageExtraButtonDown = 0x020B
	// MessageExtraButtonUp is WM_XBUTTONUP.
	MessageExtraButtonUp = 0x020C
	// MessageMouseHorizontalWheel is WM_MOUSEHWHEEL, as MessageMouseWheel
	// for the horizontal wheel, positive to the right.
	MessageMouseHorizontalWheel = 0x020E
	// MessageCaptureChanged is WM_CAPTURECHANGED, sent to the window losing
	// the mouse's capture, its lParam the window taking it.
	MessageCaptureChanged = 0x0215
	// ExtraButton1 and ExtraButton2 are XBUTTON1 and XBUTTON2, the side
	// buttons a MessageExtraButtonDown or Up names.
	ExtraButton1 = 0x0001
	ExtraButton2 = 0x0002
	// WheelDelta is WHEEL_DELTA, the wheels' turn of one line.
	WheelDelta = 120
)

// trackMouseEvent is a TRACKMOUSEEVENT: what TrackMouseEvent tracks.
type trackMouseEvent struct {
	_       structs.HostLayout
	size    uint32
	flags   uint32
	window  Window
	timeout uint32
}

// trackLeave is TrackMouseEvent's TME_LEAVE.
const trackLeave = 0x00000002

var (
	getCursorPosition = newProcedure(user32, "GetCursorPos")
	isWindowVisible   = newProcedure(user32, "IsWindowVisible")
	releaseCapture    = newProcedure(user32, "ReleaseCapture")
	screenToClient    = newProcedure(user32, "ScreenToClient")
	setCapture        = newProcedure(user32, "SetCapture")
	trackMouse        = newProcedure(user32, "TrackMouseEvent")
)

// The tracking and the point Windows reads and writes for the mouse, kept
// here since Windows reaches them through pointers.
var (
	mouseTracking trackMouseEvent
	mousePoint    point
)

// MessagePoint answers the point a mouse message's lParam holds, its two
// signed 16-bit halves, X in the low.
func MessagePoint(lParam uintptr) (x, y int32) {
	return int32(int16(uint16(lParam))), int32(int16(uint16(lParam >> 16)))
}

// MakeMessagePoint answers the lParam of a mouse message at x and y, as
// MessagePoint reads it.
func MakeMessagePoint(x, y int32) uintptr {
	return uintptr(uint16(int16(x))) | uintptr(uint16(int16(y)))<<16
}

// TrackLeave has Windows post MessageMouseLeave to window as the pointer
// leaves its client area, once: at once where the pointer is not over it.
func TrackLeave(window Window) {
	mouseTracking = trackMouseEvent{flags: trackLeave, window: window}
	mouseTracking.size = uint32(unsafe.Sizeof(mouseTracking))
	_, _, _ = syscall.SyscallN(trackMouse.address, uintptr(unsafe.Pointer(&mouseTracking)))
}

// IsVisible answers whether window is shown, minimized or not.
func IsVisible(window Window) bool {
	visible, _, _ := syscall.SyscallN(isWindowVisible.address, uintptr(window))
	return visible != 0
}

// SetCapture has the mouse's messages go to window wherever the pointer is,
// until ReleaseCapture or another window takes it.
func SetCapture(window Window) {
	_, _, _ = syscall.SyscallN(setCapture.address, uintptr(window))
}

// ReleaseCapture gives the mouse's messages back to the window under the
// pointer.
func ReleaseCapture() {
	_, _, _ = syscall.SyscallN(releaseCapture.address)
}

// ScreenToClient answers x and y, a point on the screen, in window's client
// area, in pixels.
func ScreenToClient(window Window, x, y int32) (int32, int32) {
	mousePoint = point{x: x, y: y}
	_, _, _ = syscall.SyscallN(screenToClient.address, uintptr(window), uintptr(unsafe.Pointer(&mousePoint)))
	return mousePoint.x, mousePoint.y
}

// ClientToScreen answers x and y, a point in window's client area, on the
// screen, in pixels.
func ClientToScreen(window Window, x, y int32) (int32, int32) {
	mousePoint = point{x: x, y: y}
	_, _, _ = syscall.SyscallN(clientToScreen.address, uintptr(window), uintptr(unsafe.Pointer(&mousePoint)))
	return mousePoint.x, mousePoint.y
}

// CursorPosition answers where the cursor is in window's client area, in
// pixels.
func CursorPosition(window Window) (x, y int32) {
	mousePoint = point{}
	_, _, _ = syscall.SyscallN(getCursorPosition.address, uintptr(unsafe.Pointer(&mousePoint)))
	return ScreenToClient(window, mousePoint.x, mousePoint.y)
}
