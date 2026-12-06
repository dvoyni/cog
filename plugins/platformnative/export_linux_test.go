//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// PickLinuxWindowSystem answers the window system the start order picks in
// this session, unforced, as a plugin's Init would.
func PickLinuxWindowSystem() (platform.WindowSystem, error) {
	return startOrder(probeSession(), LinuxWindowSystemAuto)
}

// RequestWaylandClose feeds p's dispatcher xdg_toplevel.close for window, as
// libwayland calls it as the compositor sends the close, and answers whether
// window is open in p. It allocates nothing.
func RequestWaylandClose(p *Plugin, window platform.Window) bool {
	connection := &p.native.wayland
	index := connection.findWindow(window)
	if index < 0 {
		return false
	}
	opened := &connection.windows[index]
	wayland.Dispatch(makeWaylandTag(waylandToplevelTag, opened.id), uintptr(opened.toplevel), wayland.ToplevelClose, wayland.ToplevelInterface.Event(wayland.ToplevelClose), 0)
	return true
}
