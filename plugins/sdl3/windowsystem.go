//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3

import (
	"errors"
	"fmt"
	"math"
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sdl3/internal/sdl"
)

// defaultWidth and defaultHeight are the size Open gives a window whose entry
// has a zero width or height, in window space, the gogpu plugin's default.
const (
	defaultWidth  = 800
	defaultHeight = 600
)

// windowSystems is the window system of each of SDL's video drivers on a
// desktop, by its name.
var windowSystems = map[string]platform.WindowSystem{
	"windows": platform.WindowSystemWindows,
	"x11":     platform.WindowSystemX11,
	"wayland": platform.WindowSystemWayland,
	"cocoa":   platform.WindowSystemMacOS,
}

// openedWindow is one window the window system opened: platform's name for
// it, SDL's window, the ID SDL's events name it by, on macOS the Metal view
// whose layer is its native handle, and how many points of window space one
// unit of its SDL window coordinates covers.
type openedWindow struct {
	window  platform.Window
	handle  sdl.Window
	id      sdl.WindowID
	view    sdl.MetalView
	perUnit float64
}

// toWindowSpace answers x and y, in opened's SDL window coordinates, in its
// window space.
func (opened openedWindow) toWindowSpace(x, y float32) platform.Point {
	return platform.Point{X: float32(float64(x) * opened.perUnit), Y: float32(float64(y) * opened.perUnit)}
}

// windowSystem is the plugin's platform.WindowsSocket: it opens and closes
// SDL's windows and pumps SDL's events, reporting each window opened and the
// user's close of each. platform calls it on the main thread alone.
type windowSystem struct {
	// plugin holds the windows open and what the next Pump reports.
	plugin *Plugin
}

// Open opens window through SDL, starting SDL's video first unless it is
// started, at entry's title, size and fullscreen, at 800x600 for a zero width
// or height, resizable, its framebuffer at the display's density, and shows
// it unless entry hides it. The size is asked in window space: SDL's window
// coordinates times the window's pixel density, over its display scale,
// which is an identity on macOS and Wayland and a division by the scale on
// Windows and X11. It reports the window open from the next Pump, at its size
// in window space, its framebuffer's in pixels, its display scale, and its
// native handle: the HINSTANCE and HWND on Windows, the Display* and the
// window's XID on X11, the wl_display* and wl_surface* on Wayland, and on
// macOS 0 and the CAMetalLayer of a Metal view Open adds to the window, which
// Close destroys. SDL's video driver says which system it is; a driver of
// none, as SDL's dummy and offscreen ones, names none, with Display and
// Window 0. The user's close of the window is reported from a later Pump,
// and keeps it open.
func (w windowSystem) Open(window platform.Window, entry platform.WindowEntry) error {
	if err := startVideo(); err != nil {
		return err
	}
	width, height := entry.Size.Width, entry.Size.Height
	if width <= 0 || height <= 0 {
		width, height = defaultWidth, defaultHeight
	}
	flags := sdl.WindowHidden | sdl.WindowResizable | sdl.WindowHighPixelDensity
	if entry.Fullscreen {
		flags |= sdl.WindowFullscreen
	}
	handle := sdl.CreateWindow(entry.Title, int32(width), int32(height), flags)
	if handle == 0 {
		return fmt.Errorf("sdl3: opening a window: %s", sdl.GetError())
	}
	scale := sdl.GetWindowDisplayScale(handle)
	perUnit := windowSpacePerUnit(sdl.GetWindowPixelDensity(handle), scale)
	if !entry.Fullscreen && perUnit != 1 {
		sdl.SetWindowSize(handle, int32(math.Round(float64(width)/perUnit)), int32(math.Round(float64(height)/perUnit)))
	}
	opened := openedWindow{window: window, handle: handle, id: sdl.GetWindowID(handle), perUnit: perUnit}
	native, err := nativeHandle(&opened)
	if err == nil && !entry.Hidden && !sdl.ShowWindow(handle) {
		err = fmt.Errorf("sdl3: showing a window: %s", sdl.GetError())
	}
	if err != nil {
		destroy(opened)
		return err
	}
	w.plugin.windows = append(w.plugin.windows, opened)
	widthInUnits, heightInUnits, _ := sdl.GetWindowSize(handle)
	framebufferWidth, framebufferHeight, _ := sdl.GetWindowSizeInPixels(handle)
	w.plugin.changes = append(w.plugin.changes, platform.WindowChange{
		Kind:   platform.WindowChangeOpened,
		Window: window,
		Size: platform.Size{
			Width:  int(math.Round(float64(widthInUnits) * perUnit)),
			Height: int(math.Round(float64(heightInUnits) * perUnit)),
		},
		FramebufferSize: platform.Size{Width: int(framebufferWidth), Height: int(framebufferHeight)},
		Scale:           scale,
		Native:          native,
	})
	return nil
}

// Change answers an error: changing an open window's title, size,
// fullscreen or visibility is not built yet.
func (windowSystem) Change(window platform.Window, _, _ platform.WindowEntry) error {
	return fmt.Errorf("sdl3: changing %v after it opened is not built yet", window)
}

// SetCursor answers an error: setting a window's cursor is not built yet.
func (windowSystem) SetCursor(window platform.Window, _ platform.CursorRequest) error {
	return fmt.Errorf("sdl3: setting the cursor of %v is not built yet", window)
}

