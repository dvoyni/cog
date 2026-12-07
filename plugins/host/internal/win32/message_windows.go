//go:build amd64 || arm64

package win32

import (
	"structs"
	"syscall"
	"unsafe"
)

// message is a MSG: a message taken from the thread's queue.
type message struct {
	_       structs.HostLayout
	window  Window
	message uint32
	wParam  uintptr
	lParam  uintptr
	time    uint32
	x       int32
	y       int32
	private uint32
}

// The messages and the system command the package's callers name, as Win32
// gives them.
const (
	// MessageClose is WM_CLOSE, sent as the user asks to close a window.
	MessageClose = 0x0010
	// MessageSystemCommand is WM_SYSCOMMAND, a command of a window's menu or
	// buttons, its wParam the command.
	MessageSystemCommand = 0x0112
	// SystemCommandClose is SC_CLOSE, the close button's command, which
	// DefaultWindowProcedure turns into MessageClose.
	SystemCommandClose = 0xF060
)

// removeMessage is PeekMessageW's PM_REMOVE.
const removeMessage = 0x0001

// takenMessages are the messages DispatchMessages takes, one per depth it is
// called to from a window procedure it dispatches to, kept here since Windows
// writes each through a pointer while the window procedure, called back
// meanwhile, may move the calling goroutine's stack; dispatchDepth is how
// deep the calls are.
var (
	takenMessages [4]message
	dispatchDepth int
)

// DispatchMessages takes every message pending in the calling thread's queue,
// translates each key into its characters and dispatches it to its window's
// procedure, and returns once the queue is empty, never waiting. Windows
// calls the procedures of the messages other threads sent as well. A window
// procedure may call it again, to a depth of 4, past which it panics.
func DispatchMessages() {
	if dispatchDepth == len(takenMessages) {
		panic("win32: DispatchMessages called from window procedures deeper than 4")
	}
	taken := &takenMessages[dispatchDepth]
	dispatchDepth++
	for {
		if found, _, _ := syscall.SyscallN(peekMessage.address, uintptr(unsafe.Pointer(taken)), 0, 0, 0, removeMessage); found == 0 {
			dispatchDepth--
			return
		}
		_, _, _ = syscall.SyscallN(translateMessage.address, uintptr(unsafe.Pointer(taken)))
		_, _, _ = syscall.SyscallN(dispatchMessage.address, uintptr(unsafe.Pointer(taken)))
	}
}

// PostMessage puts message, with wParam and lParam, in the queue of window's
// thread for window, and answers why Windows could not.
func PostMessage(window Window, message uint32, wParam, lParam uintptr) error {
	if posted, _, err := syscall.SyscallN(postMessage.address, uintptr(window), uintptr(message), wParam, lParam); posted == 0 {
		return err
	}
	return nil
}

// DefaultWindowProcedure answers message to window as Windows does for a
// window whose procedure leaves it.
func DefaultWindowProcedure(window Window, message uint32, wParam, lParam uintptr) uintptr {
	answer, _, _ := syscall.SyscallN(defaultWindowProcedure.address, uintptr(window), uintptr(message), wParam, lParam)
	return answer
}
