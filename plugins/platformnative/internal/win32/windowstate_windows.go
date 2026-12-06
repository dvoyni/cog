//go:build amd64 || arm64

package win32

import (
	"structs"
	"syscall"
	"unsafe"

	"golang.org/x/sys/windows"
)

// The messages telling a window's sizes, scale, monitor and focus, as Win32
// gives them.
const (
	// MessageSetFocus is WM_SETFOCUS, sent as a window gains the keyboard's
	// focus.
	MessageSetFocus = 0x0007
	// MessageKillFocus is WM_KILLFOCUS, sent as a window loses the
	// keyboard's focus.
	MessageKillFocus = 0x0008
	// MessageWindowPositionChanged is WM_WINDOWPOSCHANGED, sent once a
	// window is moved, resized, minimized, restored, shown or hidden.
	MessageWindowPositionChanged = 0x0047
	// MessageDisplayChange is WM_DISPLAYCHANGE, sent to every top-level
	// window as a display's resolution changes.
	MessageDisplayChange = 0x007E
	// MessageDPIChanged is WM_DPICHANGED, sent as a window's DPI changes,
	// its lParam a RECT suggested for the window at the new DPI.
	MessageDPIChanged = 0x02E0
	// MessageGetDPIScaledSize is WM_GETDPISCALEDSIZE, sent before
	// MessageDPIChanged, its wParam the new DPI and its lParam a SIZE for
	// the window's size at it.
	MessageGetDPIScaledSize = 0x02E4
)

// monitorInformation is a MONITORINFO: a monitor's rect, its work area's and
// its flags.
type monitorInformation struct {
	_        structs.HostLayout
	size     uint32
	monitor  rectangle
	workArea rectangle
	flags    uint32
}

// The ShowWindow commands a minimize and a restore that activate no window,
// the style's index for GetWindowLongPtrW, MonitorFromPoint's fallback to the
// monitor nearest, GetDpiForMonitor's effective DPI, and the flags of a move
// and resize that leave the order and the activation as they are, as Win32
// gives them.
const (
	showMinimizedNotActive = 7
	showNotActive          = 4
	styleIndex             = ^uintptr(15)
	monitorNearest         = 0x00000002
	effectiveDPI           = 0
	moveFlags              = 0x0004 | 0x0010
)

// shcore is the system library GetDpiForMonitor is in.
var shcore = windows.NewLazySystemDLL("shcore.dll")

var (
	getDPIForMonitor     = newProcedure(shcore, "GetDpiForMonitor")
	getMonitorInfo       = newProcedure(user32, "GetMonitorInfoW")
	getWindowLongPointer = newProcedure(user32, "GetWindowLongPtrW")
	getWindowRect        = newProcedure(user32, "GetWindowRect")
	isIconic             = newProcedure(user32, "IsIconic")
	monitorFromPoint     = newProcedure(user32, "MonitorFromPoint")
)

// The rectangle, the monitor's information and the DPIs Windows writes,
// kept here since Windows reaches them through pointers.
var (
	stateRectangle rectangle
	monitorRead    monitorInformation
	horizontalDPI  uint32
	verticalDPI    uint32
)

// IsMinimized answers whether window is minimized.
func IsMinimized(window Window) bool {
	minimized, _, _ := syscall.SyscallN(isIconic.address, uintptr(window))
	return minimized != 0
}

// windowRect answers window's rect on the screen, its frame included, in
// pixels.
func windowRect(window Window) rectangle {
	stateRectangle = rectangle{}
	_, _, _ = syscall.SyscallN(getWindowRect.address, uintptr(window), uintptr(unsafe.Pointer(&stateRectangle)))
	return stateRectangle
}

// Monitor is a monitor's handle, its HMONITOR.
type Monitor uintptr

