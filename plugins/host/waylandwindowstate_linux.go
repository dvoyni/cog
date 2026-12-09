//go:build !android && (amd64 || arm64)

package host

import (
	"fmt"
	"os"
	"path/filepath"

	"github.com/dvoyni/cog/plugins/host/internal/wayland"
	"github.com/dvoyni/cog/plugins/platform"
)

// activationTokenVariable is the environment variable a launcher gives the
// process its activation token in, which xdg-activation asks the client to
// use at its first window shown and take out of its environment.
const activationTokenVariable = "XDG_ACTIVATION_TOKEN"

// readAppID answers the app ID the plugin gives every Wayland toplevel and
// every X11 window, as its WM_CLASS, which the compositor or the window
// manager groups the game's windows by and matches a desktop entry with:
// the executable's file name, as SDL names an application none named, and
// the name of the icon cogship lays beside the executable.
func readAppID() string {
	if executable, err := os.Executable(); err == nil {
		return filepath.Base(executable)
	}
	return filepath.Base(os.Args[0])
}

// changeWindow applies to window what differs between previous and next, its
// entry as last applied and as asked now, in this order: shown first, titled,
// taken out of fullscreen before a resize and put into it after, and hidden
// last. A window shown gets its role with next's title and fullscreen, so its
// first configure already has them. A size asked becomes the window's floating
// size, and is the window's at once, reported at the next Pump, since Wayland
// leaves a floating toplevel's size to the client, unless the window is
// fullscreen, maximized or tiled, or asked to be fullscreen: the configure
// taking it out of that state restores it then. A zero width or height leaves
// the size as it is. It answers an error for a window not open, and why a show
// failed, leaving the window hidden.
func (c *waylandConnection) changeWindow(window platform.Window, previous, next platform.WindowEntry) error {
	index := c.findWindow(window)
	if index < 0 {
		return fmt.Errorf("host: changing %v, which is not open", window)
	}
	changed := &c.windows[index]
	changed.title, changed.fullscreen = next.Title, next.Fullscreen
	hadRole := changed.toplevel != 0 || changed.libdecorFrame != 0
	if !hadRole && !next.Hidden {
		if err := c.showWindow(index); err != nil {
			c.hideWindow(index)
			return err
		}
	}
	switch {
	case !hadRole || previous.Title == next.Title:
	case changed.libdecorFrame != 0:
		changed.libdecorFrame.SetTitle(next.Title)
	default:
		wayland.SetTitle(changed.toplevel, next.Title)
	}
	switch {
	case !hadRole || !previous.Fullscreen || next.Fullscreen:
	case changed.libdecorFrame != 0:
		changed.libdecorFrame.UnsetFullscreen()
	default:
		wayland.UnsetFullscreen(changed.toplevel)
	}
	if previous.Size != next.Size && next.Size.Width > 0 && next.Size.Height > 0 {
		changed.floating = next.Size
	}
	if !next.Fullscreen && !changed.applied.demanding && changed.size != changed.floating {
		c.resizeTo(index, changed.floating)
	}
	switch {
	case !hadRole || previous.Fullscreen || !next.Fullscreen:
	case changed.libdecorFrame != 0:
		changed.libdecorFrame.SetFullscreen()
	default:
		wayland.SetFullscreen(changed.toplevel)
	}
	if hadRole && next.Hidden {
		c.hideWindow(index)
	}
	return nil
}

// hideWindow unmaps the window at index, attaching no buffer and
// committing, then destroys its role, keeping its wl_surface, so that gfx's
// surface over it stays good: no toplevel can be hidden otherwise. It lifts
// the pointer's constraint to it first, which its next show makes anew.
func (c *waylandConnection) hideWindow(index int) {
	hidden := &c.windows[index]
	hidden.releaseConstraint()
	wayland.DetachBuffer(hidden.surface)
	wayland.Commit(hidden.surface)
	hidden.destroyRole()
}

// activateWindow asks the compositor to raise the window at index and give
// it the focus, through xdg-activation where it offers it: at the first show
// with the token the process was started with, which it takes out of the
// environment where the compositor offers none too, and otherwise with a
// token it asks for, which activateWithToken uses as it arrives. The token
// asked names no surface or serial, since the plugin tracks neither the
// focus nor the input's serials yet, so a compositor may only mark the
// window as asking for attention. Where xdg-activation is missing, nothing
// raises the window.
func (c *waylandConnection) activateWindow(index int) {
	activated := &c.windows[index]
	if token, given := os.LookupEnv(activationTokenVariable); given {
		os.Unsetenv(activationTokenVariable)
		if c.activation != 0 {
			wayland.Activate(c.activation, token, activated.surface)
			return
		}
	}
	if c.activation == 0 {
		return
	}
	activated.activationToken = wayland.GetActivationToken(c.activation)
	wayland.Listen(activated.activationToken, makeWaylandTag(waylandActivationTokenTag, activated.id))
	wayland.CommitActivationToken(activated.activationToken)
}

// activateWithToken activates the window whose activation token proxy is
// with token, the string the compositor gave it, and destroys the token. A
// token of a window hidden or closed since was destroyed with its role, and
// is dropped.
func (c *waylandConnection) activateWithToken(tag uintptr, proxy wayland.Proxy, token []byte) {
	index := c.findWindowByTag(tag)
	if index < 0 || c.windows[index].activationToken != proxy {
		return
	}
	activated := &c.windows[index]
	wayland.Activate(c.activation, token, activated.surface)
	wayland.DestroyActivationToken(activated.activationToken)
	activated.activationToken = 0
}

// destroyRole destroys the window's activation token asked, its
// toplevel's decoration, its toplevel and its xdg_surface, or its libdecor
// frame, where it has them, leaving its wl_surface.
func (w *waylandWindow) destroyRole() {
	if w.activationToken != 0 {
		wayland.DestroyActivationToken(w.activationToken)
	}
	if w.decoration != 0 {
		wayland.DestroyToplevelDecoration(w.decoration)
	}
	if w.libdecorFrame != 0 {
		w.libdecorFrame.Unref()
	}
	if w.toplevel != 0 {
		wayland.DestroyToplevel(w.toplevel)
	}
	if w.xdgSurface != 0 {
		wayland.DestroyXDGSurface(w.xdgSurface)
	}
	w.activationToken = 0
	w.decoration = 0
	w.libdecorFrame = 0
	w.toplevel = 0
	w.xdgSurface = 0
	w.configured = false
	w.applied = waylandConfigure{}
}
