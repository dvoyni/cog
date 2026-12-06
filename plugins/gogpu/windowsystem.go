package gogpu

import (
	"errors"
	"fmt"
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
	host "github.com/dvoyni/gogpu"
	"github.com/gogpu/gpucontext"
)

// windowSystem is the plugin's platform.WindowsSocket: it opens, changes and
// closes the HostLoop's windows, sets their cursors, pumps their events,
// reports their sizes, safe areas and focus, and their focus and input through the input
// source. platform calls it on the main thread alone.
type windowSystem struct {
	// plugin holds the HostLoop, the windows open and what the next Pump
	// reports.
	plugin *Plugin
}

// Open opens window with its surface through the HostLoop, at entry's title,
// size and fullscreen, gogpu's default size for a zero width or height, and
// shows it unless entry hides it. It reports the window open from the next
// Pump, at its sizes and a native handle naming its window system alone,
// since gfx's surface is gogpu's own, and from later Pumps each resize, a
// scale change included, and on Windows a minimize, as a resize to 0x0, and its restore.
// On Android, where gogpu has one window, a second answers gogpu's error
// while the first is open, and the window is resized to 0x0 while Android
// holds no native window for it. The user's close of the window is reported,
// and keeps it open.
// The monitor it is on is read as it opens and again each time gogpu reports
// it changed, for MonitorMetrics to answer. Its safe area is reported as it
// opens, and again at each resize and each change of gogpu's insets: the
// window less the display cutout and the system bars shown, which on Android
// leaves out the notch and the navigation bar but not a hidden status bar or
// the gesture zones, and the whole window where nothing covers it, as on
// Windows, macOS and Linux. The on-screen keyboard's insets are kept as its
// covered area. Its gains and losses of the focus are reported from the next Pump too, and,
// with its keys, text, pointer and scroll, from the input source's next
// AppendChanges. It answers an error before gfx's adapter request, which starts
// the HostLoop.
func (w windowSystem) Open(window platform.Window, entry platform.WindowEntry) error {
	if w.plugin.loop == nil {
		return errors.New("gogpu: a window opens only once gfx has requested the adapter")
	}
	config := host.DefaultConfig()
	config.Title = entry.Title
	if entry.Size.Width > 0 && entry.Size.Height > 0 {
		config.Width = entry.Size.Width
		config.Height = entry.Size.Height
	}
	config.Fullscreen = entry.Fullscreen
	opened, err := w.plugin.loop.NewWindow(config)
	if err != nil {
		return err
	}
	opened.SetOnClose(func() bool { return w.requestClose(window) })
	opened.SetOnResize(func(int, int) {
		w.reportSizes(platform.WindowChangeResize, window, opened)
		w.reportInsets(window, opened, opened.Insets())
	})
	opened.SetOnInsetsChange(func() { w.reportInsets(window, opened, opened.Insets()) })
	opened.SetOnFocus(func(focused bool) { inputSource(w).reportFocus(window, focused) })
	opened.SetOnKeyPress(func(key gpucontext.Key, modifiers gpucontext.Modifiers) {
		inputSource(w).reportKey(window, key, modifiers, true)
	})
	opened.SetOnKeyRelease(func(key gpucontext.Key, modifiers gpucontext.Modifiers) {
		inputSource(w).reportKey(window, key, modifiers, false)
	})
	opened.SetOnTextInput(func(text string) { inputSource(w).reportText(window, text) })
	opened.SetOnPointer(func(event gpucontext.PointerEvent) { inputSource(w).reportPointer(window, event) })
	opened.SetOnScroll(func(event gpucontext.ScrollEvent) { inputSource(w).reportScroll(window, event) })
	opened.SetOnMonitorChange(func() { w.readMonitor(window, opened) })
	if !entry.Hidden {
		opened.Show()
	}
	w.plugin.windowsMutex.Lock()
	w.plugin.windows[window] = opened
	w.plugin.windowsMutex.Unlock()
	w.readMonitor(window, opened)
	w.reportSizes(platform.WindowChangeOpened, window, opened)
	w.plugin.changes[len(w.plugin.changes)-1].Native = platform.NativeHandle{System: w.plugin.nativeSystem}
	w.reportInsets(window, opened, opened.Insets())
	return nil
}

