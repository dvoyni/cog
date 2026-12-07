//go:build linux && (amd64 || arm64)

package platformnative

import (
	"os"
	"os/exec"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// The keycodes of the keys the tests send, by the server's default keymap.
const (
	keycodeA        = 30 + 8
	keycodeY        = 21 + 8
	keycodeZ        = 44 + 8
	keycodeCapsLock = 58 + 8
	keycodeShiftL   = 42 + 8
)

// sentKey is a key event a test sends: its keycode, its state, whether it
// is a press, and its time.
type sentKey struct {
	keycode uint8
	state   uint16
	pressed bool
	time    uint32
}

// sendKeys sends window, the connection's, each of keys as the server sends
// it, over the connection itself, and waits one round trip. It allocates
// nothing.
func sendKeys(t testing.TB, connection *x11Connection, window uint32, keys ...sentKey) {
	t.Helper()
	for _, key := range keys {
		kind := uint8(x11.KindKeyRelease)
		if key.pressed {
			kind = x11.KindKeyPress
		}
		if err := connection.conn.SendKeyEvent(window, 0, kind, x11.KeyEvent{Keycode: key.keycode, Time: key.time, Window: window, State: key.state}); err != nil {
			t.Fatal(err)
		}
	}
	if err := connection.conn.Roundtrip(); err != nil {
		t.Fatal(err)
	}
}

// takeInput reads what the server sent and answers the input changes it
// made, taking them.
func takeInput(connection *x11Connection) []input.Change {
	connection.read()
	changes := slices.Clone(connection.inputChanges)
	connection.inputChanges = connection.inputChanges[:0]
	return changes
}

// x11KeyChange is the change of key going down in the test's window, or up,
// with modifiers in force.
func x11KeyChange(key input.Key, pressed bool, modifiers input.Modifiers) input.Change {
	return input.Change{Kind: input.ChangeKey, Key: key, Pressed: pressed, Modifiers: modifiers}
}

func TestAModifierKeyIsReportedWithWhatItSetsInForceAfterIt(t *testing.T) {
	connection, window := openX11Window(t)
	const shift, lock = x11ShiftMask, x11LockMask

	// The server's state is the one before each event: Shift held over A,
	// then Caps Lock locked by a press and unlocked by the next release.
	sendKeys(t, connection, window,
		sentKey{keycodeShiftL, 0, true, 10},
		sentKey{keycodeA, shift, true, 20},
		sentKey{keycodeA, shift, false, 30},
		sentKey{keycodeShiftL, shift, false, 40},
		sentKey{keycodeCapsLock, 0, true, 50},
		sentKey{keycodeCapsLock, lock, false, 60},
		sentKey{keycodeCapsLock, lock, true, 70},
		sentKey{keycodeCapsLock, lock, false, 80},
	)

	want := []input.Change{
		x11KeyChange(input.KeyLeftShift, true, input.ModifierShift),
		x11KeyChange(input.KeyA, true, input.ModifierShift),
		x11KeyChange(input.KeyA, false, input.ModifierShift),
		x11KeyChange(input.KeyLeftShift, false, 0),
		x11KeyChange(input.KeyCapsLock, true, input.ModifierCapsLock),
		x11KeyChange(input.KeyCapsLock, false, input.ModifierCapsLock),
		x11KeyChange(input.KeyCapsLock, true, input.ModifierCapsLock),
		x11KeyChange(input.KeyCapsLock, false, 0),
	}
	if got := takeInput(connection); !slices.Equal(got, want) {
		t.Errorf("the keys reported %+v, want %+v", got, want)
	}
}

func TestARepeatOfAServerWithoutDetectableAutorepeatIsFoldedIntoAPress(t *testing.T) {
	connection, window := openX11Window(t)
	repeat := []sentKey{{keycodeA, 0, true, 10}, {keycodeA, 0, false, 50}, {keycodeA, 0, true, 50}, {keycodeA, 0, false, 60}}

	// The server sets detectable autorepeat, so a release and a press at the
	// same time are the user's.
	if !connection.keyboard.detectableAutorepeat {
		t.Fatal("detectable autorepeat did not take")
	}
	sendKeys(t, connection, window, repeat...)
	if got := takeInput(connection); len(got) != 4 {
		t.Errorf("with detectable autorepeat a press, a release, a press and a release at once reported %+v, want all four", got)
	}

	// Without it, they are the server's repeat.
	connection.keyboard.detectableAutorepeat = false
	sendKeys(t, connection, window, repeat...)
	want := []input.Change{x11KeyChange(input.KeyA, true, 0), x11KeyChange(input.KeyA, true, 0), x11KeyChange(input.KeyA, false, 0)}
	if got := takeInput(connection); !slices.Equal(got, want) {
		t.Errorf("without detectable autorepeat the repeat reported %+v, want %+v", got, want)
	}
}

func TestAKeyOfAWindowNotOpenIsDropped(t *testing.T) {
	connection, window := openX11Window(t)
	other := otherWindow(t, connection)

	sendKeys(t, connection, other, sentKey{keycodeA, 0, true, 10})
	sendKeys(t, connection, window, sentKey{0, 0, true, 20}, sentKey{8 + 84, 0, true, 30})

	if got := takeInput(connection); len(got) != 0 {
		t.Errorf("a key of a window not open, a keycode below 8 and one naming no key reported %+v, want nothing", got)
	}
}

// otherWindow makes a window over connection that is not one the plugin
// opened, destroyed as the test ends.
func otherWindow(t *testing.T, connection *x11Connection) uint32 {
	t.Helper()
	id, err := connection.conn.NewID()
	if err != nil {
		t.Fatal(err)
	}
	if err := connection.conn.CreateWindow(id, connection.conn.Setup().Screen.Root, 8, 8, x11EventMask); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = connection.conn.DestroyWindow(id) })
	return id
}

