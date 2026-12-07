// Package platformnative is the plugin that implements platform's window and
// URL seams and input's keyboard and mouse seam on Windows, Linux (X11 and
// Wayland) and macOS, in Go against each system's own API, with no cgo and
// nothing shipped. A game lists it, with wgpunative, after platform and with
// input, configured with a *Config under PluginName.
//
// Its Init picks the window system it runs over: on Linux X11 or Wayland, by
// Config.LinuxWindowSystem or else the start order, Wayland where the
// compositor offers fifo-v1 and either xdg-decoration or the system's
// libdecor loads, otherwise X11 where DISPLAY is set, otherwise Wayland. A
// window system forced but missing fails the spawn, naming it. Its URL opener
// opens URLs with the system's own command, through libs/desktop.
//
// Its files are split by system, _windows.go, _darwin.go and _linux.go, and
// build for Windows, Linux and macOS on amd64 and arm64 alone; elsewhere the
// package holds this comment. On Windows, windows open and close, with the
// HINSTANCE and HWND as their native handle, and on macOS each hosting a
// CAMetalLayer the plugin owns as its native handle; on both the user's close
// is reported. On Windows windows also report their focus, their resizes and
// scale, 0x0 while minimized, and their monitor. On macOS windows also take
// their title, size, fullscreen and visibility, come forward as they are
// shown, and report their resizes, scale, 0x0 while minimized, focus and
// monitor, each window's cursor takes every shape, hides, and is Confined,
// Locked and moved as asked, and the mouse is read: motion, crossings,
// buttons and scrolls. The rest of their windows, macOS's keys and text,
// Windows' input, and the other systems' windows and input, are not built
// yet: those window systems open no window, and the input sources report
// nothing.
//
// See docs/README.md for the guide and docs/design.md for the design.
package platformnative
