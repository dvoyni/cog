package platformtest

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// Driver is what a window plugin's test gives Run, implemented in the
// plugin's own test package: the plugin to spawn, the events only the system
// makes, made for the plugin to report, and what the system shows of the
// plugin's windows, read back. It speaks cog's types, windows as
// platform.Window, keys as input.Key and points in window space, and maps
// them to its system's.
//
// The suite calls every method on the process's main thread, one test at a
// time, and each but Plugin for the plugin Plugin last answered, in the
// kernel spawned with it. A method that cannot do what it is asked on this
// system, or not yet, answers an error made by Unsupported, and the suite
// skips the test, saying why; any other error fails it.
//
// A method making an event makes it as the system would, for the plugin's
// next pump to report: a real event of the system where the system makes
// one reliably and unattended, and otherwise an event shaped as the system's
// fed to the plugin's own decoding, never a change to the plugin's state. It
// allocates nothing, building the event into storage prepared beforehand,
// so that what the suite measures of a pump is the plugin's.
type Driver interface {
	// Plugin answers a new instance of the plugin, spawned after platform
	// and input, and its config, which opens mainWindow as the main window
	// unless mainWindow is nil.
	Plugin(mainWindow *platform.WindowEntry) (plugin kernel.Plugin, config any)

	// RequestClose makes the user's close of window, which the window
	// manager sends as the user clicks its close button.
	RequestClose(window platform.Window) error
	// Focus makes window's gain of the keyboard's focus, or its loss when
	// focused is false.
	Focus(window platform.Window, focused bool) error
	// Minimize makes window's minimize, or its restore when minimized is
	// false.
	Minimize(window platform.Window, minimized bool) error
	// Key makes the key at key's place going down in window, the window with
	// the keyboard's focus, or up when pressed is false, with modifiers in
	// force, and a repeat of a key held down when repeat is true.
	Key(window platform.Window, key input.Key, modifiers input.Modifiers, pressed, repeat bool) error
	// Cross makes the pointer entering window, or leaving it when entered is
	// false.
	Cross(window platform.Window, entered bool) error

	// Title answers the title the system shows on window.
	Title(window platform.Window) (string, error)
	// Shown answers whether the system shows window.
	Shown(window platform.Window) (bool, error)
	// ShownCursor answers the cursor the system shows over the plugin's
	// windows, the one asked for the window the pointer last entered: its
	// shape, and whether it is visible.
	ShownCursor() (shape platform.CursorShape, visible bool, err error)
	// WindowSystem answers the window system the plugin started on, which
	// every native handle it gives names.
	WindowSystem() (platform.WindowSystem, error)
}

// Unsupported answers the error a Driver's method answers for what it cannot
// do on this system, or not yet, with reason saying why, which the test
// skipped says. A driver makes each once, beforehand, so that answering it
// allocates nothing.
func Unsupported(reason string) error { return &unsupported{reason: reason} }

// unsupported is the error Unsupported answers.
type unsupported struct{ reason string }

func (err *unsupported) Error() string { return "unsupported: " + err.reason }
