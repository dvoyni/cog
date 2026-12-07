//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/platform"

// x11Windows is the plugin's platform.WindowsSocket on X11, over the
// plugin's connection to the X server. It opens and closes windows and
// reports the user's close; the socket's other methods are its
// unbuiltWindows', until X11's windows are built further.
type x11Windows struct {
	unbuiltWindows
	// plugin holds what the window system shares with the input source.
	plugin *Plugin
}

// Open makes window, mapped unless entry hides it, waiting one round trip
// so that it exists for the Xlib Display* gfx makes its surface over. The
// next Pump reports it open, at entry's size, 800x600 for a zero width or
// height, with the Display* and its XID as its native handle.
func (w x11Windows) Open(window platform.Window, entry platform.WindowEntry) error {
	return w.plugin.native.x11.openWindow(window, entry)
}

// Close destroys window, and drops what it had yet to report.
func (w x11Windows) Close(window platform.Window) error {
	w.plugin.native.x11.closeWindow(window)
	return nil
}

// Pump writes the requests buffered and reads what the server sent without
// waiting, answering the window manager's pings, and appends to changes the
// windows opened since the last Pump and the changes the events read make:
// the user's close of a window as its close request, and a window another
// client destroyed as closed. The keys and the layout's changes it reads
// are the input source's to report, dropped until input first collects
// them. Where the connection broke, it reports every window closed.
func (w x11Windows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	connection := &w.plugin.native.x11
	if !connection.inputCollected {
		connection.inputChanges = connection.inputChanges[:0]
	}
	if connection.conn != nil {
		connection.read()
	}
	changes = append(changes, connection.changes...)
	connection.changes = connection.changes[:0]
	return changes
}
