//go:build amd64 || arm64

package platformnative

import (
	"math"
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// openTestWindows opens count hidden windows of 320x240 through a window
// system of a plugin of their own, each named as platform names it, pumps
// what their opens report away, and answers the window system and the
// windows, stopping Windows for the plugin as the test ends.
func openTestWindows(t *testing.T, count int) (win32Windows, []platform.Window) {
	t.Helper()
	p := NewPlugin()
	windows := win32Windows{unbuiltWindows: newUnbuiltWindows("Windows"), plugin: p}
	var manager platform.WindowManager
	entry := platform.WindowEntry{Title: t.Name(), Size: platform.Size{Width: 320, Height: 240}, Hidden: true}
	opened := make([]platform.Window, count)
	var openErr error
	platformtest.RunOnMainThread(func() {
		for index := range opened {
			opened[index] = manager.Open(entry)
			if openErr = windows.Open(opened[index], entry); openErr != nil {
				return
			}
		}
		windows.Pump(nil)
	})
	t.Cleanup(func() { platformtest.RunOnMainThread(func() { stopSystem(p) }) })
	if openErr != nil {
		t.Fatal(openErr)
	}
	return windows, opened
}

// TestARealResizeIsReportedInWindowSpaceOnceForTheWindowResizedAlone resizes
// a window's client area for real, twice to the same size, and checks that
// the next pump reports it once, in window space at the window's scale, and
// nothing of the other window, and the pump after it nothing.
func TestARealResizeIsReportedInWindowSpaceOnceForTheWindowResizedAlone(t *testing.T) {
	windows, opened := openTestWindows(t, 2)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	var first, second []platform.WindowChange
	var scale float64
	var resizeErr error

	platformtest.RunOnMainThread(func() {
		scale = float64(win32.DPI(handle)) / win32.DefaultDPI
		width, height := int32(math.Round(400*scale)), int32(math.Round(300*scale))
		for range 2 {
			if resizeErr = win32.SetClientSize(handle, width, height); resizeErr != nil {
				return
			}
		}
		first = windows.Pump(nil)
		second = windows.Pump(nil)
	})

	if resizeErr != nil {
		t.Fatal(resizeErr)
	}
	want := []platform.WindowChange{{
		Kind:            platform.WindowChangeResize,
		Window:          opened[0],
		Size:            platform.Size{Width: 400, Height: 300},
		FramebufferSize: platform.Size{Width: int(math.Round(400 * scale)), Height: int(math.Round(300 * scale))},
		Scale:           float32(scale),
	}}
	if !slices.Equal(first, want) {
		t.Errorf("the pump after the resize appended %v, want %v", first, want)
	}
	if len(second) != 0 {
		t.Errorf("the pump after that appended %v, want nothing", second)
	}
}

// TestThePumpAllocatesNothingThroughResizesFocusAndMinimize gates the window
// system's Pump on Windows at zero allocations through a window's real
// resize, minimize and restore and its focus gained and lost, a pump after
// each, once the changes it appends to have room.
func TestThePumpAllocatesNothingThroughResizesFocusAndMinimize(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	changes := make([]platform.WindowChange, 0, 16)
	var allocations float64
	var failed error

	platformtest.RunOnMainThread(func() {
		width := int32(320)
		run := func() {
			width = 960 - width
			if err := win32.SetClientSize(handle, width, 240); err != nil {
				failed = err
			}
			changes = windows.Pump(changes[:0])
			win32.ShowMinimized(handle)
			changes = windows.Pump(changes)
			win32.ShowRestored(handle)
			changes = windows.Pump(changes)
			for _, message := range [...]uint32{win32.MessageSetFocus, win32.MessageKillFocus} {
				if err := win32.PostMessage(handle, message, 0, 0); err != nil {
					failed = err
				}
			}
			changes = windows.Pump(changes)
		}
		run()
		allocations = testing.AllocsPerRun(50, run)
	})

	if failed != nil {
		t.Fatal(failed)
	}
	if allocations != 0 {
		t.Errorf("a pump through a resize, a minimize, a restore and the focus allocated %v times, want 0", allocations)
	}
	kinds := make([]platform.WindowChangeKind, 0, len(changes))
	for _, change := range changes {
		kinds = append(kinds, change.Kind)
	}
	want := []platform.WindowChangeKind{platform.WindowChangeResize, platform.WindowChangeResize, platform.WindowChangeResize, platform.WindowChangeFocus, platform.WindowChangeFocus}
	if !slices.Equal(kinds, want) {
		t.Errorf("the last pumps appended %v, want a resize, the minimize's, the restore's, and the focus gained and lost", changes)
	}
}
