// Added for cog: this file is not the vendored code's.

package gamepad

import (
	"fmt"
	"structs"
	"sync/atomic"
	"syscall"
	"unsafe"

	"golang.org/x/sys/windows"
)

const (
	_PM_REMOVE = 0x0001

	_WM_CLOSE = 0x0010
	_WM_QUIT  = 0x0012
)

// hiddenWindowClassName is the name of the hidden window's class.
const hiddenWindowClassName = "cog.gamepad.HiddenWindow"

var (
	procCreateWindowExW  = user32.NewProc("CreateWindowExW")
	procDefWindowProcW   = user32.NewProc("DefWindowProcW")
	procDispatchMessageW = user32.NewProc("DispatchMessageW")
	procPeekMessageW     = user32.NewProc("PeekMessageW")
	procPostQuitMessage  = user32.NewProc("PostQuitMessage")
	procRegisterClassExW = user32.NewProc("RegisterClassExW")
)

// theHiddenWindow is the process's, as theGamepads is.
var theHiddenWindow hiddenWindow

// hiddenWindow is a window of the device code's own, never shown, that hears
// devices being plugged in and unplugged: Windows tells every top-level window,
// hidden ones included, so it is one, not a message-only window. It belongs to
// the thread that opened it, which alone takes its messages and could destroy
// it. So it is never destroyed and stays for the life of the process.
type hiddenWindow struct {
	handle windows.HWND
	// classRegistered is whether its class is.
	classRegistered bool
	// deviceChanged is whether a device was plugged in or unplugged since the
	// devices were last enumerated.
	deviceChanged atomic.Bool
	// message is the one being taken, kept here so that taking none allocates
	// nothing.
	message _MSG
}

// takeMessages takes the window's messages, opening it when there is none. It is
// to be called on one thread, the main one. Called on another, it opens a window
// there, leaving the one before to its thread, and sets deviceChanged, since
// what was plugged in meanwhile may not have been heard.
func (w *hiddenWindow) takeMessages() error {
	if w.handle == 0 {
		return w.open()
	}
	if thread, _ := windows.GetWindowThreadProcessId(w.handle, nil); thread != windows.GetCurrentThreadId() {
		w.deviceChanged.Store(true)
		return w.open()
	}
	for {
		// PeekMessageW answers messages posted, and hands those sent, as
		// WM_DEVICECHANGE is, to the procedure by itself. The call of a LazyProc
		// allocates, so it is made by address.
		r, _, _ := syscall.SyscallN(procPeekMessageW.Addr(), uintptr(unsafe.Pointer(&w.message)), uintptr(w.handle), 0, 0, _PM_REMOVE)
		if r == 0 {
			return nil
		}
		// WM_QUIT is the thread's, answered whichever window is asked about,
		// and is left for whoever takes the thread's messages.
		if w.message.message == _WM_QUIT {
			_, _, _ = procPostQuitMessage.Call(w.message.wParam)
			return nil
		}
		_, _, _ = procDispatchMessageW.Call(uintptr(unsafe.Pointer(&w.message)))
	}
}

// open opens the window on the calling thread.
func (w *hiddenWindow) open() error {
	module, err := _GetModuleHandleW()
	if err != nil {
		return err
	}
	className, err := windows.UTF16PtrFromString(hiddenWindowClassName)
	if err != nil {
		return err
	}
	if !w.classRegistered {
		class := _WNDCLASSEXW{
			lpfnWndProc:   windows.NewCallback(hiddenWindowProc),
			hInstance:     module,
			lpszClassName: className,
		}
		class.cbSize = uint32(unsafe.Sizeof(class))
		if r, _, e := procRegisterClassExW.Call(uintptr(unsafe.Pointer(&class))); r == 0 {
			return fmt.Errorf("gamepad: RegisterClassExW failed: %w", e)
		}
		w.classRegistered = true
	}
	r, _, e := procCreateWindowExW.Call(0, uintptr(unsafe.Pointer(className)), 0, 0, 0, 0, 0, 0, 0, 0, module, 0)
	if r == 0 {
		return fmt.Errorf("gamepad: CreateWindowExW failed: %w", e)
	}
	w.handle = windows.HWND(r)
	return nil
}

// hiddenWindowProc is the procedure of theHiddenWindow. It keeps the window open
// when asked to close, as ending the program's windows does.
func hiddenWindowProc(window uintptr, message uint32, wParam, lParam uintptr) uintptr {
	switch message {
	case _WM_CLOSE:
		return 0
	case _WM_DEVICECHANGE:
		theHiddenWindow.deviceChanged.Store(true)
	}
	r, _, _ := procDefWindowProcW.Call(window, uintptr(message), wParam, lParam)
	return r
}

// _MSG is a message of a window's or a thread's.
type _MSG struct {
	_       structs.HostLayout
	hwnd    windows.HWND
	message uint32
	wParam  uintptr
	lParam  uintptr
	time    uint32
	x       int32
	y       int32
	private uint32
}

// _WNDCLASSEXW is what a window's class is registered with.
type _WNDCLASSEXW struct {
	_             structs.HostLayout
	cbSize        uint32
	style         uint32
	lpfnWndProc   uintptr
	cbClsExtra    int32
	cbWndExtra    int32
	hInstance     uintptr
	hIcon         uintptr
	hCursor       uintptr
	hbrBackground uintptr
	lpszMenuName  *uint16
	lpszClassName *uint16
	hIconSm       uintptr
}
