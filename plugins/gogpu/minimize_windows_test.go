package gogpu_test

import (
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
	"golang.org/x/sys/windows"
)

// user32 is the system's user32.dll, which the test finds and minimizes the
// window with, since the gogpu plugin tells no native handle.
var user32 = windows.NewLazySystemDLL("user32.dll")

// findWindow is user32's FindWindowW, which finds a window by its title.
var findWindow = user32.NewProc("FindWindowW")

// showWindowAsync is user32's ShowWindowAsync, which posts the show command
// to the window's own thread, the main thread here, rather than waiting on
// it.
var showWindowAsync = user32.NewProc("ShowWindowAsync")

const (
	// swShowMinNoActive minimizes a window without activating another.
	swShowMinNoActive = 7
	// swShowNoActivate restores a window without activating it.
	swShowNoActivate = 4
)

func TestAMinimizedWindowIsZeroSizedAndHasNoFramebufferUntilRestored(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	window := h.openShownWindow()
	title, err := windows.UTF16PtrFromString(testWindow.Title)
	if err != nil {
		t.Fatal(err)
	}
	native, _, _ := findWindow.Call(0, uintptr(unsafe.Pointer(title)))
	if native == 0 {
		t.Fatalf("no window is titled %q", testWindow.Title)
	}
	var framebufferBefore platform.Size
	h.pump(func(manager *platform.WindowManager) { framebufferBefore = manager.FramebufferSize(window) })

	showWindowAsync.Call(native, swShowMinNoActive)

	if !h.pumpUntil(func(manager *platform.WindowManager) bool {
		return manager.Size(window) == platform.Size{} && manager.FramebufferSize(window) == platform.Size{}
	}) {
		t.Fatalf("no pump in 2s reported the minimized window 0x0")
	}
	for range 3 {
		h.draw(func(event gfx.DrawEvent, device gfx.Device) {
			if view := device.Framebuffer(event.Frame, window); view != (gfx.TextureView{}) {
				t.Errorf("the minimized window had framebuffer %v, want none", view)
			}
		})
	}

	showWindowAsync.Call(native, swShowNoActivate)

	if !h.pumpUntil(func(manager *platform.WindowManager) bool {
		return manager.FramebufferSize(window) == framebufferBefore
	}) {
		t.Fatalf("no pump in 2s reported the restored window's framebuffer back at %v", framebufferBefore)
	}
	h.drawFrame(window, nil)
}
