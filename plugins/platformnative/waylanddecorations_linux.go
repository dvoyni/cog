//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/platformnative/internal/wayland"

// waylandDecorationManagerVersion is xdg-decoration's 1, its only version.
const waylandDecorationManagerVersion = 1

// decorate asks the compositor to draw the decorations of the window w,
// whose toplevel was just made and has had nothing committed, where it
// offers xdg-decoration, as KWin and Sway do: the window asks for the
// server-side mode, and the mode the compositor grants comes with the
// window's next configure, which applies it. A window the compositor
// offers no xdg-decoration, as GNOME, weston and WSLg, or configures in
// the client-side mode, is bare: libdecor draws those (cog#1316), making
// the role itself where xdg-decoration is missing, in place of showWindow's
// xdg_surface and toplevel.
func (c *waylandConnection) decorate(w *waylandWindow) {
	if c.decorationManager == 0 {
		return
	}
	w.decoration = wayland.GetToplevelDecoration(c.decorationManager, w.toplevel)
	wayland.Listen(w.decoration, makeWaylandTag(waylandDecorationTag, w.id))
	wayland.SetDecorationMode(w.decoration, wayland.DecorationModeServerSide)
}
