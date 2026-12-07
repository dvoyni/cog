//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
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

// RequestX11Close sends window WM_DELETE_WINDOW over p's connection, as a
// window manager sends it at the close button, sent to the window with no
// event mask, which the server delivers to the client that made it, p, and
// waits one round trip, by which p has read it. It answers whether window
// is open in p, and why the round trip failed.
func RequestX11Close(p *Plugin, window platform.Window) (bool, error) {
	connection := &p.native.x11
	index := connection.findWindow(window)
	if index < 0 {
		return false, nil
	}
	id := connection.windows[index].id
	message := x11.ClientMessage{Window: id, Type: connection.atoms[x11AtomWMProtocols]}
	message.Data[0] = uint32(connection.atoms[x11AtomWMDeleteWindow])
	if err := connection.conn.SendClientMessage(id, 0, message); err != nil {
		return true, err
	}
	return true, connection.conn.Roundtrip()
}
