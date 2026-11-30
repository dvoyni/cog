// Added for cog: this file is not the vendored code's.

package gamepad

import (
	"runtime"
	"slices"
	"testing"
	"time"
	"unsafe"

	"golang.org/x/sys/windows"
)

// dbtDevNodesChanged is the WM_DEVICECHANGE every top-level window is told when a
// device is plugged in or unplugged.
const dbtDevNodesChanged = 0x0007

var (
	procGetWindow           = user32.NewProc("GetWindow")
	procPostMessageW        = user32.NewProc("PostMessageW")
	procSendMessageTimeoutW = user32.NewProc("SendMessageTimeoutW")
)

// takeHiddenWindowMessages keeps the test on one thread from here on, and takes
// the hidden window's messages there.
func takeHiddenWindowMessages(t *testing.T) {
	t.Helper()
	runtime.LockOSThread()
	t.Cleanup(runtime.UnlockOSThread)
	if err := theHiddenWindow.takeMessages(); err != nil {
		t.Fatal(err)
	}
	theHiddenWindow.deviceChanged.Store(false)
}

// sendDeviceChange sends the hidden window, from another thread, what Windows
// tells it when a device is plugged in, while nothing on its own thread takes
// messages but the hidden window.
func sendDeviceChange(t *testing.T) {
	t.Helper()
	window := theHiddenWindow.handle
	sent := make(chan uintptr, 1)
	go func() {
		const timeoutMilliseconds = 5000
		r, _, _ := procSendMessageTimeoutW.Call(uintptr(window), _WM_DEVICECHANGE, dbtDevNodesChanged, 0, 0, timeoutMilliseconds, 0)
		sent <- r
	}()
	for {
		if err := theHiddenWindow.takeMessages(); err != nil {
			t.Fatal(err)
		}
		select {
		case r := <-sent:
			if r == 0 {
				t.Fatal("the hidden window took no message in 5s")
			}
			return
		case <-time.After(time.Millisecond):
		}
	}
}

func TestHiddenWindowHearsDeviceChange(t *testing.T) {
	takeHiddenWindowMessages(t)
	sendDeviceChange(t)
	if !theHiddenWindow.deviceChanged.Load() {
		t.Error("the hidden window did not hear the device change")
	}
}

// Windows tells of a device the top-level windows that no other owns, shown or
// not. A message-only window is none of them.
func TestHiddenWindowIsToldOfDevices(t *testing.T) {
	takeHiddenWindowMessages(t)
	var topLevelWindows []windows.HWND
	callback := windows.NewCallback(func(window windows.HWND, _ uintptr) uintptr {
		topLevelWindows = append(topLevelWindows, window)
		return 1
	})
	if err := windows.EnumWindows(callback, nil); err != nil {
		t.Fatal(err)
	}
	if !slices.Contains(topLevelWindows, theHiddenWindow.handle) {
		t.Error("the hidden window is no top-level window")
	}
	const gwOwner = 4
	if owner, _, _ := procGetWindow.Call(uintptr(theHiddenWindow.handle), gwOwner); owner != 0 {
		t.Error("the hidden window has an owner")
	}
	if windows.IsWindowVisible(theHiddenWindow.handle) {
		t.Error("the hidden window is shown")
	}
}

func TestHiddenWindowStaysOpen(t *testing.T) {
	takeHiddenWindowMessages(t)
	window := theHiddenWindow.handle
	if r, _, err := procPostMessageW.Call(uintptr(window), _WM_CLOSE, 0, 0); r == 0 {
		t.Fatal(err)
	}
	if err := theHiddenWindow.takeMessages(); err != nil {
		t.Fatal(err)
	}
	if theHiddenWindow.handle != window || !windows.IsWindow(window) {
		t.Error("the hidden window was closed or opened again")
	}
	sendDeviceChange(t)
	if !theHiddenWindow.deviceChanged.Load() {
		t.Error("the hidden window did not hear the device change")
	}
}

func TestHiddenWindowLeavesTheThreadsQuit(t *testing.T) {
	takeHiddenWindowMessages(t)
	_, _, _ = procPostQuitMessage.Call(7)
	if err := theHiddenWindow.takeMessages(); err != nil {
		t.Fatal(err)
	}
	var message _MSG
	r, _, _ := procPeekMessageW.Call(uintptr(unsafe.Pointer(&message)), 0, 0, 0, _PM_REMOVE)
	if r == 0 || message.message != _WM_QUIT || message.wParam != 7 {
		t.Errorf("the thread's message is %#x with %d, want WM_QUIT with 7", message.message, message.wParam)
	}
}

// A window is gone with the thread that opened it, as the main thread of one
// kernel may be before the next kernel polls.
func TestHiddenWindowIsOpenedOnAnotherThread(t *testing.T) {
	first := make(chan windows.HWND)
	go func() {
		// The thread ends with its goroutine, which never unlocks it.
		runtime.LockOSThread()
		if err := theHiddenWindow.takeMessages(); err != nil {
			t.Error(err)
		}
		first <- theHiddenWindow.handle
	}()
	window := <-first
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	theHiddenWindow.deviceChanged.Store(false)
	if err := theHiddenWindow.takeMessages(); err != nil {
		t.Fatal(err)
	}
	if theHiddenWindow.handle == window {
		t.Fatal("the hidden window is the first thread's")
	}
	if !theHiddenWindow.deviceChanged.Load() {
		t.Error("the devices are not to be enumerated again, though none was heard between the threads")
	}
	sendDeviceChange(t)
}

func TestDeviceChangeHasTheDevicesEnumeratedOnce(t *testing.T) {
	takeHiddenWindowMessages(t)
	if err := loadDInput8(); err != nil || !isDInput8DLLAvailable() {
		t.Skip("DirectInput is not available")
	}
	enumerated := 0
	native := &nativeGamepadsDesktop{
		dinput8API: &_IDirectInput8W{vtbl: &_IDirectInput8W_Vtbl{
			EnumDevices: windows.NewCallback(func(api, class, callback, gamepads, flags uintptr) uintptr {
				enumerated++
				return _DI_OK
			}),
		}},
	}
	var list gamepads
	for _, step := range []struct {
		what   string
		change bool
		want   int
	}{
		{"with nothing changed", false, 0},
		{"after a device change", true, 1},
		{"with nothing changed since", false, 1},
	} {
		if step.change {
			sendDeviceChange(t)
		}
		if err := native.update(&list); err != nil {
			t.Fatal(err)
		}
		if enumerated != step.want {
			t.Errorf("%s, the devices were enumerated %d times, want %d", step.what, enumerated, step.want)
		}
	}
}
