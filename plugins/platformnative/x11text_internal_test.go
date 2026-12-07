//go:build linux && (amd64 || arm64)

package platformnative

import (
	"os"
	"os/exec"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/dbus"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// The keycodes of the keys the text tests send besides keycodeA and
// keycodeShiftL, by the server's default keymap.
const (
	keycodeS        = 31 + 8
	keycodeD        = 32 + 8
	keycodeEnter    = 28 + 8
	keycodeControlL = 29 + 8
)

// newX11TextConnection answers the connection of openX11Window, its window
// given the keyboard's focus and a text field edited in it, with IBus
// started where none answers and the Compose file of startTextWithoutIBus,
// and input collecting the changes.
func newX11TextConnection(t *testing.T) (*x11Connection, uint32) {
	t.Helper()
	startTextWithoutIBus(t)
	connection, window := openX11Window(t)
	connection.text.start(connection, 0)
	t.Cleanup(connection.text.stop)
	connection.inputCollected = true
	focusX11(t, connection, window, true)
	connection.setEdited(platform.Window{}, true)
	takeInput(connection)
	return connection, window
}

// focusX11 sends window, the connection's, a FocusIn, or a FocusOut where
// focused is false, as the server sends it as the window manager moves the
// focus, and reads it.
func focusX11(t *testing.T, connection *x11Connection, window uint32, focused bool) {
	t.Helper()
	sendFocusChange(t, connection.conn, window, focused, x11.FocusDetailNonlinear, x11.FocusModeNormal)
	connection.read()
}

// x11TextChange answers the change of char typed in the test's window.
func x11TextChange(char rune) input.Change {
	return input.Change{Kind: input.ChangeText, Char: char}
}

// checkX11Input reads what the server sent and checks the input changes it
// made against want, taking them.
func checkX11Input(t *testing.T, connection *x11Connection, what string, want ...input.Change) {
	t.Helper()
	if got := takeInput(connection); !slices.Equal(got, want) {
		t.Errorf("%s reported %+v, want %+v", what, got, want)
	}
}

func TestAnX11KeyPressedWhereAFieldIsEditedTypesItsCharacterAfterIt(t *testing.T) {
	connection, window := newX11TextConnection(t)
	const shift, control = x11ShiftMask, x11ControlMask

	sendKeys(t, connection, window,
		sentKey{keycodeShiftL, 0, true, 10},
		sentKey{keycodeS, shift, true, 20},
		sentKey{keycodeS, shift, false, 30},
		sentKey{keycodeShiftL, shift, false, 40},
		sentKey{keycodeEnter, 0, true, 50},
		sentKey{keycodeControlL, 0, true, 60},
		sentKey{keycodeD, control, true, 70},
		sentKey{keycodeControlL, control, false, 80},
	)
	checkX11Input(t, connection, "Shift and S, Enter, and Control and D",
		x11KeyChange(input.KeyLeftShift, true, input.ModifierShift),
		x11KeyChange(input.KeyS, true, input.ModifierShift), x11TextChange('S'),
		x11KeyChange(input.KeyS, false, input.ModifierShift),
		x11KeyChange(input.KeyLeftShift, false, 0),
		x11KeyChange(input.KeyEnter, true, 0),
		x11KeyChange(input.KeyLeftControl, true, input.ModifierControl),
		x11KeyChange(input.KeyD, true, input.ModifierControl),
		x11KeyChange(input.KeyLeftControl, false, 0))

	connection.setEdited(platform.Window{}, false)
	sendKeys(t, connection, window, sentKey{keycodeD, 0, true, 90})
	checkX11Input(t, connection, "D once editing stopped", x11KeyChange(input.KeyD, true, 0))
}

func TestTheX11KeysComposeThroughTheComposeFile(t *testing.T) {
	connection, window := newX11TextConnection(t)

	sendKeys(t, connection, window,
		sentKey{keycodeA, 0, true, 10},
		sentKey{keycodeA, 0, false, 20},
		sentKey{keycodeS, 0, true, 30},
		sentKey{keycodeA, 0, true, 40},
		sentKey{keycodeD, 0, true, 50},
		sentKey{keycodeS, 0, true, 60},
	)

	checkX11Input(t, connection, "A then S, A then D, and S",
		x11KeyChange(input.KeyA, true, 0), x11KeyChange(input.KeyA, false, 0),
		x11KeyChange(input.KeyS, true, 0), x11TextChange('ß'),
		x11KeyChange(input.KeyA, true, 0), x11KeyChange(input.KeyD, true, 0),
		x11KeyChange(input.KeyS, true, 0), x11TextChange('s'))
}

func TestIBusHasTheFocusWhileTheFocusedX11WindowHasAFieldEdited(t *testing.T) {
	connection, window := newX11TextConnection(t)
	text := &connection.text
	if !text.focused {
		t.Fatal("IBus has no focus with a field edited in the window focused")
	}

	focusX11(t, connection, window, false)
	if text.focused {
		t.Error("IBus has the focus after the window edited lost it")
	}
	focusX11(t, connection, window, true)
	connection.setEdited(platform.Window{}, false)
	if text.focused {
		t.Error("IBus has the focus after editing stopped")
	}
}

func TestIBusOnX11IsGivenTheFieldInRootPixelsFollowingItsWindow(t *testing.T) {
	connection, _ := newX11TextConnection(t)
	open := &connection.windows[0]
	open.x = 100
	open.y = 50
	open.scale = 2

	connection.setEditedArea(platform.Window{}, platform.Rect{X: 40.5, Y: 60.25, Width: 120, Height: 24}, 30)
	// In window space 70, 60, 91 by 25; in pixels at 2 from the window's
	// origin on the root.
	if want := (linuxInputMethodArea{x: 240, y: 170, width: 182, height: 50}); connection.text.area != want {
		t.Errorf("IBus was given %+v, want %+v", connection.text.area, want)
	}

	open.x = 300
	connection.pollInputMethod()
	if want := (linuxInputMethodArea{x: 440, y: 170, width: 182, height: 50}); connection.text.area != want {
		t.Errorf("after the window moved IBus was given %+v, want %+v", connection.text.area, want)
	}
}

func TestIBusOnX11ReportsTheKeysItLetsThroughWithTheirTextAndWhatItForwardsAndCommits(t *testing.T) {
	connection, _ := newX11TextConnection(t)
	handler := linuxInputMethod{text: &connection.text, system: connection}
	connection.text.held[1] = linuxHeldKey{tag: 1, change: x11KeyChange(input.KeyA, true, 0), keysym: 'a'}

	handler.Key(1)
	handler.ForwardKey('D', 32, x11ShiftMask)
	handler.ForwardKey('D', 32, x11ShiftMask|dbus.ReleaseMask)
	handler.CommitText([]byte("日"))

	checkX11Input(t, connection, "a key let through, Shift and D forwarded and a commit",
		x11KeyChange(input.KeyA, true, 0), x11TextChange('a'),
		x11KeyChange(input.KeyD, true, input.ModifierShift), x11TextChange('D'),
		x11KeyChange(input.KeyD, false, input.ModifierShift),
		x11TextChange('日'))
}

// TestAnX11KeyTypesInTheGroupItsStateNames adds German to the server's
// layout, US as Xvfb starts, and sends Y in each group, which a key's state
// names in its bits 13 and 14: it types y in US's and z in German's. It
// runs on an X server of the test process's own alone.
func TestAnX11KeyTypesInTheGroupItsStateNames(t *testing.T) {
	if os.Getenv(ownXServerVariable) == "" {
		t.Skip("an X server's layout is every client's: TestLabelsFollowTheLayoutOnAnXServerOfItsOwn runs this test on an X server of its own")
	}
	connection, window := newX11TextConnection(t)
	setLayout := func(layout string) {
		t.Helper()
		if output, err := exec.Command("setxkbmap", "-layout", layout).CombinedOutput(); err != nil {
			t.Fatalf("setxkbmap: %v: %s", err, output)
		}
	}
	t.Cleanup(func() { setLayout("us") })
	setLayout("us,de")
	for deadline := time.Now().Add(2 * time.Second); connection.keyboard.keymap.Label(keycodeY, 1) != 'z'; time.Sleep(10 * time.Millisecond) {
		if time.Now().After(deadline) {
			t.Fatal("the keymap with German as its second group was not read in 2s")
		}
		connection.read()
	}
	takeInput(connection)

	const german = 1 << 13
	sendKeys(t, connection, window, sentKey{keycodeY, 0, true, 10}, sentKey{keycodeY, german, true, 20})
	checkX11Input(t, connection, "Y in US's group and in German's",
		x11KeyChange(input.KeyY, true, 0), x11TextChange('y'),
		x11KeyChange(input.KeyY, true, 0), x11TextChange('z'))
}
