// Package sdl3 is the plugin that is to implement platform's window seam and
// input's keyboard and mouse seam over SDL3, on Windows, Linux (X11 and
// Wayland) and macOS, called through purego with no cgo. A game lists it,
// with wgpunative, in place of the gogpu plugin, configured with a *Config
// under PluginName.
//
// Being built: its Init loads SDL3 3.4.22, found in Config.LibraryDir, beside
// the executable or in a .app's Contents/Frameworks, or else the copy the
// redist module embeds, and checks its version; its window system opens,
// changes and closes windows, with their native handles, reports their
// resizes, scale, focus and monitor and the user's close, and sets each
// window's cursor, its shape, visibility and mode, reads the mode in force
// and moves the cursor; its input source reports the keys, their labels and
// the layout's changes, the focus, the mouse, and the text typed while a text
// field is edited, SDL's text input on in a window only meanwhile, with the
// input method's area by the field. Its binding is internal/sdl.
//
// Its files build for Windows, Linux and macOS on amd64 and arm64 alone;
// elsewhere the package holds this comment.
//
// See docs/design.md.
package sdl3
