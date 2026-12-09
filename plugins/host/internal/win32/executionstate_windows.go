//go:build amd64 || arm64

package win32

import "syscall"

// The flags of a thread's execution state, as SetThreadExecutionState takes
// and answers them.
const (
	// executionStateContinuous, ES_CONTINUOUS, keeps the state asked until
	// the thread asks another.
	executionStateContinuous = 0x80000000
	// executionStateDisplayRequired, ES_DISPLAY_REQUIRED, keeps the display
	// on and the screensaver off.
	executionStateDisplayRequired = 0x00000002
)

// SetDisplayRequired has the calling thread require the display, where
// required is true, keeping it on and the screensaver off until the thread
// asks otherwise or ends, or lets them follow the idle timeout again,
// through SetThreadExecutionState with ES_CONTINUOUS.
func SetDisplayRequired(required bool) {
	state := uintptr(executionStateContinuous)
	if required {
		state |= executionStateDisplayRequired
	}
	_, _, _ = syscall.SyscallN(setThreadExecutionState.address, state)
}

// IsDisplayRequired answers whether the calling thread requires the display,
// reading its execution state through SetThreadExecutionState with no flag,
// which changes nothing.
func IsDisplayRequired() bool {
	state, _, _ := syscall.SyscallN(setThreadExecutionState.address, 0)
	return state&executionStateDisplayRequired != 0
}