// Change applies to window's gogpu window what differs between previous and
// next: it shows the window first, sets its title, leaves fullscreen before
// resizing and enters it after, and hides the window last. gogpu ignores a
// size while the window is fullscreen, so the size is applied only to a
// window not fullscreen, and again each time it leaves fullscreen; a zero
// width or height leaves it as it is. It answers an error for a window not
// open.
func (w windowSystem) Change(window platform.Window, previous, next platform.WindowEntry) error {
	changed, ok := w.plugin.windows[window]
	if !ok {
		return fmt.Errorf("gogpu: changing %v, which is not open", window)
	}
	if previous.Hidden && !next.Hidden {
		changed.Show()
	}
	if previous.Title != next.Title {
		changed.SetTitle(next.Title)
	}
	if previous.Fullscreen && !next.Fullscreen {
		changed.SetFullscreen(false)
	}
	if !next.Fullscreen && (previous.Fullscreen || previous.Size != next.Size) && next.Size.Width > 0 && next.Size.Height > 0 {
		changed.SetSize(next.Size.Width, next.Size.Height)
	}
	if !previous.Fullscreen && next.Fullscreen {
		changed.SetFullscreen(true)
	}
	if !previous.Hidden && next.Hidden {
		changed.Hide()
	}
	return nil
}

// SetCursor applies cursor to window's gogpu window: its mode, then its
// shape, which converts by cast, or gogpu's CursorNone while it is hidden.
// The shape comes last because X11 gives the window its parent's cursor when
// a lock is released. On Android, which has no cursor, it does nothing. It
// answers an error for a window not open.
func (w windowSystem) SetCursor(window platform.Window, cursor platform.CursorRequest) error {
	changed, ok := w.plugin.windows[window]
	if !ok {
		return fmt.Errorf("gogpu: setting the cursor of %v, which is not open", window)
	}
	changed.SetCursorMode(cursorModes[cursor.Mode])
	shape := gpucontext.CursorShape(cursor.Shape)
	if cursor.Hidden {
		shape = gpucontext.CursorNone
	}
	changed.SetCursor(shape)
	return nil
}

// EffectiveCursorMode answers the cursor mode gogpu has in force in window:
// Normal while it lacks the focus or the system refused the mode, and for a
// window not open.
func (w windowSystem) EffectiveCursorMode(window platform.Window) platform.CursorMode {
	opened, ok := w.plugin.windows[window]
	if !ok {
		return platform.CursorModeNormal
	}
	return platform.CursorMode(slices.Index(cursorModes[:], opened.CursorMode()))
}

// MonitorMetrics answers the monitor window is on, its size and its own
// scale, as gogpu last told them: read as the window opened and again each
// time gogpu reported a change, not at each call. gogpu finds the monitor
// holding most of the window on Windows and macOS, and on X11 with RandR 1.5,
// without which X11 answers the default screen, which spans every monitor of
// a multi-head desktop; X11's scale is the process-wide one. On Wayland it is
// the output the window entered last, unknown until the compositor tells,
// and on Android the window's own last size other than 0x0, the screen it
// fills. It answers false while gogpu cannot tell, and for a window not open.
func (w windowSystem) MonitorMetrics(window platform.Window) (platform.MonitorMetrics, bool) {
	metrics, ok := w.plugin.monitors[window]
	return metrics, ok
}

// SetCursorPosition moves the cursor to position in window through gogpu,
// and answers gogpu's error where the system refuses, as Wayland does with
// gogpu's ErrCursorPositionUnsupported, and an error for a window not open.
func (w windowSystem) SetCursorPosition(window platform.Window, position platform.Point) error {
	moved, ok := w.plugin.windows[window]
	if !ok {
		return fmt.Errorf("gogpu: moving the cursor in %v, which is not open", window)
	}
	return moved.SetCursorPosition(float64(position.X), float64(position.Y))
}

// Close destroys window's gogpu window at once, with its surface, and drops
// what the next Pump would have reported of it; input drops what the next
// AppendChanges still reports. It reports nothing, as platform.WindowsSocket
// says; a window not open is left alone.
func (w windowSystem) Close(window platform.Window) error {
	closed, ok := w.plugin.windows[window]
	if !ok {
		return nil
	}
	w.plugin.windowsMutex.Lock()
	delete(w.plugin.windows, window)
	delete(w.plugin.coveredAreas, window)
	w.plugin.windowsMutex.Unlock()
	delete(w.plugin.monitors, window)
	w.plugin.changes = slices.DeleteFunc(w.plugin.changes, func(change platform.WindowChange) bool { return change.Window == window })
	closed.Destroy()
	return nil
}

// Pump has the HostLoop pump the operating system's events, once it is
// started, then appends to changes what happened to the windows and the
// application since the last Pump, and answers it. Until the input source's first AppendChanges it
// drops what the Pump before it left uncollected there, so a kernel that never
// runs input's ProcessInput keeps nothing of it.
func (w windowSystem) Pump(changes []platform.WindowChange) []platform.WindowChange {
	if !w.plugin.inputCollected {
		w.plugin.inputChanges = slices.Delete(w.plugin.inputChanges, 0, w.plugin.pumpedInputChangeCount)
	}
	if w.plugin.loop != nil {
		w.plugin.loop.PumpEvents()
	}
	w.plugin.pumpedInputChangeCount = len(w.plugin.inputChanges)
	changes = append(changes, w.plugin.changes...)
	w.plugin.changes = w.plugin.changes[:0]
	return changes
}