// ownXServerVariable names the environment variable set in a test process
// that runs on an X server of its own, as platformnative_test's
// TestLabelsFollowTheLayoutOnAnXServerOfItsOwn runs it, whose layout its
// tests may switch: a server's layout is every client's.
const ownXServerVariable = "COG_PLATFORMNATIVE_TEST_OWN_X_SERVER"

// TestANewKeymapIsALayoutChangeWhereItsLabelsDiffer sets the server's
// layout to German, US as Xvfb starts, and again, and back: the first is a
// layout change with Y and Z swapped, the second none. It runs on an X
// server of the test process's own alone.
func TestANewKeymapIsALayoutChangeWhereItsLabelsDiffer(t *testing.T) {
	if os.Getenv(ownXServerVariable) == "" {
		t.Skip("an X server's layout is every client's: TestLabelsFollowTheLayoutOnAnXServerOfItsOwn runs this test on an X server of its own")
	}
	connection, _ := openX11Window(t)
	connection.inputCollected = true
	setLayout := func(layout string) {
		t.Helper()
		if output, err := exec.Command("setxkbmap", "-layout", layout).CombinedOutput(); err != nil {
			t.Fatalf("setxkbmap: %v: %s", err, output)
		}
	}
	t.Cleanup(func() { setLayout("us") })

	setLayout("de")
	if !pumpUntilLayoutChanged(t, connection) {
		t.Fatal("no layout change was reported in 2s")
	}
	if y, z := connection.keyboard.labels[input.KeyY], connection.keyboard.labels[input.KeyZ]; y != 'z' || z != 'y' {
		t.Errorf("in German Y and Z are labelled %q and %q, want 'z' and 'y'", y, z)
	}

	setLayout("de")
	if pumpUntilLayoutChanged(t, connection) {
		t.Error("the same keymap again was reported a layout change")
	}
}

// pumpUntilLayoutChanged reads what the server sends until a layout change
// is reported, for 2s at most, failing the test on any other input change.
// It answers whether one came.
func pumpUntilLayoutChanged(t *testing.T, connection *x11Connection) bool {
	t.Helper()
	for deadline := time.Now().Add(2 * time.Second); time.Now().Before(deadline); time.Sleep(10 * time.Millisecond) {
		for _, change := range takeInput(connection) {
			if change.Kind != input.ChangeLayout {
				t.Errorf("the switch reported %+v, want the layout changed alone", change)
			}
			return true
		}
	}
	return false
}

func TestAPumpThroughKeysAllocatesNothing(t *testing.T) {
	connection, window := openX11Window(t)
	connection.inputCollected = true
	burst := []sentKey{
		{keycodeShiftL, 0, true, 10}, {keycodeA, x11ShiftMask, true, 20}, {keycodeA, x11ShiftMask, true, 30},
		{keycodeA, x11ShiftMask, false, 40}, {keycodeShiftL, x11ShiftMask, false, 50},
	}
	pump := func() {
		sendKeys(t, connection, window, burst...)
		connection.read()
		if len(connection.inputChanges) != len(burst) {
			t.Fatalf("the burst reported %+v, want its %d keys", connection.inputChanges, len(burst))
		}
		connection.inputChanges = connection.inputChanges[:0]
	}
	pump()

	if allocations := testing.AllocsPerRun(50, pump); allocations != 0 {
		t.Errorf("a pump through keys allocated %v times, want none", allocations)
	}
}
