//go:build amd64 || arm64

package platformnative

import (
	"time"

	"github.com/dvoyni/cog/plugins/platform"
)

// waylandWindows is the plugin's platform.WindowsSocket on Wayland, over the
// plugin's connection to the compositor. It opens and closes windows and
// reports the user's close, their resizes and their scale from the
// compositor's configures and outputs, and their monitor, and changes their
// title, size, fullscreen and visibility; the socket's other methods are its
// unbuiltWindows', until Wayland's windows are built further.
type waylandWindows struct {
	unbuiltWindows
	// plugin holds what the window system shares with the input source.
	plugin *Plugin
}

// Open makes window's wl_surface, and its toplevel role unless entry is
// hidden, decorated by the compositor where it offers xdg-decoration and
// otherwise made and decorated by libdecor where it loads, waiting for the
// role's first configure, so that a window shown is
// drawable at once. The next Pump reports it open, with its wl_display and
// wl_surface as its native handle.
func (w waylandWindows) Open(window platform.Window, entry platform.WindowEntry) error {
	return w.plugin.native.wayland.openWindow(window, entry)
}

// Change applies to window what differs between previous and next: a show
// makes its role anew and waits for the role's first configure, a hide
// unmaps it and destroys its role, keeping its wl_surface, and a size is
// reported as the window's at the next Pump, unless the window is
// fullscreen, as the configure taking it out of fullscreen restores it
// then.
func (w waylandWindows) Change(window platform.Window, previous, next platform.WindowEntry) error {
	return w.plugin.native.wayland.changeWindow(window, previous, next)
}

// MonitorMetrics answers what the output window is on measures: the one
// its surface entered last, or before it entered any, the one it took its
// scale from, at its current mode's size and the window's scale.
func (w waylandWindows) MonitorMetrics(window platform.Window) (platform.MonitorMetrics, bool) {
	return w.plugin.native.wayland.monitorMetrics(window)
}

// Close destroys window's role and wl_surface, and drops what it had yet to
// report.
func (w waylandWindows) Close(window platform.Window) error {
	w.plugin.native.wayland.closeWindow(window)
	return nil
}

// Pump reads what the compositor sent without waiting, and appends to
// changes the windows opened since the last Pump and the changes the events
// read make: the user's close of a window as its close request, its
// resizes, and the keyboard's focus. The input changes they make, the
// repeats of the key held that fell due since the last Pump, and what IBus
// made of the keys since, it keeps for the input source.
// Where the connection broke, it reports every window closed.
func (w waylandWindows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	connection := &w.plugin.native.wayland
	if connection.display != 0 {
		connection.read()
		connection.countRepeats(time.Now())
		connection.pollInputMethod()
	}
	changes = append(changes, connection.changes...)
	connection.changes = connection.changes[:0]
	return changes
}
