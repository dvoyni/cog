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
// whose layer is its native handle, and the cursor last asked for it.
type openedWindow struct {
	window platform.Window
	handle sdl.Window
	id     sdl.WindowID
	view   sdl.MetalView
	cursor platform.CursorRequest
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
	opened := openedWindow{window: window, handle: handle, id: sdl.GetWindowID(handle)}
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

// SetCursor applies cursor to window. Its mode SDL applies at once, and
// keeps to the window's focus: Confined grabs the mouse, confining it to the
// window, and Locked puts it in relative mode, hidden and held in place; a
// mode SDL refuses is no error, and EffectiveCursorMode reads Normal. Its
// shape and visibility are kept for the window, since SDL's are
// process-wide, and shown while the pointer is over it: at once, if it is
// there, and else as it enters. Every shape is a system cursor of SDL's on
// every system, macOS's diagonal resizes and wait included, the default its
// default cursor. It answers an error for a window not open, and where SDL
// has no cursor of the shape.
func (w windowSystem) SetCursor(window platform.Window, cursor platform.CursorRequest) error {
	changed := w.opened(window)
	if changed == nil {
		return fmt.Errorf("sdl3: setting the cursor of %v, which is not open", window)
	}
	if _, err := w.systemCursor(cursor.Shape); err != nil {
		return err
	}
	changed.cursor = cursor
	sdl.SetWindowMouseGrab(changed.handle, cursor.Mode == platform.CursorModeConfined)
	sdl.SetWindowRelativeMouseMode(changed.handle, cursor.Mode == platform.CursorModeLocked)
	if changed.id == w.plugin.pointerOver {
		w.showCursor(*changed)
	}
	return nil
}

// EffectiveCursorMode answers the cursor mode SDL has in force in window:
// the mode asked, Locked while the window has the keyboard's focus and SDL
// holds it in relative mode, Confined while SDL has the mouse grabbed to it,
// which it has only with the focus, and Normal otherwise, as where SDL
// refused the mode asked, and for a window not open.
// SDL tells a refusal of relative mode only as it is asked, so a lock asked
// while the window lacks the focus that SDL refuses as the focus returns
// reads Locked. On Wayland it is an estimate: the compositor holds a lock or
// a confinement only while the pointer is over the window, and SDL does not
// tell whether it does.
func (w windowSystem) EffectiveCursorMode(window platform.Window) platform.CursorMode {
	opened := w.opened(window)
	if opened == nil {
		return platform.CursorModeNormal
	}
	switch opened.cursor.Mode {
	case platform.CursorModeLocked:
		const lockedInForce = sdl.WindowInputFocus | sdl.WindowMouseRelativeMode
		if sdl.GetWindowFlags(opened.handle)&lockedInForce == lockedInForce {
			return platform.CursorModeLocked
		}
	case platform.CursorModeConfined:
		if sdl.GetWindowMouseGrab(opened.handle) {
			return platform.CursorModeConfined
		}
	}
	return platform.CursorModeNormal
}

// MonitorMetrics answers false: reading a window's monitor is not built yet.
func (windowSystem) MonitorMetrics(platform.Window) (platform.MonitorMetrics, bool) {
	return platform.MonitorMetrics{}, false
}

// SetCursorPosition moves the cursor to position in window's window space,
// warping it to the SDL window coordinates position covers, and drops the
// mouse motion SDL queues for the warp, so that the move is no pointer move.
// It answers SDL's error where the system refuses, as a Wayland compositor
// without pointer warping does, and an error for a window not open.
func (w windowSystem) SetCursorPosition(window platform.Window, position platform.Point) error {
	moved := w.opened(window)
	if moved == nil {
		return fmt.Errorf("sdl3: moving the cursor in %v, which is not open", window)
	}
	handle := moved.handle
	perUnit := windowSpacePerUnit(sdl.GetWindowPixelDensity(handle), sdl.GetWindowDisplayScale(handle))
	// SDL_WarpMouseInWindow answers nothing, and sets SDL's error where it
	// fails.
	sdl.ClearError()
	sdl.WarpMouseInWindow(handle, float32(float64(position.X)/perUnit), float32(float64(position.Y)/perUnit))
	failure := sdl.GetError()
	sdl.FlushEvent(sdl.EventMouseMotion)
	if failure != "" {
		return fmt.Errorf("sdl3: moving the cursor in %v: %s", window, failure)
	}
	return nil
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
	if closed.id == w.plugin.pointerOver {
		w.plugin.pointerOver = 0
	}
	w.plugin.windows = slices.Delete(w.plugin.windows, index, index+1)
	w.plugin.changes = slices.DeleteFunc(w.plugin.changes, func(change platform.WindowChange) bool { return change.Window == window })
	destroy(closed)
	return nil
}

// Pump appends to changes what Open reported since the last Pump, then
// drains SDL's events with SDL_PollEvent, which never waits, appending the
// user's close of each window open, and answers it. As the pointer enters a
// window open, it shows the cursor last asked for it. An event of no window
// open, one closed since SDL queued it, is dropped, as is every event it does
// not handle yet.
func (w windowSystem) Pump(changes []platform.WindowChange) []platform.WindowChange {
	changes = append(changes, w.plugin.changes...)
	w.plugin.changes = w.plugin.changes[:0]
	var event sdl.Event
	for sdl.PollEvent(&event) {
		switch event.Type {
		case sdl.EventWindowMouseEnter:
			if entered := w.openedByID(event.Window().WindowID); entered != nil {
				w.plugin.pointerOver = entered.id
				w.showCursor(*entered)
			}
		case sdl.EventWindowMouseLeave:
			if event.Window().WindowID == w.plugin.pointerOver {
				w.plugin.pointerOver = 0
			}
		case sdl.EventWindowCloseRequested:
			if requested := w.openedByID(event.Window().WindowID); requested != nil {
				changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: requested.window})
			}
		}
	}
	return changes
}

