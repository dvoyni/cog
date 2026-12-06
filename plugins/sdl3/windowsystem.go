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
// whose layer is its native handle, its sizes as last reported, whether SDL
// reported it minimized and not restored since, what the monitor it is on
// measures, as last read, the cursor last asked for it, and the area of the
// text field edited in it, in window space, with its cursor's offset, zero
// while none is set.
type openedWindow struct {
	window       platform.Window
	handle       sdl.Window
	id           sdl.WindowID
	view         sdl.MetalView
	sizes        windowSizes
	minimized    bool
	monitor      platform.MonitorMetrics
	monitorKnown bool
	cursor       platform.CursorRequest
	editedArea   platform.Rect
	editedCursor int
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
// systems, and a later Pump reports the resize; on Wayland a window leaves
// fullscreen only at the next frame drawn in it. It answers an error for a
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
// refused the mode asked, and for a window not open. SDL tells a refusal of
// relative mode only as it is asked, so a lock asked while the window lacks
// the focus that SDL refuses as the focus returns reads Locked. On Wayland
// it is an estimate: the compositor holds a lock or a confinement only while
// the pointer is over the window, and SDL does not tell whether it does.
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

// SetCursorPosition moves the cursor to position in window's window space,
// warping it to the SDL window coordinates position covers at the window's
// scale as last reported, and drops the mouse motion SDL queues for the
// warp, so that the move is no pointer move. It answers SDL's error where
// the system refuses, as a Wayland compositor without pointer warping does,
// and an error for a window not open.
func (w windowSystem) SetCursorPosition(window platform.Window, position platform.Point) error {
	moved := w.opened(window)
	if moved == nil {
		return fmt.Errorf("sdl3: moving the cursor in %v, which is not open", window)
	}
	perUnit := moved.sizes.perUnit
	// SDL_WarpMouseInWindow answers nothing, and sets SDL's error where it
	// fails.
	sdl.ClearError()
	sdl.WarpMouseInWindow(moved.handle, float32(float64(position.X)/perUnit), float32(float64(position.Y)/perUnit))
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
// drains SDL's events with SDL_PollEvent, which never waits, appending what
// they change of each window open, in the order SDL sent them: the user's
// close, its gains and losses of the focus, which the input source's next
// AppendChanges reports too, in order with the keys, and its sizes, which a
// resize, a change of its pixel size and a change of its display scale
// report when they differ from the sizes last reported. A minimized window
// is reported 0x0, its size and its framebuffer's, until SDL reports it
// restored or maximized, so that nothing is drawn into it meanwhile, as SDL
// keeps telling its last size. A move to another display, a
// change of the window's display scale and a change of a display's mode or
// content scale have the monitor read anew. As the pointer enters a window
// open, it shows the cursor last asked for it, and the input source reports
// the enter and the leave too. An event of no window open, one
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
		case sdl.EventWindowMinimized, sdl.EventWindowRestored, sdl.EventWindowMaximized:
			if opened := w.findID(event.Window().WindowID); opened != nil {
				opened.minimized = event.Type == sdl.EventWindowMinimized
				changes = reportResize(changes, opened)
			}
		case sdl.EventWindowMouseEnter:
			if entered := w.findID(event.Window().WindowID); entered != nil {
				w.plugin.pointerOver = entered.id
				w.showCursor(*entered)
			}
			inputSource(w).report(&event)
		case sdl.EventWindowMouseLeave:
			if event.Window().WindowID == w.plugin.pointerOver {
				w.plugin.pointerOver = 0
			}
			inputSource(w).report(&event)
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
// now, or at 0x0 while it is minimized, unless they are the sizes last
// reported, and answers it. A change of how much window space a unit of SDL's
// window coordinates covers sets the edited field's area in SDL anew,
// converted at the new scale.
func reportResize(changes []platform.WindowChange, opened *openedWindow) []platform.WindowChange {
	sizes := readSizes(opened.handle)
	if opened.minimized {
		sizes.size, sizes.framebuffer = platform.Size{}, platform.Size{}
	}
	if sizes == opened.sizes {
		return changes
	}
	rescaled := sizes.perUnit != opened.sizes.perUnit
	opened.sizes = sizes
	if rescaled && opened.editedArea != (platform.Rect{}) {
		setTextInputArea(opened)
	}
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

// opened answers window among the windows open, or nil, valid until a window
// opens or closes.
func (w windowSystem) opened(window platform.Window) *openedWindow {
	if index := w.find(window); index >= 0 {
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
