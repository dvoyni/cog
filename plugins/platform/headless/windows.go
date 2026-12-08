package headless

import (
	"slices"
	"sync"

	"github.com/dvoyni/cog/plugins/platform"
)

// WindowsOptions is what the plugin's windows are made with, its
// Config.Windows.
type WindowsOptions struct {
	// Monitor is the monitor every window opens on. A zero Size is 1920×1080,
	// and a zero Scale is 1.
	Monitor platform.MonitorMetrics
}

// Windows is a platform.WindowsSocket whose windows exist only as platform's
// window state: a window opens at its requested size, at scale 1, with the
// zero native handle and the focus, on the monitor of its WindowsOptions,
// takes the size a test gives it with Resize, the safe area it gives it with
// SetSafeArea, the monitor it gives it with SetMonitorMetrics and the focus
// SetFocused gives it or takes away, keeps the rest of its entry as it was
// last applied, and is gone once closed. platform calls it on the main
// thread; a test may call Resize, SetSafeArea, SetMonitorMetrics, SetFocused
// and IsHidden from any goroutine.
type Windows struct {
	mutex sync.Mutex
	// monitor is the monitor every window opens on.
	monitor platform.MonitorMetrics
	// opened holds each open window's entry as last applied and the monitor it
	// is on.
	opened map[platform.Window]openedWindow
	// focused is the window that has the focus, zero for none.
	focused platform.Window
	// changes are what the next Pump reports: a window opened for each Open, a
	// resize for each Resize, a safe area for each SetSafeArea, and each change
	// of the focus, since the last.
	changes []platform.WindowChange
}

// newWindows answers headless windows, none open, made with options, for the
// plugin to bind to platform.WindowsSocket.
func newWindows(options WindowsOptions) *Windows {
	monitor := options.Monitor
	if monitor.Size == (platform.Size{}) {
		monitor.Size = platform.Size{Width: 1920, Height: 1080}
	}
	if monitor.Scale == 0 {
		monitor.Scale = 1
	}
	return &Windows{monitor: monitor, opened: map[platform.Window]openedWindow{}}
}

// Open reports window open from the next Pump, at entry's size, its
// framebuffer as large at scale 1, with the zero native handle, on the
// monitor of the WindowsOptions, and gives it the focus, taking it from the
// window that had it.
func (w *Windows) Open(window platform.Window, entry platform.WindowEntry) error {
	w.mutex.Lock()
	defer w.mutex.Unlock()
	w.opened[window] = openedWindow{entry: entry, monitor: w.monitor}
	w.changes = append(w.changes, platform.WindowChange{
		Kind:            platform.WindowChangeOpened,
		Window:          window,
		Size:            entry.Size,
		FramebufferSize: entry.Size,
		Scale:           1,
	})
	w.focus(window)
	return nil
}

// Change keeps next as window's entry, which IsHidden reads; it resizes
// nothing, for only a test's Resize does.
func (w *Windows) Change(window platform.Window, previous, next platform.WindowEntry) error {
	w.mutex.Lock()
	defer w.mutex.Unlock()
	opened := w.opened[window]
	opened.entry = next
	w.opened[window] = opened
	return nil
}

// SetCursor applies nothing: a headless window has no cursor.
func (w *Windows) SetCursor(window platform.Window, cursor platform.CursorRequest) error {
	return nil
}

// EffectiveCursorMode answers platform.CursorModeNormal: a headless window
// has no cursor.
func (w *Windows) EffectiveCursorMode(window platform.Window) platform.CursorMode {
	return platform.CursorModeNormal
}

// MonitorMetrics answers the monitor window is on, and false for a window not
// open.
func (w *Windows) MonitorMetrics(window platform.Window) (platform.MonitorMetrics, bool) {
	w.mutex.Lock()
	defer w.mutex.Unlock()
	opened, open := w.opened[window]
	return opened.monitor, open
}

// SetCursorPosition moves nothing: a headless window has no cursor.
func (w *Windows) SetCursorPosition(window platform.Window, position platform.Point) error {
	return nil
}