// find answers the index of window among the windows open, or -1.
func (w windowSystem) find(window platform.Window) int {
	return slices.IndexFunc(w.plugin.windows, func(opened openedWindow) bool { return opened.window == window })
}

// opened answers window among the windows open, or nil, valid until a window
// opens or closes.
func (w windowSystem) opened(window platform.Window) *openedWindow {
	if index := w.find(window); index >= 0 {
		return &w.plugin.windows[index]
	}
	return nil
}

// openedByID answers the window open SDL's events name by id, or nil, valid
// until a window opens or closes.
func (w windowSystem) openedByID(id sdl.WindowID) *openedWindow {
	if index := slices.IndexFunc(w.plugin.windows, func(opened openedWindow) bool { return opened.id == id }); index >= 0 {
		return &w.plugin.windows[index]
	}
	return nil
}

// systemCursors is SDL's system cursor for each cursor shape but the default,
// which is SDL's default cursor.
var systemCursors = [...]sdl.SystemCursor{
	platform.CursorShapePointer:                  sdl.SystemCursorPointer,
	platform.CursorShapeText:                     sdl.SystemCursorText,
	platform.CursorShapeCrosshair:                sdl.SystemCursorCrosshair,
	platform.CursorShapeMove:                     sdl.SystemCursorMove,
	platform.CursorShapeResizeNorthSouth:         sdl.SystemCursorNSResize,
	platform.CursorShapeResizeEastWest:           sdl.SystemCursorEWResize,
	platform.CursorShapeResizeNorthwestSoutheast: sdl.SystemCursorNWSEResize,
	platform.CursorShapeResizeNortheastSouthwest: sdl.SystemCursorNESWResize,
	platform.CursorShapeNotAllowed:               sdl.SystemCursorNotAllowed,
	platform.CursorShapeWait:                     sdl.SystemCursorWait,
}

// systemCursor answers SDL's cursor of shape: SDL's default cursor for the
// default shape, and else the system cursor made the first time it is asked
// and kept until SDL stops, which destroys it, or an error where SDL has
// none.
func (w windowSystem) systemCursor(shape platform.CursorShape) (sdl.Cursor, error) {
	switch {
	case shape == platform.CursorShapeDefault:
		return sdl.GetDefaultCursor(), nil
	case int(shape) >= len(systemCursors):
		return 0, fmt.Errorf("sdl3: SDL has no cursor of the shape %d", shape)
	}
	if w.plugin.cursors[shape] == 0 {
		w.plugin.cursors[shape] = sdl.CreateSystemCursor(systemCursors[shape])
		if w.plugin.cursors[shape] == 0 {
			return 0, fmt.Errorf("sdl3: SDL has no cursor of the shape %d: %s", shape, sdl.GetError())
		}
	}
	return w.plugin.cursors[shape], nil
}

// showCursor shows opened's cursor over SDL's windows: its shape, and its
// visibility. Every shape SetCursor took has its cursor made, and the
// default's is SDL's own, so it meets no error.
func (w windowSystem) showCursor(opened openedWindow) {
	cursor, _ := w.systemCursor(opened.cursor.Shape)
	sdl.SetCursor(cursor)
	if opened.cursor.Hidden {
		sdl.HideCursor()
	} else {
		sdl.ShowCursor()
	}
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
