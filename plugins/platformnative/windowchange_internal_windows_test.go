//go:build amd64 || arm64

package platformnative

import (
	"errors"
	"math"
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
	"golang.org/x/sys/windows"
)

// TestAWindowGoesFullscreenOverItsMonitorAndComesBackAtTheSizeAskedMeanwhile
// checks, against what Windows shows, that a window fullscreen covers its
// monitor's rect, keeps it at a size asked meanwhile, and leaves fullscreen
// where it was, at the size asked; and that a window opened fullscreen
// covers its monitor from the start, reported at its monitor's size. It
// stands in for the suite's test of the same behaviour until Windows
// reports resizes and monitors (cog#1286).
func TestAWindowGoesFullscreenOverItsMonitorAndComesBackAtTheSizeAskedMeanwhile(t *testing.T) {
	p := NewPlugin()
	windowSystem := win32Windows{unbuiltWindows: newUnbuiltWindows("Windows"), plugin: p}
	t.Cleanup(func() { platformtest.RunOnMainThread(func() { stopSystem(p) }) })
	floating := platform.WindowEntry{Title: t.Name(), Size: platform.Size{Width: 320, Height: 240}, Hidden: true}
	fullscreen := floating
	fullscreen.Fullscreen = true
	asked := fullscreen
	asked.Size = platform.Size{Width: 400, Height: 300}
	back := asked
	back.Fullscreen = false
	var window platform.Window
	var floatingBefore, fullscreenRectangle, keptRectangle, backRectangle, monitor, openedRectangle, openedMonitor desktopRectangle
	var backWidth, backHeight int32
	var scale float64
	var opened []platform.WindowChange
	var errs []error

	platformtest.RunOnMainThread(func() {
		errs = append(errs, windowSystem.Open(window, floating))
		handle, _ := WindowHandle(p, window)
		scale = float64(win32.DPI(handle)) / win32.DefaultDPI
		floatingBefore = windowRectangle(handle)
		errs = append(errs, windowSystem.Change(window, floating, fullscreen))
		fullscreenRectangle = windowRectangle(handle)
		monitor = monitorRectangle(handle)
		errs = append(errs, windowSystem.Change(window, fullscreen, asked))
		keptRectangle = windowRectangle(handle)
		errs = append(errs, windowSystem.Change(window, asked, back))
		backRectangle = windowRectangle(handle)
		backWidth, backHeight = win32.ClientSize(handle)
		errs = append(errs, windowSystem.Close(window))
		windowSystem.Pump(nil)

		errs = append(errs, windowSystem.Open(window, fullscreen))
		handle, _ = WindowHandle(p, window)
		openedRectangle = windowRectangle(handle)
		openedMonitor = monitorRectangle(handle)
		opened = windowSystem.Pump(nil)
	})

	for _, err := range errs {
		if err != nil {
			t.Fatal(err)
		}
	}
	if fullscreenRectangle != monitor {
		t.Errorf("the window fullscreen is at %v, want its monitor's %v", fullscreenRectangle, monitor)
	}
	if keptRectangle != monitor {
		t.Errorf("the window fullscreen went to %v at a size asked, want it kept at %v", keptRectangle, monitor)
	}
	if backWidth != int32(math.Round(float64(asked.Size.Width)*scale)) || backHeight != int32(math.Round(float64(asked.Size.Height)*scale)) {
		t.Errorf("the window left fullscreen with a client area of %vx%v, want the size asked, %v, at scale %v", backWidth, backHeight, asked.Size, scale)
	}
	if backRectangle.left != floatingBefore.left || backRectangle.top != floatingBefore.top {
		t.Errorf("the window left fullscreen at %v, want it where it was, %v", backRectangle, floatingBefore)
	}
	if openedRectangle != openedMonitor {
		t.Errorf("the window opened fullscreen is at %v, want its monitor's %v", openedRectangle, openedMonitor)
	}
	wantSize := platform.Size{Width: int(math.Round(float64(openedMonitor.right-openedMonitor.left) / scale)), Height: int(math.Round(float64(openedMonitor.bottom-openedMonitor.top) / scale))}
	if len(opened) != 1 || opened[0].Kind != platform.WindowChangeOpened || opened[0].Size != wantSize {
		t.Errorf("the pump reported %v, want the window opened fullscreen at %v", opened, wantSize)
	}
}

// TestATitleChangeAllocatesNothing gates Change at zero allocations through
// a title changed back and forth, as a game showing its frame rate there
// changes it every frame, once the title's text has room.
func TestATitleChangeAllocatesNothing(t *testing.T) {
	p := NewPlugin()
	windowSystem := win32Windows{unbuiltWindows: newUnbuiltWindows("Windows"), plugin: p}
	t.Cleanup(func() { platformtest.RunOnMainThread(func() { stopSystem(p) }) })
	first := platform.WindowEntry{Title: "60 frames a second", Size: platform.Size{Width: 320, Height: 240}, Hidden: true}
	second := first
	second.Title = "59 frames a second"
	var window platform.Window
	var openErr, changeErr error
	var allocations float64

	platformtest.RunOnMainThread(func() {
		if openErr = windowSystem.Open(window, first); openErr != nil {
			return
		}
		allocations = testing.AllocsPerRun(100, func() {
			changeErr = errors.Join(changeErr, windowSystem.Change(window, first, second), windowSystem.Change(window, second, first))
		})
	})

	if openErr != nil || changeErr != nil {
		t.Fatal(errors.Join(openErr, changeErr))
	}
	if allocations != 0 {
		t.Errorf("a title changed and back allocated %v times, want 0", allocations)
	}
}

// desktopRectangle is a RECT, a rect on the desktop in pixels, as the test
// reads one.
type desktopRectangle struct{ left, top, right, bottom int32 }

// windowRectangle answers handle's rect on the desktop, its frame included.
func windowRectangle(handle win32.Window) desktopRectangle {
	var read desktopRectangle
	_, _, _ = windows.NewLazySystemDLL("user32.dll").NewProc("GetWindowRect").Call(uintptr(handle), uintptr(unsafe.Pointer(&read)))
	return read
}

// monitorRectangle answers the rect of the monitor nearest handle, on the
// desktop.
func monitorRectangle(handle win32.Window) desktopRectangle {
	const nearestMonitor = 2
	user32 := windows.NewLazySystemDLL("user32.dll")
	monitor, _, _ := user32.NewProc("MonitorFromWindow").Call(uintptr(handle), nearestMonitor)
	var information struct {
		size     uint32
		monitor  desktopRectangle
		workArea desktopRectangle
		flags    uint32
	}
	information.size = uint32(unsafe.Sizeof(information))
	_, _, _ = user32.NewProc("GetMonitorInfoW").Call(monitor, uintptr(unsafe.Pointer(&information)))
	return information.monitor
}
