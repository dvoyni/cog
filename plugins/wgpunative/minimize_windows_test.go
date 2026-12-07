//go:build amd64 || arm64

package wgpunative_test

import (
	"syscall"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
)

// showWindowAsync is user32's ShowWindowAsync, which posts the show command
// to the window's own thread, the main thread here, rather than waiting on
// it.
var showWindowAsync = syscall.NewLazyDLL("user32.dll").NewProc("ShowWindowAsync")

const (
	// swShowMinNoActive minimizes a window without activating another.
	swShowMinNoActive = 7
	// swShowNoActivate restores a window without activating it.
	swShowNoActivate = 4
)

// TestAMinimizedWindowIsZeroSizedAndHasNoFramebufferUntilRestored minimizes
// a window drawn every beat, through its HWND, the native handle
// platformnative tells, as the user does: it is 0x0, gfx acquires nothing of
// it, and once restored it is drawn again at its framebuffer as before.
// platformtest's test of the same subject covers the other systems, as
// Windows alone is minimized here.
func TestAMinimizedWindowIsZeroSizedAndHasNoFramebufferUntilRestored(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	windows := h.openShownWindows(1)
	window := windows[0]
	h.mustDrawUntilFramed(windows, nil)
	var native platform.NativeHandle
	var framebufferBefore platform.Size
	h.pump(func(manager *platform.WindowManager) {
		native = manager.Native(window)
		framebufferBefore = manager.FramebufferSize(window)
	})

	showWindowAsync.Call(native.Window, swShowMinNoActive)

	if !h.pumpUntil(func(manager *platform.WindowManager) bool {
		return manager.Size(window) == platform.Size{} && manager.FramebufferSize(window) == platform.Size{}
	}) {
		t.Fatal("no pump in 5s reported the minimized window 0x0")
	}
	h.checkUnframed(window, 3, "minimized")

	showWindowAsync.Call(native.Window, swShowNoActivate)

	if !h.pumpUntil(func(manager *platform.WindowManager) bool {
		return manager.FramebufferSize(window) == framebufferBefore
	}) {
		t.Fatalf("no pump in 5s reported the restored window's framebuffer back at %v", framebufferBefore)
	}
	h.mustDrawUntilFramed(windows, nil)
}
