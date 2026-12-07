//go:build amd64 || arm64

package win32

import (
	"syscall"
	"unicode/utf16"
	"unsafe"
)

// MessageQueryEndSession is WM_QUERYENDSESSION, sent to every top-level
// window as the user's session is asked to end, its lParam the
// EndSession flags; a window answering 0 holds the session.
const MessageQueryEndSession = 0x0011

// EndSessionLogoff is ENDSESSION_LOGOFF, the flag of WM_QUERYENDSESSION's
// lParam telling a logout.
const EndSessionLogoff = 0x80000000

var (
	shutdownBlockReasonCreate  = newProcedure(user32, "ShutdownBlockReasonCreate")
	shutdownBlockReasonDestroy = newProcedure(user32, "ShutdownBlockReasonDestroy")
	shutdownBlockReasonQuery   = newProcedure(user32, "ShutdownBlockReasonQuery")
)

// The reason BlockSessionEnd hands Windows and the length
// SessionEndBlocked has Windows write, kept here since Windows reaches them
// through pointers.
var (
	reasonText   []uint16
	reasonLength uint32
)

// BlockSessionEnd gives window reason as why it holds the end of the user's
// session, which Windows shows while the window holds it, replacing a reason
// it had, and answers why Windows could not. It allocates nothing once the
// reason's text has room.
func BlockSessionEnd(window Window, reason string) error {
	reasonText = reasonText[:0]
	for _, character := range reason {
		reasonText = utf16.AppendRune(reasonText, character)
	}
	reasonText = append(reasonText, 0)
	if created, _, err := syscall.SyscallN(shutdownBlockReasonCreate.address, uintptr(window), uintptr(unsafe.Pointer(&reasonText[0]))); created == 0 {
		return err
	}
	return nil
}

// UnblockSessionEnd takes from window the reason BlockSessionEnd gave it,
// so it holds the end of the user's session no longer, and answers why
// Windows could not, as for a window that had none.
func UnblockSessionEnd(window Window) error {
	if destroyed, _, err := syscall.SyscallN(shutdownBlockReasonDestroy.address, uintptr(window)); destroyed == 0 {
		return err
	}
	return nil
}

// SessionEndBlocked answers whether window has a reason BlockSessionEnd
// gave it.
func SessionEndBlocked(window Window) bool {
	reasonLength = 0
	found, _, _ := syscall.SyscallN(shutdownBlockReasonQuery.address, uintptr(window), 0, uintptr(unsafe.Pointer(&reasonLength)))
	return found != 0
}
