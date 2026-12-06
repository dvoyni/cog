//go:build amd64 || arm64

package win32

import (
	"fmt"

	"golang.org/x/sys/windows"
)

// procedure is one Win32 procedure the package calls, and its address, zero
// until Load resolves it.
type procedure struct {
	lazy    *windows.LazyProc
	address uintptr
}

// newProcedure answers the procedure called name in library, listed in
// procedureList.
func newProcedure(library *windows.LazyDLL, name string) *procedure {
	created := &procedure{lazy: library.NewProc(name)}
	procedureList = append(procedureList, created)
	return created
}

// procedureList is every procedure the package calls, for Load to resolve.
var procedureList []*procedure

// kernel32 and user32 are the system libraries the procedures are in, loaded
// from the system's own directory alone.
var (
	kernel32 = windows.NewLazySystemDLL("kernel32.dll")
	user32   = windows.NewLazySystemDLL("user32.dll")
)

var (
	adjustWindowRectExForDPI      = newProcedure(user32, "AdjustWindowRectExForDpi")
	createWindowEx                = newProcedure(user32, "CreateWindowExW")
	defaultWindowProcedure        = newProcedure(user32, "DefWindowProcW")
	destroyWindow                 = newProcedure(user32, "DestroyWindow")
	dispatchMessage               = newProcedure(user32, "DispatchMessageW")
	getClientRect                 = newProcedure(user32, "GetClientRect")
	getDPIForWindow               = newProcedure(user32, "GetDpiForWindow")
	getModuleHandle               = newProcedure(kernel32, "GetModuleHandleW")
	getMonitorInfo                = newProcedure(user32, "GetMonitorInfoW")
	getWindowLongPointer          = newProcedure(user32, "GetWindowLongPtrW")
	getWindowRect                 = newProcedure(user32, "GetWindowRect")
	loadCursor                    = newProcedure(user32, "LoadCursorW")
	monitorFromWindow             = newProcedure(user32, "MonitorFromWindow")
	peekMessage                   = newProcedure(user32, "PeekMessageW")
	postMessage                   = newProcedure(user32, "PostMessageW")
	registerClassEx               = newProcedure(user32, "RegisterClassExW")
	setForegroundWindow           = newProcedure(user32, "SetForegroundWindow")
	setProcessDPIAwarenessContext = newProcedure(user32, "SetProcessDpiAwarenessContext")
	setWindowLongPointer          = newProcedure(user32, "SetWindowLongPtrW")
	setWindowPosition             = newProcedure(user32, "SetWindowPos")
	setWindowText                 = newProcedure(user32, "SetWindowTextW")
	showWindow                    = newProcedure(user32, "ShowWindow")
	translateMessage              = newProcedure(user32, "TranslateMessage")
	unregisterClass               = newProcedure(user32, "UnregisterClassW")
)

// loaded is whether Load resolved every procedure.
var loaded bool

// Load resolves the address of every procedure the package calls, which its
// other calls call through, once: a later call answers nil at once. It
// answers an error naming a procedure the system lacks.
func Load() error {
	if loaded {
		return nil
	}
	for _, resolved := range procedureList {
		if err := resolved.lazy.Find(); err != nil {
			return fmt.Errorf("win32: %w", err)
		}
		resolved.address = resolved.lazy.Addr()
	}
	loaded = true
	return nil
}
