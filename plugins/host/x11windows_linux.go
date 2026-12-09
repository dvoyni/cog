//go:build !android && (amd64 || arm64)

package host

import "github.com/dvoyni/cog/plugins/platform"

// x11Windows is the plugin's platform.WindowsSocket on X11, over the
// plugin's connection to the X server. It opens, changes and closes
// windows, reports the user's close, resizes, the focus and a minimize,
// knows each window's monitor, and keeps each window's cursor, holds the
// pointer as its mode asks and moves it (x11cursor_linux.go).
type x11Windows struct {
	unbuiltWindows
	// plugin holds what the window system shares with the input source.
	plugin *Plugin
}

// Open makes window, titled and fullscreen as entry asks, mapped and raised
// unless entry hides it, waiting one round trip so that it exists for the
// Xlib Display* gfx makes its surface over. The next Pump reports it open,
// at entry's size, 800x600 for a zero width or height, its framebuffer that
// size at the screen's scale, with the Display* and its XID as its native
// handle.
func (w x11Windows) Open(window platform.Window, entry platform.WindowEntry) error {
	return w.plugin.native.x11.openWindow(window, entry)
}

// Change applies to window what differs between previous and next, in this
// order: shown, mapped and raised, first; titled, its _NET_WM_NAME and
// WM_NAME; taken out of fullscreen before a resize and put into it after,
// through EWMH's _NET_WM_STATE, which a window manager applies; and hidden,
// withdrawn, last. A size asked while window is fullscreen is applied as it
// leaves fullscreen. Without a window manager, fullscreen does nothing.
func (w x11Windows) Change(window platform.Window, previous, next platform.WindowEntry) error {
	return w.plugin.native.x11.changeWindow(window, previous, next)
}

// MonitorMetrics answers what the monitor window is on measures, as RandR
// last told it: the one holding the window's centre, its size, and the
// window's scale, the screen's. It answers false for a window not open.
func (w x11Windows) MonitorMetrics(window platform.Window) (platform.MonitorMetrics, bool) {
	return w.plugin.native.x11.monitorMetrics(window)
}

// Close destroys window, and drops what it had yet to report.
func (w x11Windows) Close(window platform.Window) error {
	w.plugin.native.x11.closeWindow(window)
	return nil
}

// ReleaseNativeHandle does nothing: a window's XID lasts until it closes, so
// X11 never empties a handle.
func (x11Windows) ReleaseNativeHandle(platform.Window) {}

// Pump writes the requests buffered and reads what the server sent without
// waiting, answering the window manager's pings, and appends to changes the
// windows opened since the last Pump and the changes the events read make:
// the user's close of a window as its close request; a window another
// client destroyed as closed; a window's gain or loss of the focus; a
// window resized, as ConfigureNotify tells its pixels, or the screen's
// scale changed, as RESOURCE_MANAGER and XSETTINGS tell it, at its size in
// window space, reported only where its sizes or scale changed; and a
// window the window manager minimized, its WM_STATE IconicState or its
// _NET_WM_STATE holding _NET_WM_STATE_HIDDEN, as 0x0 until it is restored,
// a pump or two after the window manager does it, since the properties are
// read without waiting. The keys, the text they type, the focus, the
// layout's changes and the pointer it reads, and what IBus made of the keys
// since, are the input source's to report too, dropped until input first
// collects them. Where the connection broke, it reports every window closed.
// It then holds the pointer as the request of the window with the focus
// asks, as SetCursor does, following the focus, and while the device is kept
// awake reads the session's answer to the screensaver's inhibition and
// resets the server's screensaver every x11ScreenSaverResetInterval.
func (w x11Windows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	connection := &w.plugin.native.x11
	if !connection.inputCollected {
		connection.inputChanges = connection.inputChanges[:0]
	}
	if connection.conn != nil {
		connection.read()
		connection.pollInputMethod()
		connection.screenSaver.inhibition.Poll()
	}
	if connection.conn != nil {
		connection.resetScreenSaver()
		connection.holdCursor()
	}
	changes = append(changes, connection.changes...)
	connection.changes = connection.changes[:0]
	return changes
}

// SetCursor keeps cursor for window, which shows as the pointer is in it,
// its shape read from the cursor theme the first time it is shown, else the
// core cursor font's, and holds the pointer as its mode asks while window
// has the focus: Confined, grabbed to window, confined to it; Locked,
// confined too, the cursor hidden and the mouse's raw motion reported as
// the window's motion, the pointer staying where it was in window space,
// and put back there as the lock ends. Normal lets it go. A grab the server
// refuses is asked again at each Pump. It answers nil, the hold taking
// effect as the server answers it.
func (w x11Windows) SetCursor(window platform.Window, cursor platform.CursorRequest) error {
	w.plugin.native.x11.setCursor(window, cursor)
	return nil
}

// EffectiveCursorMode answers the mode of window's request while the pointer
// is grabbed to window as it asks, and Normal otherwise: while window lacks
// the focus, while the server refused the grab or has yet to answer it,
// and for Locked where the server has no XInput 2.
func (w x11Windows) EffectiveCursorMode(window platform.Window) platform.CursorMode {
	return w.plugin.native.x11.effectiveCursorMode(window)
}

// SetCursorPosition warps the pointer to position in window, in window
// space at the window's scale, the motion the warp makes not reported as
// the pointer's move. On XWayland the cursor is hidden around the warp, as
// SDL hides it, since XWayland moves its pointer only then. It answers why
// it could not.
func (w x11Windows) SetCursorPosition(window platform.Window, position platform.Point) error {
	return w.plugin.native.x11.setCursorPosition(window, position)
}
