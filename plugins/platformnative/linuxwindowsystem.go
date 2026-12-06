//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative

// LinuxWindowSystem is the window system the plugin runs over on Linux. It is
// the plugin's own type, not platform.WindowSystem, which names the kind of
// a native handle gfx reads, while this choice means something only to this
// plugin, on Linux.
type LinuxWindowSystem uint8

const (
	// LinuxWindowSystemAuto, the zero value, picks by the start order:
	// Wayland where the compositor offers fifo-v1 and either offers
	// xdg-decoration or the system's libdecor loads, otherwise X11 where
	// DISPLAY is set, otherwise Wayland.
	LinuxWindowSystemAuto LinuxWindowSystem = iota
	// LinuxWindowSystemX11 forces X11, through DISPLAY, XWayland included.
	LinuxWindowSystemX11
	// LinuxWindowSystemWayland forces Wayland, through WAYLAND_DISPLAY, though
	// the compositor lacks fifo-v1, where a hidden or covered window's frames
	// may stall, or decorations.
	LinuxWindowSystemWayland
)
