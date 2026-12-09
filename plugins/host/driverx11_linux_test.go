//go:build !android && (amd64 || arm64)

package host_test

import (
	"errors"
	"fmt"
	"os"
	"os/exec"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
)

// x11Driver is the driver where the start order picks X11: what the server
// and the window manager send it makes, as real events where a client can
// send them, and what the server shows it reads.
type x11Driver struct{ *driver }

// Plugin answers a new plugin, for a new test, once the window manager, if
// one runs, has handled what the last test's windows sent it, since the
// server gives the new plugin's connection the XIDs of the last one's.
func (d x11Driver) Plugin(mainWindow *platform.WindowEntry) (kernel.Plugin, any) {
	if err := host.SettleX11WindowManager(); err != nil {
		panic(fmt.Sprintf("host's X11 driver: %v", err))
	}
	return d.driver.Plugin(mainWindow)
}

// What the driver answers for what it cannot make or read on X11 yet, each
// with the ticket building it, made once, so that answering allocates
// nothing.
var (
	errX11NoWindowManager = platformtest.Unsupported("no window manager runs on the X server to minimize a window and restore it, as CI's openbox step runs one")
	errX11Unmade          = platformtest.Unsupported("the key has no evdev code, or a modifier no real modifier in the server's keymap")
	errSharedXServer      = platformtest.Unsupported("an X server's layout is every client's: TestLabelsFollowTheLayoutOnAnXServerOfItsOwn runs this test on an X server of its own")
)

// unbuiltOnX11 names, for each of the suite's tests host cannot
// pass on X11 yet, the ticket that builds what it checks. A test that calls
// a "make" or "read" method of the driver's first needs none: the method's
// answer skips it.
var unbuiltOnX11 = map[string]string{}

// Unbuilt answers why host cannot pass test on X11 yet, "" for a
// test it passes or one a method's answer skips.
func (x11Driver) Unbuilt(test string) string { return unbuiltOnX11[test] }

// RequestClose sends window WM_DELETE_WINDOW as the window manager does at
// its close button, a ClientMessage the server delivers to the plugin, and
// waits until the plugin has read it, for its next pump to report.
func (d x11Driver) RequestClose(window platform.Window) error {
	open, err := host.RequestX11Close(d.plugin, window)
	if !open {
		return errNotOpen
	}
	return err
}

// Focus sends window the FocusIn the server sends as it gains the
// keyboard's focus, or the FocusOut as it loses it, over the plugin's
// connection to the window with no event mask, which the server delivers to
// the plugin, and waits until the plugin has read it: a hidden window takes
// no focus the server gives.
func (d x11Driver) Focus(window platform.Window, focused bool) error {
	open, err := host.MakeX11Focus(d.plugin, window, focused)
	if !open {
		return errNotOpen
	}
	return err
}

// Minimize has the window manager minimize window, or restore it, as a
// user's minimize button and taskbar click do, and waits until the server
// has handled the request, the window manager acting on it after. It
// answers unsupported where no window manager runs.
func (d x11Driver) Minimize(window platform.Window, minimized bool) error {
	open, err := host.MinimizeX11(d.plugin, window, minimized)
	switch {
	case !open:
		return errNotOpen
	case errors.Is(err, host.ErrNoX11WindowManager):
		return errX11NoWindowManager
	}
	return err
}

// x11KeyTime is the time of the last key the driver made, which each key
// made after it passes, so that no release and press it makes are taken for
// a repeat the server made without detectable autorepeat.
var x11KeyTime uint32

// Key sends window the key's KeyPress or KeyRelease as the server sends it,
// with modifiers in force after it, the plugin having made the window and
// so taking what is sent to it with no mask: a repeat is a press of the key
// held, as the server sends it with detectable autorepeat. A hidden window
// takes no key from the keyboard, nor from XTEST, so the event is sent.
func (d x11Driver) Key(window platform.Window, key input.Key, modifiers input.Modifiers, pressed, _ bool) error {
	x11KeyTime += 10
	open, made, err := host.MakeX11Key(d.plugin, window, key, modifiers, pressed, x11KeyTime)
	switch {
	case !open:
		return errNotOpen
	case !made:
		return errX11Unmade
	}
	return err
}

// x11Pointer is where the driver last made the pointer: the window it
// entered, and whether it is still in it, which ShownCursor reads the
// cursor of.
var x11Pointer struct {
	window platform.Window
	in     bool
}

// Cross feeds the plugin's decoder the XInput 2 enter of window, where the
// pointer was last, or its leave, as the server sends them, and keeps where
// it makes the pointer, for ShownCursor: in window, or in none of the
// plugin's where entered is false. A hidden window takes no pointer, not
// even XTEST's, and no client can send another XInput 2's events. An enter
// leaves the window the pointer was in first, as the server does.
func (d x11Driver) Cross(window platform.Window, entered bool) error {
	x11Pointer.window = window
	x11Pointer.in = entered
	if !host.MakeX11Cross(d.plugin, window, entered) {
		return errNotOpen
	}
	return nil
}

// Title reads window's title as the server holds it for the window manager
// to show, its _NET_WM_NAME.
func (d x11Driver) Title(window platform.Window) (string, error) {
	title, open, err := host.ReadX11Title(d.plugin, window)
	if !open {
		return "", errNotOpen
	}
	return title, err
}

// Shown reads whether window is mapped on the server, once the window
// manager has mapped it.
func (d x11Driver) Shown(window platform.Window) (bool, error) {
	shown, open, err := host.ReadX11Shown(d.plugin, window)
	if !open {
		return false, errNotOpen
	}
	return shown, err
}

