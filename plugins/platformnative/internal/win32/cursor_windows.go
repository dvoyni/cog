//go:build amd64 || arm64

package win32

import (
	"structs"
	"syscall"
	"unsafe"
)

// Cursor is a cursor's handle, its HCURSOR; zero is none, which hides the
// cursor.
type Cursor uintptr

// CursorResource is the resource of one of the system's own cursors, an
// IDC_ value, which LoadSystemCursor loads.
type CursorResource uintptr

// The system's cursors, as Win32 gives their resources.
const (
	CursorArrow    CursorResource = arrowCursorResource
	CursorIBeam    CursorResource = 32513
	CursorWait     CursorResource = 32514
	CursorCross    CursorResource = 32515
	CursorSizeNWSE CursorResource = 32642
	CursorSizeNESW CursorResource = 32643
	CursorSizeWE   CursorResource = 32644
	CursorSizeNS   CursorResource = 32645
	CursorSizeAll  CursorResource = 32646
	CursorNo       CursorResource = 32648
	CursorHand     CursorResource = 32649
)

// The messages of the cursor and the pointer the package's callers name, and
// the hit test of a window's client area, as Win32 gives them.
const (
	// MessageActivate is WM_ACTIVATE, sent as a window is activated or
	// deactivated.
	MessageActivate = 0x0006
	// MessageSetCursor is WM_SETCURSOR, sent to the window under the pointer
	// as the pointer moves there, its lParam's low word the hit test.
	MessageSetCursor = 0x0020
	// MessageWindowPositionChanged is WM_WINDOWPOSCHANGED, sent after a
	// window is moved, resized or reordered.
	MessageWindowPositionChanged = 0x0047
	// MessageInput is WM_INPUT, sent with the raw input of a device the
	// process registered, its lParam the handle ReadRawMouse reads.
	MessageInput = 0x00FF
	// MessageMouseMove is WM_MOUSEMOVE, posted as the pointer moves over a
	// window.
	MessageMouseMove = 0x0200
	// MessageMouseLeave is WM_MOUSELEAVE, posted as the pointer leaves a
	// window that asked to be told.
	MessageMouseLeave = 0x02A3
	// HitClient is HTCLIENT, the hit test of a window's client area.
	HitClient = 1
)

var (
	clientToScreen      = newProcedure(user32, "ClientToScreen")
	clipCursor          = newProcedure(user32, "ClipCursor")
	getClipCursor       = newProcedure(user32, "GetClipCursor")
	getCursor           = newProcedure(user32, "GetCursor")
	getForegroundWindow = newProcedure(user32, "GetForegroundWindow")
	getMessageTime      = newProcedure(user32, "GetMessageTime")
	getTickCount        = newProcedure(kernel32, "GetTickCount")
	setCursor           = newProcedure(user32, "SetCursor")
	setCursorPosition   = newProcedure(user32, "SetCursorPos")
)

// point is a POINT: a point, in pixels.
type point struct {
	_ structs.HostLayout
	x int32
	y int32
}

// Rectangle is a rectangle on the screen, in pixels, its right and bottom
// edges outside it.
type Rectangle struct {
	Left, Top, Right, Bottom int32
}

// The point and the rectangle Windows writes and reads for the cursor, kept
// here since Windows reaches them through pointers.
var (
	cursorPoint     point
	cursorRectangle rectangle
)

// LoadSystemCursor answers the handle of the system's cursor resource, which
// is shared and never destroyed, or zero where the system lacks it.
func LoadSystemCursor(resource CursorResource) Cursor {
	cursor, _, _ := syscall.SyscallN(loadCursor.address, 0, uintptr(resource))
	return Cursor(cursor)
}

// SetCursor shows cursor over the calling thread's windows, none where it is
// zero, which hides it.
func SetCursor(cursor Cursor) {
	_, _, _ = syscall.SyscallN(setCursor.address, uintptr(cursor))
}

// CurrentCursor answers the cursor the calling thread shows, zero while it is
// hidden.
func CurrentCursor() Cursor {
	cursor, _, _ := syscall.SyscallN(getCursor.address)
	return Cursor(cursor)
}

// ForegroundWindow answers the window the user works in, which has the
// keyboard's focus, of whatever process, or zero where none has.
func ForegroundWindow() Window {
	window, _, _ := syscall.SyscallN(getForegroundWindow.address)
	return Window(window)
}

// ClientRectangle answers window's client area on the screen, in pixels.
func ClientRectangle(window Window) Rectangle {
	width, height := ClientSize(window)
	cursorPoint = point{}
	_, _, _ = syscall.SyscallN(clientToScreen.address, uintptr(window), uintptr(unsafe.Pointer(&cursorPoint)))
	return Rectangle{Left: cursorPoint.x, Top: cursorPoint.y, Right: cursorPoint.x + width, Bottom: cursorPoint.y + height}
}

// ClipCursor holds the cursor inside area on the screen, for every process,
// and answers why Windows could not.
func ClipCursor(area Rectangle) error {
	cursorRectangle = rectangle{left: area.Left, top: area.Top, right: area.Right, bottom: area.Bottom}
	if clipped, _, err := syscall.SyscallN(clipCursor.address, uintptr(unsafe.Pointer(&cursorRectangle))); clipped == 0 {
		return err
	}
	return nil
}

// ReleaseCursor lets the cursor go anywhere on the screen again.
func ReleaseCursor() {
	_, _, _ = syscall.SyscallN(clipCursor.address, 0)
}

// CursorClip answers the area the cursor is held inside on the screen, the
// whole screen while it is held nowhere.
func CursorClip() Rectangle {
	cursorRectangle = rectangle{}
	_, _, _ = syscall.SyscallN(getClipCursor.address, uintptr(unsafe.Pointer(&cursorRectangle)))
	return Rectangle{Left: cursorRectangle.left, Top: cursorRectangle.top, Right: cursorRectangle.right, Bottom: cursorRectangle.bottom}
}

// SetCursorPosition moves the cursor to x and y in window's client area, in
// pixels, and answers why Windows could not.
func SetCursorPosition(window Window, x, y int32) error {
	cursorPoint = point{x: x, y: y}
	_, _, _ = syscall.SyscallN(clientToScreen.address, uintptr(window), uintptr(unsafe.Pointer(&cursorPoint)))
	if moved, _, err := syscall.SyscallN(setCursorPosition.address, uintptr(cursorPoint.x), uintptr(cursorPoint.y)); moved == 0 {
		return err
	}
	return nil
}

// TickCount answers the milliseconds since the system started, wrapping, as
// a message's time counts them.
func TickCount() uint32 {
	ticks, _, _ := syscall.SyscallN(getTickCount.address)
	return uint32(ticks)
}

// MessageTime answers the time of the message the calling thread took last
// from its queue, as TickCount counts it.
func MessageTime() uint32 {
	time, _, _ := syscall.SyscallN(getMessageTime.address)
	return uint32(time)
}
