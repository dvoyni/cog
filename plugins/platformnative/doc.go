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
// package holds this comment. No system's windows or input are built yet: its
// window systems open no window, and its input sources report nothing.
//
// See docs/design.md for the design.
package platformnative
