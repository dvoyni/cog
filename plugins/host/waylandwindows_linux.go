//go:build !android && (amd64 || arm64)

package host

import (
	"time"

	"github.com/dvoyni/cog/plugins/platform"
)

// waylandWindows is the plugin's platform.WindowsSocket on Wayland, over the
// plugin's connection to the compositor. It opens and closes windows and
// reports the user's close, their resizes and their scale from the
// compositor's configures and outputs, and their monitor, changes their
// title, size, fullscreen and visibility, and shows, holds and moves their
// cursor.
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

// SetCursor keeps cursor for window, which the pointer is given as it
// enters window, and at once where it is in window: no cursor where cursor
// is hidden or window's lock is in force, and otherwise its shape, through
// cursor-shape-v1 where the compositor offers it, and otherwise as the
// theme's cursor from libwayland-cursor at window's scale. It constrains the
// pointer to window, persistently, as cursor's mode asks, through
// pointer-constraints, which the compositor holds in force while window has
// the focus. A mode the compositor cannot hold reads Normal in force.
func (w waylandWindows) SetCursor(window platform.Window, cursor platform.CursorRequest) error {
	w.plugin.native.wayland.setCursor(window, cursor)
	return nil
}

// EffectiveCursorMode answers the mode the compositor holds window's cursor
// in, as the constraint's events tell: Normal while it holds none, as while
// window lacks the focus.
func (w waylandWindows) EffectiveCursorMode(window platform.Window) platform.CursorMode {
	return w.plugin.native.wayland.effectiveCursorMode(window)
}

// SetCursorPosition moves the pointer to position in window, through
// pointer-warp where the compositor offers it, and otherwise through a
// one-shot lock's position hint, committed by gfx's next present and
// followed as the lock leaves effect, dropping the pointer's motion there.
// It answers why it cannot, as where the compositor offers neither or no
// pointer.
func (w waylandWindows) SetCursorPosition(window platform.Window, position platform.Point) error {
	return w.plugin.native.wayland.warpCursor(window, position)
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

// ReleaseNativeHandle does nothing: a window's wl_surface lasts until it
// closes, so Wayland never empties a handle.
func (waylandWindows) ReleaseNativeHandle(platform.Window) {}

// Pump reads what the compositor sent without waiting, and appends to
// changes the windows opened since the last Pump and the changes the events
// read make: the user's close of a window as its close request, its
// resizes, and the keyboard's focus. The input changes they make, the
// repeats of the key held that fell due since the last Pump, and what IBus
// made of the keys since, it keeps for the input source. A warp's one-shot
// lock made before the last Pump it lifts, and the session's answer to the
// screensaver's inhibition it reads. Where the connection broke, it reports
// every window closed.
func (w waylandWindows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	connection := &w.plugin.native.wayland
	if connection.display != 0 {
		connection.ageWarpLock()
		connection.read()
		connection.countRepeats(time.Now())
		connection.pollInputMethod()
		connection.screenSaver.inhibition.Poll()
	}
	changes = append(changes, connection.changes...)
	connection.changes = connection.changes[:0]
	return changes
}
