//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3

import (
	"errors"
	"fmt"
	"math"
	"slices"

	"github.com/dvoyni/cog/plugins/input"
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
// whose layer is its native handle, its sizes as last reported, and what the
// monitor it is on measures, as last read.
type openedWindow struct {
	window       platform.Window
	handle       sdl.Window
	id           sdl.WindowID
	view         sdl.MetalView
	sizes        windowSizes
	monitor      platform.MonitorMetrics
	monitorKnown bool
}

// toWindowSpace answers x and y, in opened's SDL window coordinates, in its
// window space, at its scale as last reported.
func (opened *openedWindow) toWindowSpace(x, y float32) platform.Point {
	perUnit := opened.sizes.perUnit
	return platform.Point{X: float32(float64(x) * perUnit), Y: float32(float64(y) * perUnit)}
}

// windowSizes is a window's size in window space, its framebuffer's in
// pixels, its scale, and how many points of window space one unit of its SDL
// window coordinates covers, which converts the mouse's positions.
type windowSizes struct {
	size, framebuffer platform.Size
	scale             float32
	perUnit           float64
}

// windowSystem is the plugin's platform.WindowsSocket: it opens, changes and
// closes SDL's windows, keeps the monitor each is on, and pumps SDL's events,
// reporting each window opened, its resizes and focus, and the user's close
// of it. platform calls it on the main thread alone.
type windowSystem struct {
	// plugin holds the windows open and what the next Pump reports.
	plugin *Plugin
}

// Open opens window through SDL, starting SDL's video first unless it is
// started, at entry's title, size and fullscreen, at 800x600 for a zero width
// or height, resizable, its framebuffer at the display's density, and shows
// and raises it unless entry hides it; the system may still keep it behind
// others, as macOS does a bare binary started from a terminal. The size is
// asked in window space: SDL's window coordinates times the window's pixel
// density, over its display scale, which is an identity on macOS and Wayland
// and a division by the scale on Windows and X11. It reports the window open
// from the next Pump, at its size in window space, its framebuffer's in
// pixels, its display scale, and its native handle: the HINSTANCE and HWND on
// Windows, the Display* and the window's XID on X11, the wl_display* and
// wl_surface* on Wayland, and on macOS 0 and the CAMetalLayer of a Metal view
// Open adds to the window, which Close destroys. SDL's video driver says
// which system it is; a driver of none, as SDL's dummy and offscreen ones,
// names none, with Display and Window 0. Later Pumps report its resizes, its
// scale's changes, its gains and losses of the focus, and the user's close of
// it, which keeps it open. The monitor it is on is read as it opens, for
// MonitorMetrics to answer.
func (w windowSystem) Open(window platform.Window, entry platform.WindowEntry) error {
	if err := startVideo(); err != nil {
		return err
	}
	size := entry.Size
	if size.Width <= 0 || size.Height <= 0 {
		size = platform.Size{Width: defaultWidth, Height: defaultHeight}
	}
	flags := sdl.WindowHidden | sdl.WindowResizable | sdl.WindowHighPixelDensity
	if entry.Fullscreen {
		flags |= sdl.WindowFullscreen
	}
	handle := sdl.CreateWindow(entry.Title, int32(size.Width), int32(size.Height), flags)
	if handle == 0 {
		return fmt.Errorf("sdl3: opening a window: %s", sdl.GetError())
	}
	if !entry.Fullscreen {
		setSize(handle, size)
	}
	opened := openedWindow{window: window, handle: handle, id: sdl.GetWindowID(handle)}
	native, err := nativeHandle(&opened)
	if err == nil && !entry.Hidden {
		if !sdl.ShowWindow(handle) {
			err = fmt.Errorf("sdl3: showing a window: %s", sdl.GetError())
		} else {
			sdl.RaiseWindow(handle)
		}
	}
	if err != nil {
		destroy(opened)
		return err
	}
	opened.sizes = readSizes(handle)
	opened.monitor, opened.monitorKnown = readMonitor(handle)
	w.plugin.windows = append(w.plugin.windows, opened)
	w.plugin.changes = append(w.plugin.changes, platform.WindowChange{
		Kind:            platform.WindowChangeOpened,
		Window:          window,
		Size:            opened.sizes.size,
		FramebufferSize: opened.sizes.framebuffer,
		Scale:           opened.sizes.scale,
		Native:          native,
	})
	return nil
}

// Change applies to window's SDL window what differs between previous and
// next: it shows the window first, sets its title, leaves fullscreen before
// resizing and enters it after, and hides the window last. The size, asked
// in window space as Open asks it, is applied only to a window not
// fullscreen, and again each time it leaves fullscreen; a zero width or
// height leaves it as it is. SDL applies a size or fullscreen later on some
// systems, and a later Pump reports the resize. It answers an error for a
// window not open, and one naming each step SDL refused, having tried the
// rest.
func (w windowSystem) Change(window platform.Window, previous, next platform.WindowEntry) error {
	index := w.find(window)
	if index < 0 {
		return fmt.Errorf("sdl3: changing %v, which is not open", window)
	}
	handle := w.plugin.windows[index].handle
	var refused []error
	refuse := func(step string) {
		refused = append(refused, fmt.Errorf("sdl3: %s %v: %s", step, window, sdl.GetError()))
	}
	if previous.Hidden && !next.Hidden && !sdl.ShowWindow(handle) {
		refuse("showing")
	}
	if previous.Title != next.Title && !sdl.SetWindowTitle(handle, next.Title) {
		refuse("setting the title of")
	}
	if previous.Fullscreen && !next.Fullscreen && !sdl.SetWindowFullscreen(handle, false) {
		refuse("leaving fullscreen in")
	}
	resize := !next.Fullscreen && (previous.Fullscreen || previous.Size != next.Size) && next.Size.Width > 0 && next.Size.Height > 0
	if resize && !setSize(handle, next.Size) {
		refuse("resizing")
	}
	if !previous.Fullscreen && next.Fullscreen && !sdl.SetWindowFullscreen(handle, true) {
		refuse("entering fullscreen in")
	}
	if !previous.Hidden && next.Hidden && !sdl.HideWindow(handle) {
		refuse("hiding")
	}
	return errors.Join(refused...)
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

// MonitorMetrics answers what the monitor window is on measures, as last
// read: as the window opened, and again each time SDL reported it moved to
// another display, its display scale changed, or a display's mode or content
// scale changed, not at each call. The monitor is the display holding the
// window's centre, on Wayland the output the window entered last; its size
// is its desktop mode's in pixels, and its scale its content scale times its
// pixel density. X11 gives every monitor of a screen one content scale. It
// answers false while SDL cannot tell, and for a window not open.
func (w windowSystem) MonitorMetrics(window platform.Window) (platform.MonitorMetrics, bool) {
	index := w.find(window)
	if index < 0 {
		return platform.MonitorMetrics{}, false
	}
	opened := &w.plugin.windows[index]
	return opened.monitor, opened.monitorKnown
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
// drains SDL's events with SDL_PollEvent, which never waits, appending what
// they change of each window open, in the order SDL sent them: the user's
// close, its gains and losses of the focus, which the input source's next
// AppendChanges reports too, in order with the keys, and its sizes, which a
// resize, a change of its pixel size and a change of its display scale
// report when they differ from the sizes last reported. A move to another display, a
// change of the window's display scale and a change of a display's mode or
// content scale have the monitor read anew. An event of no window open, one
// closed since SDL queued it, is dropped. Every other event is the input
// source's, the keyboard's and the mouse's of which its next AppendChanges
// reports; until its first AppendChanges, Pump drops what the Pump before it
// left uncollected there, so a kernel that never runs input's ProcessInput
// keeps nothing of it.
func (w windowSystem) Pump(changes []platform.WindowChange) []platform.WindowChange {
	if !w.plugin.inputCollected {
		w.plugin.inputChanges = w.plugin.inputChanges[:0]
	}
	changes = append(changes, w.plugin.changes...)
	w.plugin.changes = w.plugin.changes[:0]
	var event sdl.Event
	for sdl.PollEvent(&event) {
		switch event.Type {
		case sdl.EventDisplayDesktopModeChanged, sdl.EventDisplayCurrentModeChanged, sdl.EventDisplayContentScaleChanged:
			for index := range w.plugin.windows {
				opened := &w.plugin.windows[index]
				opened.monitor, opened.monitorKnown = readMonitor(opened.handle)
			}
		case sdl.EventWindowCloseRequested:
			if opened := w.findID(event.Window().WindowID); opened != nil {
				changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: opened.window})
			}
		case sdl.EventWindowFocusGained, sdl.EventWindowFocusLost:
			if opened := w.findID(event.Window().WindowID); opened != nil {
				focused := event.Type == sdl.EventWindowFocusGained
				changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: opened.window, Focused: focused})
				w.plugin.inputChanges = append(w.plugin.inputChanges, input.Change{Kind: input.ChangeFocus, Window: opened.window, Focused: focused})
			}
		case sdl.EventWindowDisplayChanged, sdl.EventWindowDisplayScaleChanged:
			if opened := w.findID(event.Window().WindowID); opened != nil {
				opened.monitor, opened.monitorKnown = readMonitor(opened.handle)
				changes = reportResize(changes, opened)
			}
		case sdl.EventWindowResized, sdl.EventWindowPixelSizeChanged:
			if opened := w.findID(event.Window().WindowID); opened != nil {
				changes = reportResize(changes, opened)
			}
		default:
			inputSource(w).report(&event)
		}
	}
	return changes
}

