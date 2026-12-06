// Package platformnative is the plugin that implements platform's window and
// URL seams and input's keyboard and mouse seam on Windows, Linux (X11 and
// Wayland) and macOS, in Go against each system's own API, with no cgo and
// nothing shipped. A game lists it, with wgpunative, after platform and with
// input, in place of sdl3, configured with a *Config under PluginName.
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
// package holds this comment. On Windows its windows open and close, with
// their native handles, and the user's close of one is reported; changing a
// window, its cursor and its monitor are not built yet there, nor any window
// on Linux and macOS, and no system's input source reports anything yet.
//
// See docs/design.md for the design.
package platformnative