// requestClose reports the user's close of window from the next Pump, and
// answers false, which keeps it open: closing it is the application's.
func (w windowSystem) requestClose(window platform.Window) bool {
	w.plugin.changes = append(w.plugin.changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: window})
	return false
}

// reportSizes reports from the next Pump a change of kind for window, at
// opened's size, framebuffer size and scale, the system's own for the screen
// it is on.
func (w windowSystem) reportSizes(kind platform.WindowChangeKind, window platform.Window, opened *host.Window) {
	width, height := opened.Size()
	framebufferWidth, framebufferHeight := opened.PhysicalSize()
	w.plugin.changes = append(w.plugin.changes, platform.WindowChange{
		Kind:            kind,
		Window:          window,
		Size:            platform.Size{Width: width, Height: height},
		FramebufferSize: platform.Size{Width: framebufferWidth, Height: framebufferHeight},
		Scale:           float32(opened.ScaleFactor()),
	})
}

// reportInsets reports from the next Pump window's safe area, opened's size
// less insets' display cutout and system bars, the larger of the two at each
// edge, and keeps insets' on-screen keyboard as the keyboard's covered area
// in window: the window's width, up from its bottom edge.
func (w windowSystem) reportInsets(window platform.Window, opened *host.Window, insets host.WindowInsets) {
	width, height := opened.Size()
	left := max(insets.DisplayCutout.Left, insets.SystemBars.Left)
	top := max(insets.DisplayCutout.Top, insets.SystemBars.Top)
	right := max(insets.DisplayCutout.Right, insets.SystemBars.Right)
	bottom := max(insets.DisplayCutout.Bottom, insets.SystemBars.Bottom)
	w.plugin.changes = append(w.plugin.changes, platform.WindowChange{
		Kind:   platform.WindowChangeSafeArea,
		Window: window,
		SafeArea: platform.Rect{
			X:      float32(left),
			Y:      float32(top),
			Width:  float32(max(0, float64(width)-left-right)),
			Height: float32(max(0, float64(height)-top-bottom)),
		},
	})
	var covered platform.Rect
	if keyboard := min(insets.OnScreenKeyboard.Bottom, float64(height)); keyboard > 0 {
		covered = platform.Rect{Y: float32(float64(height) - keyboard), Width: float32(width), Height: float32(keyboard)}
	}
	w.plugin.windowsMutex.Lock()
	w.plugin.coveredAreas[window] = covered
	w.plugin.windowsMutex.Unlock()
}

// readMonitor keeps what the monitor opened is on measures, as gogpu answers
// it, for MonitorMetrics to answer for window, and forgets it while gogpu
// cannot tell.
func (w windowSystem) readMonitor(window platform.Window, opened *host.Window) {
	if _, open := w.plugin.windows[window]; !open {
		return
	}
	width, height, scale, ok := opened.MonitorMetrics()
	if !ok {
		delete(w.plugin.monitors, window)
		return
	}
	w.plugin.monitors[window] = platform.MonitorMetrics{Size: platform.Size{Width: width, Height: height}, Scale: float32(scale)}
}

// reportClosed reports from the next Pump the window gogpu closed by itself,
// which closed names. A window Close destroyed is forgotten first, and so
// not reported.
func (w windowSystem) reportClosed(closed host.WindowID) {
	for window, opened := range w.plugin.windows {
		if opened.ID() == closed {
			w.plugin.windowsMutex.Lock()
			delete(w.plugin.windows, window)
			delete(w.plugin.coveredAreas, window)
			w.plugin.windowsMutex.Unlock()
			delete(w.plugin.monitors, window)
			w.plugin.changes = append(w.plugin.changes, platform.WindowChange{Kind: platform.WindowChangeClosed, Window: window})
			return
		}
	}
}

// reportSuspended reports from the next Pump that the application went to the
// background, which gogpu tells on Android alone.
func (w windowSystem) reportSuspended() {
	w.plugin.changes = append(w.plugin.changes, platform.WindowChange{Kind: platform.WindowChangeApplicationSuspended})
}

// reportResumed reports from the next Pump that the application came back
// from the background.
func (w windowSystem) reportResumed() {
	w.plugin.changes = append(w.plugin.changes, platform.WindowChange{Kind: platform.WindowChangeApplicationResumed})
}

// cursorModes is gogpu's cursor mode for each of cog's, which orders
// Confined before Locked where gogpu orders it after.
var cursorModes = [...]gpucontext.CursorMode{
	platform.CursorModeNormal:   gpucontext.CursorModeNormal,
	platform.CursorModeConfined: gpucontext.CursorModeConfined,
	platform.CursorModeLocked:   gpucontext.CursorModeLocked,
}
