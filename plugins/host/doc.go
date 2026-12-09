// Package host is the plugin that implements platform's window, URL and
// operating system seams and input's keyboard and mouse seam on Windows, Linux (X11 and
// Wayland) and macOS, in Go against each system's own API, with no cgo and
// nothing shipped. A game lists it, with wgpunative, after platform and with
// input, configured with a *Config under PluginName.
//
// Its Init picks the window system it runs over: on Linux X11 or Wayland, by
// Config.LinuxWindowSystem or else the start order, Wayland where the
// compositor offers fifo-v1 and either xdg-decoration or the system's
// libdecor loads, otherwise X11 where DISPLAY is set, otherwise Wayland. A
// window system forced but missing fails the spawn, naming it. Its URL opener
// opens URLs with the system's own command, and on Android through its Java
// class's Intent.ACTION_VIEW.
//
// Its files are split by system, _windows.go, _darwin.go, _linux.go and
// _android.go, and build for Windows, Linux and macOS on amd64 and arm64,
// and for Android on arm64 with cgo, alone; elsewhere the package holds this
// comment. On Android it holds the entry point of a game's APK, which runs
// main.main once per process on a thread of its own, sends stdout and stderr
// to logcat under CogLog, and takes os.Args from the launch intent's cog.args;
// there the game's one window is the activity's, which draws at its size and
// density, its native handle emptied and given again as the activity goes to
// the background and back, which suspends and resumes the application, its
// turns reported as orientations and its orientations asked at run time, its
// safe area kept clear of the display cutout and the system bars, as its
// Java class, a NativeActivity subclass carried compiled in its redist tree
// and rebuilt by go generate, tells it; a swipe from the recent apps is a
// forced close request, the process ends as main.main returns, and the
// system's low memory is reported; and its subpackage android holds the
// APK's assets and the data path, which platform's filesystems read; its
// input source takes the first finger or stylus as touch, back as
// KeyBrowserBack, a keyboard's keys by place with their modifiers, the text
// they type while a field is edited, dead keys included, the layout's labels
// and changes, the focus, and the on-screen keyboard's edits, which its Java
// class's hidden field takes, as typed text and KeyBackspace presses; it
// binds platform's on-screen keyboard. On each desktop system windows open,
// close, take their title, size, fullscreen and visibility, and report the
// user's close, focus, resizes, scale, minimize and monitor; each window's
// cursor takes
// every shape, hides, is Confined and Locked, and warps; and the input
// source reports keys, mouse and text, with the layout's labels and changes,
// an input method's text committed by the edited field. It passes the shared
// suite, platformtest, on every system.
//
// See docs/README.md for the guide and docs/design.md for the design.
package host

//go:generate go run ./internal/generate
