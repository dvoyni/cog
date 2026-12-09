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
// so that what the suite's allocation gates measure of a pump is the
// plugin's: SwitchLayout alone may, since a switch of the system's layout
// is the system's own work, as running setxkbmap, which no gate makes.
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
	// Motion makes the mouse's move in window, the window the pointer is in,
	// to position by delta, both in window space: delta is the mouse's own
	// motion, which a move of a locked cursor carries alone.
	Motion(window platform.Window, position, delta platform.Point) error
	// Button makes the mouse's button whose key is button, KeyMouseLeft to
	// KeyMouse5, going down at position in window, in window space, or up
	// when pressed is false.
	Button(window platform.Window, button input.Key, pressed bool, position platform.Point) error
	// Wheel makes the mouse's wheel turning by lines, X to the right and Y
	// toward the user, as input's ScrollEvent counts them, with the pointer
	// at position in window, in window space.
	Wheel(window platform.Window, lines, position platform.Point) error
	// Text makes text committed in window, the window with the keyboard's
	// focus, while its text input is on, all at once, as an input method
	// commits it or a layout types a character.
	Text(window platform.Window, text string) error
	// SwitchLayout makes the user's switch of the keyboard's layout to
	// German, which prints z on Y's place and y on Z's, or back to the
	// layout in force before when german is false, with window, a window
	// open, the one the system tells of it. The plugin reports the switch at
	// the first pump after the system tells it.
	SwitchLayout(window platform.Window, german bool) error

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
	// TextInput answers whether the system's text input is on in window,
	// and the area it holds there for an input method, in window space,
	// with the offset of the text's cursor from its left edge, in
	// window-space points: zero while none is held.
	TextInput(window platform.Window) (on bool, area platform.Rect, cursor int, err error)
	// DeviceKeptAwake answers whether the system keeps the device awake for
	// the plugin, its display from sleeping and its screensaver from
	// starting after the idle timeout, as DeviceSleepSocket asks.
	DeviceKeptAwake() (bool, error)

	// MeetsGate answers nil where the plugin allocates nothing on the path
	// gate measures, and an error made by Unsupported where it cannot yet,
	// saying why, for the gate to skip saying it, as on Wayland's input
	// path until purego#562 is released.
	MeetsGate(gate Gate) error
}

// Gate names an allocation gate of the suite, the path of the plugin it
// measures, for a Driver's MeetsGate.
type Gate int

const (
	// GateIdlePump measures a pump with nothing made: platform's
	// ProcessEvents and input's ProcessInput.
	GateIdlePump Gate = iota
	// GateInputBurst measures a pump through a burst of keys, pointer
	// events and text, made by the driver, and input's ProcessInput over
	// them: what the driver answers Unsupported for is left out, and the
	// rest measured.
	GateInputBurst
)

// Unsupported answers the error a Driver's method answers for what it cannot
// do on this system, or not yet, with reason saying why, which the test
// skipped says. A driver makes each once, beforehand, so that answering it
// allocates nothing.
func Unsupported(reason string) error { return &unsupported{reason: reason} }

// unsupported is the error Unsupported answers.
type unsupported struct{ reason string }

func (err *unsupported) Error() string { return "unsupported: " + err.reason }