// Close forgets window and drops what the next Pump would have reported of
// it, and reports nothing, as platform.WindowsSocket says. No window has the
// focus after the one that had it closes.
func (w *Windows) Close(window platform.Window) error {
	w.mutex.Lock()
	defer w.mutex.Unlock()
	delete(w.opened, window)
	if w.focused == window {
		w.focused = platform.Window{}
	}
	w.changes = slices.DeleteFunc(w.changes, func(change platform.WindowChange) bool { return change.Window == window })
	return nil
}

// ReleaseNativeHandle does nothing: a headless window's zero native handle is
// never emptied.
func (w *Windows) ReleaseNativeHandle(window platform.Window) {}

// Pump appends the windows opened and resized, their safe areas and the
// changes of the focus since the last Pump to changes, and answers it.
func (w *Windows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	w.mutex.Lock()
	defer w.mutex.Unlock()
	changes = append(changes, w.changes...)
	w.changes = w.changes[:0]
	return changes
}

// Resize reports window resized from the next Pump, to size in window space,
// framebufferSize in pixels, at scale. A window that is not open, or closed
// before the Pump, takes no resize.
func (w *Windows) Resize(window platform.Window, size, framebufferSize platform.Size, scale float32) {
	w.mutex.Lock()
	defer w.mutex.Unlock()
	if _, open := w.opened[window]; !open {
		return
	}
	w.changes = append(w.changes, platform.WindowChange{
		Kind:            platform.WindowChangeResize,
		Window:          window,
		Size:            size,
		FramebufferSize: framebufferSize,
		Scale:           scale,
	})
}

// SetSafeArea reports window's safe area from the next Pump, in window space,
// as a window system does when the cutout or the system bars cover part of
// it. A window that is not open, or closed before the Pump, takes none.
func (w *Windows) SetSafeArea(window platform.Window, area platform.Rect) {
	w.mutex.Lock()
	defer w.mutex.Unlock()
	if _, open := w.opened[window]; !open {
		return
	}
	w.changes = append(w.changes, platform.WindowChange{Kind: platform.WindowChangeSafeArea, Window: window, SafeArea: area})
}

// SetMonitorMetrics puts window on a monitor that measures metrics, as
// platform finds from the next Pump, as when the window moves to another
// monitor. A window that is not open stays on none.
func (w *Windows) SetMonitorMetrics(window platform.Window, metrics platform.MonitorMetrics) {
	w.mutex.Lock()
	defer w.mutex.Unlock()
	if opened, open := w.opened[window]; open {
		opened.monitor = metrics
		w.opened[window] = opened
	}
}

// SetFocused gives window the focus, taking it from the window that had it, or
// takes it away, leaving none focused, as reported from the next Pump. A window
// that is not open, and one that has the focus already, or lacks it already,
// reports nothing. A keyboard's source reports the change among its keys beside
// it, as input's headless KeyboardMouse.SetFocused does.
func (w *Windows) SetFocused(window platform.Window, focused bool) {
	w.mutex.Lock()
	defer w.mutex.Unlock()
	if _, open := w.opened[window]; !open || focused == (w.focused == window) {
		return
	}
	if focused {
		w.focus(window)
	} else {
		w.focus(platform.Window{})
	}
}

// IsHidden answers whether window's entry, as last applied, keeps it hidden.
// A window that is not open is not hidden.
func (w *Windows) IsHidden(window platform.Window) bool {
	w.mutex.Lock()
	defer w.mutex.Unlock()
	return w.opened[window].entry.Hidden
}

// focus reports the window that has the focus losing it, if any, and window,
// unless it is the zero one, gaining it.
func (w *Windows) focus(window platform.Window) {
	if w.focused != (platform.Window{}) {
		w.changes = append(w.changes, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: w.focused})
	}
	w.focused = window
	if window != (platform.Window{}) {
		w.changes = append(w.changes, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: window, Focused: true})
	}
}

// openedWindow is one open window: its entry as last applied and the monitor
// it is on.
type openedWindow struct {
	entry   platform.WindowEntry
	monitor platform.MonitorMetrics
}
