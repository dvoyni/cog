//go:build amd64 || arm64

package win32

import (
	"structs"
	"syscall"
	"unsafe"

	"golang.org/x/sys/windows"
)

// windowClass is what the class every window is made of is registered with,
// a WNDCLASSEXW.
type windowClass struct {
	_          structs.HostLayout
	size       uint32
	style      uint32
	procedure  uintptr
	classExtra int32
	extra      int32
	instance   uintptr
	icon       uintptr
	cursor     uintptr
	background uintptr
	menuName   *uint16
	className  *uint16
	smallIcon  uintptr
}

// The class's name, the arrow cursor's resource and the per-monitor v2 DPI
// awareness context, as Win32 gives them, and the number of the executable's
// icon group, which cogship writes into a game it ships.
const (
	className                   = "cog.host"
	arrowCursorResource         = 32512
	perMonitorAwareV2DPIContext = ^uintptr(3)
	executableIconResource      = 1
)

// The class registered and its name, kept here since Windows reads them
// through pointers, and the window procedure's callback, made once, since a
// callback is never freed.
var (
	registeredClass         windowClass
	classNameText           = windows.StringToUTF16(className)
	windowProcedureCallback uintptr
)

// Instance answers the HINSTANCE the windows' class is registered with: the
// module handle of the process's executable.
func Instance() uintptr {
	instance, _, _ := syscall.SyscallN(getModuleHandle.address, 0)
	return instance
}

// SetPerMonitorDPIAwareness makes every window of the process take the DPI of
// the monitor it is on, per-monitor v2, so that every window coordinate is a
// pixel. It is called before the first window. It fails where the process's
// awareness is already set, by a manifest or an earlier call, which is
// someone else's choice, and the failure is ignored.
func SetPerMonitorDPIAwareness() {
	_, _, _ = syscall.SyscallN(setProcessDPIAwarenessContext.address, perMonitorAwareV2DPIContext)
}

// RegisterWindowClass registers the class every window CreateWindow makes is
// of, with the arrow cursor, the executable's icon, which Windows also
// takes its small icon from, Windows' default where the executable has none,
// as one go build makes alone, and no background, whose window procedure calls
// procedure with each message sent or dispatched to such a window. The
// callback made of procedure is made once for the process, since Windows
// frees none: a later registration keeps the first procedure, and the caller
// gives the same each time.
func RegisterWindowClass(procedure func(window Window, message uint32, wParam, lParam uintptr) uintptr) error {
	if windowProcedureCallback == 0 {
		windowProcedureCallback = windows.NewCallback(procedure)
	}
	cursor, _, _ := syscall.SyscallN(loadCursor.address, 0, arrowCursorResource)
	instance := Instance()
	icon, _, _ := syscall.SyscallN(loadIcon.address, instance, executableIconResource)
	registeredClass = windowClass{procedure: windowProcedureCallback, instance: instance, icon: icon, cursor: cursor, className: &classNameText[0]}
	registeredClass.size = uint32(unsafe.Sizeof(registeredClass))
	if atom, _, err := syscall.SyscallN(registerClassEx.address, uintptr(unsafe.Pointer(&registeredClass))); atom == 0 {
		return err
	}
	return nil
}

// UnregisterWindowClass unregisters the class RegisterWindowClass registered,
// once every window of it is destroyed.
func UnregisterWindowClass() error {
	if unregistered, _, err := syscall.SyscallN(unregisterClass.address, uintptr(unsafe.Pointer(&classNameText[0])), Instance()); unregistered == 0 {
		return err
	}
	return nil
}