// ShownCursor reads the cursor the server shows where the driver last made
// the pointer: in a window of the plugin's, the cursor the plugin set on
// it, as the server names it, the blank one hidden, with the shape the
// window asks; in none, the root's, the default arrow, visible. A cursor is
// the window's on X11, shown while the pointer is in it, so the window's is
// what shows there, though the windows the suite crosses are hidden, which
// no real pointer enters.
func (d x11Driver) ShownCursor() (platform.CursorShape, bool, error) {
	if !x11Pointer.in {
		return platform.CursorShapeDefault, true, nil
	}
	shape, visible, open, err := host.ReadX11Cursor(d.plugin, x11Pointer.window)
	if !open {
		return 0, false, errNotOpen
	}
	return shape, visible, err
}

// Motion feeds the plugin's decoder the mouse's raw motion by delta, which
// the server sends first while the plugin selects it, as a locked window's
// moves by, then the XInput 2 motion to position in window, or window's
// enter there where the pointer is elsewhere, as the server sends them, and
// keeps the pointer in window, for ShownCursor.
func (d x11Driver) Motion(window platform.Window, position, delta platform.Point) error {
	if !host.MakeX11RawMotion(d.plugin, window, delta) || !host.MakeX11Motion(d.plugin, window, position) {
		return errNotOpen
	}
	x11Pointer.window = window
	x11Pointer.in = true
	return nil
}

// Button feeds the plugin's decoder the XInput 2 press of button at
// position in window, or its release, with the modifiers of the keys made
// before it, as the server sends it, the pointer brought there first, as
// Motion brings it, where it is elsewhere, and keeps the pointer in window,
// for ShownCursor.
func (d x11Driver) Button(window platform.Window, button input.Key, pressed bool, position platform.Point) error {
	if !host.MakeX11Button(d.plugin, window, button, pressed, position) {
		return errNotOpen
	}
	x11Pointer.window = window
	x11Pointer.in = true
	return nil
}

// Wheel feeds the plugin's decoder a touchpad's turn by lines in window, as
// the server sends it with XInput 2's smooth scrolling: the virtual core
// pointer switched to the touchpad, and its scroll valuators' motion, with
// the modifiers of the keys made before it, the pointer brought to position
// first and kept there, as for a button.
func (d x11Driver) Wheel(window platform.Window, lines, position platform.Point) error {
	if !host.MakeX11Wheel(d.plugin, window, lines, position) {
		return errNotOpen
	}
	x11Pointer.window = window
	x11Pointer.in = true
	return nil
}

// Text has the plugin told text committed in window as IBus's input
// context tells it a commit, once the plugin has window focused, as it
// sends window a FocusIn where it lacks the focus, and has settled its
// lookup of IBus: no client can have an IME commit, and on X11 nothing else
// commits text. Where an IME answers on the bus, Text is unsupported, as on
// Wayland.
func (d x11Driver) Text(window platform.Window, text string) error {
	open, err := host.MakeX11Text(d.plugin, window, text)
	switch {
	case !open:
		return errNotOpen
	case errors.Is(err, host.ErrInputMethodFound):
		return errInputMethodFound
	}
	return err
}

// SwitchLayout adds German to the server's layout, US as Xvfb starts, with
// setxkbmap, and locks its group, as the user switching to it does, or
// locks the first group and sets US alone back. The plugin hears of the
// keymap's change and of the group's from XKB's notifies. A server's layout
// is every client's, so it switches only on an X server of the test
// process's own, where TestLabelsFollowTheLayoutOnAnXServerOfItsOwn runs it.
func (d x11Driver) SwitchLayout(_ platform.Window, german bool) error {
	if os.Getenv(host.OwnXServerVariable) == "" {
		return errSharedXServer
	}
	if german {
		if err := runSetxkbmap("-layout", "us,de"); err != nil {
			return err
		}
		return host.LockX11Group(d.plugin, 1)
	}
	if err := host.LockX11Group(d.plugin, 0); err != nil {
		return err
	}
	return runSetxkbmap("-layout", "us")
}

// runSetxkbmap runs setxkbmap with arguments, answering what it said where
// it failed.
func runSetxkbmap(arguments ...string) error {
	if output, err := exec.Command("setxkbmap", arguments...).CombinedOutput(); err != nil {
		return fmt.Errorf("setxkbmap %v: %w: %s", arguments, err, output)
	}
	return nil
}

// errNoScreenSaverSuspend is what DeviceKeptAwake answers where the server
// lacks MIT-SCREEN-SAVER at 1.1, which the plugin suspends its screensaver
// through.
var errNoScreenSaverSuspend = platformtest.Unsupported("the X server lacks MIT-SCREEN-SAVER 1.1, so only the session's D-Bus inhibition, unit-tested in internal/dbus, keeps the device awake")

// DeviceKeptAwake answers whether the plugin suspended the server's
// screensaver: no client can read a suspend back. The session's inhibition
// over D-Bus is internal/dbus's to test.
func (d x11Driver) DeviceKeptAwake() (bool, error) {
	keptAwake, suspendable := host.X11KeptAwake(d.plugin)
	if !suspendable {
		return false, errNoScreenSaverSuspend
	}
	return keptAwake, nil
}

// TextInput answers whether the plugin turned text input on in window, and
// the area it keeps there for IBus, in window space, with its cursor's
// offset: no client can read back what IBus holds.
func (d x11Driver) TextInput(window platform.Window) (bool, platform.Rect, int, error) {
	on, area, cursor, open := host.X11TextInput(d.plugin, window)
	if !open {
		return false, platform.Rect{}, 0, errNotOpen
	}
	return on, area, cursor, nil
}

// MeetsGate answers nil: the plugin allocates nothing through the idle
// pump, nor through the keys and the pointer of a burst, whose text Text
// answers unbuilt until cog#1311.
func (x11Driver) MeetsGate(platformtest.Gate) error { return nil }