// EffectiveCursorMode answers Normal, the mode in force while SetCursor
// applies none.
func (windowSystem) EffectiveCursorMode(platform.Window) platform.CursorMode {
	return platform.CursorModeNormal
}

// MonitorMetrics answers false: reading a window's monitor is not built yet.
func (windowSystem) MonitorMetrics(platform.Window) (platform.MonitorMetrics, bool) {
	return platform.MonitorMetrics{}, false
}

// SetCursorPosition answers an error: moving the cursor is not built yet.
func (windowSystem) SetCursorPosition(window platform.Window, _ platform.Point) error {
	return fmt.Errorf("sdl3: moving the cursor in %v is not built yet", window)
}

// Close destroys window's SDL window at once, its Metal view first on macOS,
// and drops what the next Pump would have reported of it; SDL's events of it
// still queued are dropped as they are pumped. It reports nothing, as
// platform.WindowsSocket says; a window not open is left alone.
func (w windowSystem) Close(window platform.Window) error {
	index := w.find(window)
	if index < 0 {
		return nil
	}
	closed := w.plugin.windows[index]
	w.plugin.windows = slices.Delete(w.plugin.windows, index, index+1)
	w.plugin.changes = slices.DeleteFunc(w.plugin.changes, func(change platform.WindowChange) bool { return change.Window == window })
	destroy(closed)
	return nil
}

// Pump appends to changes what Open reported since the last Pump, then
// drains SDL's events with SDL_PollEvent, which never waits, appending the
// user's close of each window open, and answers it; the keyboard's and the
// mouse's events it leaves to the input source's next AppendChanges. An
// event of no window open, one closed since SDL queued it, is dropped, as is
// every event it does not report yet. Until the input source's first
// AppendChanges it drops what the Pump before it left uncollected there, so
// a kernel that never runs input's ProcessInput keeps nothing of it.
func (w windowSystem) Pump(changes []platform.WindowChange) []platform.WindowChange {
	if !w.plugin.inputCollected {
		w.plugin.inputChanges = w.plugin.inputChanges[:0]
	}
	changes = append(changes, w.plugin.changes...)
	w.plugin.changes = w.plugin.changes[:0]
	var event sdl.Event
	for sdl.PollEvent(&event) {
		if event.Type != sdl.EventWindowCloseRequested {
			inputSource(w).report(&event)
			continue
		}
		if opened, found := w.findID(event.Window().WindowID); found {
			changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: opened.window})
		}
	}
	return changes
}

// find answers the index of window among the windows open, or -1.
func (w windowSystem) find(window platform.Window) int {
	return slices.IndexFunc(w.plugin.windows, func(opened openedWindow) bool { return opened.window == window })
}

// findID answers the window open that SDL's events name by id, and whether
// one is.
func (w windowSystem) findID(id sdl.WindowID) (openedWindow, bool) {
	index := slices.IndexFunc(w.plugin.windows, func(opened openedWindow) bool { return opened.id == id })
	if index < 0 {
		return openedWindow{}, false
	}
	return w.plugin.windows[index], true
}

// windowSpacePerUnit answers how many points of window space one unit of a
// window's SDL window coordinates covers: its pixel density over its display
// scale, or 1 where SDL could not tell them.
func windowSpacePerUnit(density, scale float32) float64 {
	if density <= 0 || scale <= 0 {
		return 1
	}
	return float64(density) / float64(scale)
}

// nativeHandle answers opened's native handle for the window system of SDL's
// video driver, adding to opened, on macOS, the Metal view whose layer it
// names. It answers an error when SDL names no window for a window system.
func nativeHandle(opened *openedWindow) (platform.NativeHandle, error) {
	driver := sdl.GetCurrentVideoDriver()
	native := platform.NativeHandle{System: windowSystems[driver]}
	properties := sdl.GetWindowProperties(opened.handle)
	switch native.System {
	case platform.WindowSystemWindows:
		native.Display = sdl.GetPointerProperty(properties, sdl.PropWindowWin32InstancePointer, 0)
		native.Window = sdl.GetPointerProperty(properties, sdl.PropWindowWin32HWNDPointer, 0)
	case platform.WindowSystemX11:
		native.Display = sdl.GetPointerProperty(properties, sdl.PropWindowX11DisplayPointer, 0)
		native.Window = uintptr(sdl.GetNumberProperty(properties, sdl.PropWindowX11WindowNumber, 0))
	case platform.WindowSystemWayland:
		native.Display = sdl.GetPointerProperty(properties, sdl.PropWindowWaylandDisplayPointer, 0)
		native.Window = sdl.GetPointerProperty(properties, sdl.PropWindowWaylandSurfacePointer, 0)
	case platform.WindowSystemMacOS:
		opened.view = sdl.MetalCreateView(opened.handle)
		if opened.view != 0 {
			native.Window = sdl.MetalGetLayer(opened.view)
		}
	default:
		return native, nil
	}
	if native.Window == 0 {
		return native, errors.New("sdl3: SDL's " + driver + " driver names no native window: " + sdl.GetError())
	}
	return native, nil
}

// destroy destroys opened's SDL window, its Metal view first.
func destroy(opened openedWindow) {
	if opened.view != 0 {
		sdl.MetalDestroyView(opened.view)
	}
	sdl.DestroyWindow(opened.handle)
}
