//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/platform"

// x11Windows is the plugin's platform.WindowsSocket on X11, over the
// plugin's connection to the X server. It opens, changes and closes
// windows, reports the user's close, resizes, the focus and a minimize, and
// knows each window's monitor; the cursor's methods are its
// unbuiltWindows', until X11's cursor is built.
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

// Change applies to window what differs between previous and next, in
// sdl3's order: shown, mapped and raised, first; titled, its _NET_WM_NAME
// and WM_NAME; taken out of fullscreen before a resize and put into it
// after, through EWMH's _NET_WM_STATE, which a window manager applies; and
// hidden, withdrawn, last. A size asked while window is fullscreen is
// applied as it leaves fullscreen. Without a window manager, fullscreen
// does nothing.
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
// read without waiting. The keys, the text they type, the focus and the
// layout's changes it reads, and what IBus made of the keys since, are the
// input source's to report too, dropped until input first collects them. Where the connection broke, it reports every window
// closed.
func (w x11Windows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	connection := &w.plugin.native.x11
	if !connection.inputCollected {
		connection.inputChanges = connection.inputChanges[:0]
	}
	if connection.conn != nil {
		connection.read()
		connection.pollInputMethod()
	}
	changes = append(changes, connection.changes...)
	connection.changes = connection.changes[:0]
	return changes
}