// findID answers the window open that SDL's events name by id, or nil.
func (w windowSystem) findID(id sdl.WindowID) *openedWindow {
	index := slices.IndexFunc(w.plugin.windows, func(opened openedWindow) bool { return opened.id == id })
	if index < 0 {
		return nil
	}
	return &w.plugin.windows[index]
}

// reportResize appends to changes opened's resize, at the sizes SDL tells
// now, unless they are the sizes last reported, and answers it.
func reportResize(changes []platform.WindowChange, opened *openedWindow) []platform.WindowChange {
	sizes := readSizes(opened.handle)
	if sizes == opened.sizes {
		return changes
	}
	opened.sizes = sizes
	return append(changes, platform.WindowChange{
		Kind:            platform.WindowChangeResize,
		Window:          opened.window,
		Size:            sizes.size,
		FramebufferSize: sizes.framebuffer,
		Scale:           sizes.scale,
	})
}

// find answers the index of window among the windows open, or -1.
func (w windowSystem) find(window platform.Window) int {
	return slices.IndexFunc(w.plugin.windows, func(opened openedWindow) bool { return opened.window == window })
}

// windowSpacePerUnit answers how many points of window space one unit of
// handle's SDL window coordinates covers, its scale being scale: its pixel
// density over its display scale, or 1 where SDL could not tell them.
func windowSpacePerUnit(handle sdl.Window, scale float32) float64 {
	density := sdl.GetWindowPixelDensity(handle)
	if density <= 0 || scale <= 0 {
		return 1
	}
	return float64(density) / float64(scale)
}