// MonitorOf answers the monitor holding the centre of window's rect, or the
// monitor nearest it.
func MonitorOf(window Window) Monitor {
	rect := windowRect(window)
	x, y := rect.left+(rect.right-rect.left)/2, rect.top+(rect.bottom-rect.top)/2
	// The centre, a POINT, is passed by value, its 8 bytes in one register on
	// amd64 and arm64 alike, x in the low half.
	monitor, _, _ := syscall.SyscallN(monitorFromPoint.address, uintptr(uint32(x))|uintptr(uint32(y))<<32, monitorNearest)
	return Monitor(monitor)
}

// ReadMonitor answers monitor's size in pixels and its effective DPI, of
// which DefaultDPI is scale 1, and false where Windows cannot tell them.
func ReadMonitor(monitor Monitor) (width, height int32, dpi uint32, known bool) {
	monitorRead = monitorInformation{}
	monitorRead.size = uint32(unsafe.Sizeof(monitorRead))
	if read, _, _ := syscall.SyscallN(getMonitorInfo.address, uintptr(monitor), uintptr(unsafe.Pointer(&monitorRead))); read == 0 {
		return 0, 0, 0, false
	}
	if failed, _, _ := syscall.SyscallN(getDPIForMonitor.address, uintptr(monitor), effectiveDPI, uintptr(unsafe.Pointer(&horizontalDPI)), uintptr(unsafe.Pointer(&verticalDPI))); failed != 0 {
		return 0, 0, 0, false
	}
	return monitorRead.monitor.right - monitorRead.monitor.left, monitorRead.monitor.bottom - monitorRead.monitor.top, horizontalDPI, true
}

// MoveToSuggestedRect moves and resizes window to the rect a
// MessageDPIChanged suggests, its lParam, as Windows asks a window aware of
// each monitor's DPI to.
func MoveToSuggestedRect(window Window, suggested uintptr) {
	rect := (*rectangle)(unsafe.Add(nil, suggested))
	_, _, _ = syscall.SyscallN(setWindowPosition.address, uintptr(window), 0, uintptr(rect.left), uintptr(rect.top),
		uintptr(rect.right-rect.left), uintptr(rect.bottom-rect.top), moveFlags)
}

// AnswerDPIScaledSize answers a MessageGetDPIScaledSize to window, its wParam
// dpi and its lParam size: it writes into size the window's size at dpi
// whose client area is its client area now scaled from its DPI to dpi, its
// frame added at dpi for its style, so that the window keeps its size in
// window space across monitors. It answers what the window procedure
// answers: 1, the size written, or 0, where Windows could not tell the frame,
// for Windows to scale the whole window instead.
func AnswerDPIScaledSize(window Window, dpi, size uintptr) uintptr {
	from := DPI(window)
	if from == 0 || dpi == 0 {
		return 0
	}
	width, height := ClientSize(window)
	style, _, _ := syscall.SyscallN(getWindowLongPointer.address, uintptr(window), styleIndex)
	windowRectangle = rectangle{right: scaleDPI(width, uint32(dpi), from), bottom: scaleDPI(height, uint32(dpi), from)}
	if adjusted, _, _ := syscall.SyscallN(adjustWindowRectExForDPI.address, uintptr(unsafe.Pointer(&windowRectangle)), uintptr(uint32(style)), 0, 0, dpi); adjusted == 0 {
		return 0
	}
	answered := (*[2]int32)(unsafe.Add(nil, size))
	answered[0], answered[1] = windowRectangle.right-windowRectangle.left, windowRectangle.bottom-windowRectangle.top
	return 1
}

// scaleDPI answers length, in pixels at DPI from, in pixels at DPI to,
// rounded to the nearest.
func scaleDPI(length int32, to, from uint32) int32 {
	return int32((int64(length)*int64(to) + int64(from)/2) / int64(from))
}

// ShowMinimized minimizes window, showing it minimized if it was hidden,
// activating no window.
func ShowMinimized(window Window) {
	_, _, _ = syscall.SyscallN(showWindow.address, uintptr(window), showMinimizedNotActive)
}

// ShowRestored restores window from minimized or maximized, at its size and
// place before, showing it if it was hidden, activating no window.
func ShowRestored(window Window) {
	_, _, _ = syscall.SyscallN(showWindow.address, uintptr(window), showNotActive)
}