// readSizes answers handle's size in window space, its framebuffer's in
// pixels, its display scale, and how many points of window space a unit of
// its SDL window coordinates covers, as SDL tells them now.
func readSizes(handle sdl.Window) windowSizes {
	scale := sdl.GetWindowDisplayScale(handle)
	perUnit := windowSpacePerUnit(handle, scale)
	width, height, _ := sdl.GetWindowSize(handle)
	framebufferWidth, framebufferHeight, _ := sdl.GetWindowSizeInPixels(handle)
	return windowSizes{
		size: platform.Size{
			Width:  int(math.Round(float64(width) * perUnit)),
			Height: int(math.Round(float64(height) * perUnit)),
		},
		framebuffer: platform.Size{Width: int(framebufferWidth), Height: int(framebufferHeight)},
		scale:       scale,
		perUnit:     perUnit,
	}
}

// setSize asks SDL for handle's size, given in window space, and answers
// whether SDL took the request.
func setSize(handle sdl.Window, size platform.Size) bool {
	perUnit := windowSpacePerUnit(handle, sdl.GetWindowDisplayScale(handle))
	return sdl.SetWindowSize(handle, int32(math.Round(float64(size.Width)/perUnit)), int32(math.Round(float64(size.Height)/perUnit)))
}

// readMonitor answers what the monitor handle is on measures: its desktop
// mode's size times its pixel density, and its content scale times that
// density, and false while SDL cannot tell the display, its mode or its
// content scale.
func readMonitor(handle sdl.Window) (platform.MonitorMetrics, bool) {
	display := sdl.GetDisplayForWindow(handle)
	if display == 0 {
		return platform.MonitorMetrics{}, false
	}
	mode, ok := sdl.GetDesktopDisplayMode(display)
	contentScale := sdl.GetDisplayContentScale(display)
	if !ok || contentScale <= 0 {
		return platform.MonitorMetrics{}, false
	}
	density := float64(mode.PixelDensity)
	if density <= 0 {
		density = 1
	}
	return platform.MonitorMetrics{
		Size:  platform.Size{Width: int(math.Round(float64(mode.W) * density)), Height: int(math.Round(float64(mode.H) * density))},
		Scale: contentScale * float32(density),
	}, true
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
