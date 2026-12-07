//go:build linux && (amd64 || arm64)

package platformnative

import (
	"os"
	"path/filepath"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
	"github.com/dvoyni/cog/plugins/platformnative/internal/xkb"
	"golang.org/x/sys/unix"
)

// The evdev codes of the keys the tests press, as wl_keyboard.key carries
// them.
const (
	evdevA          = 30
	evdevS          = 31
	evdevLeftShift  = 42
	evdevUnassigned = 240
)

// The surfaces of the windows the tests' connection has open.
const firstSurface, secondSurface wayland.Proxy = 0x10, 0x20

// The windows the tests' connection has open, opened in a window manager of
// their own, so that they are two.
var firstWindow, secondWindow = func() (platform.Window, platform.Window) {
	var manager platform.WindowManager
	return manager.Open(platform.WindowEntry{Hidden: true}), manager.Open(platform.WindowEntry{Hidden: true})
}()

// pressedAt is when the tests press their first key.
var pressedAt = time.Unix(1000, 0)

// at answers the time milliseconds after pressedAt.
func at(milliseconds int) time.Time {
	return pressedAt.Add(time.Duration(milliseconds) * time.Millisecond)
}

// readTestKeymap reads the keymap testdata/keymap/name.xkb of internal/xkb.
func readTestKeymap(t *testing.T, name string) []byte {
	t.Helper()
	text, err := os.ReadFile(filepath.Join("internal", "xkb", "testdata", "keymap", name+".xkb"))
	if err != nil {
		t.Fatal(err)
	}
	return text
}

// newKeyboardConnection answers a connection with two windows open, holding
// no compositor, whose keyboard has the US keymap and the focus in the
// first window, repeating 25 times a second after 400 ms, and whose input
// source has collected its changes once.
func newKeyboardConnection(t *testing.T) *waylandConnection {
	t.Helper()
	c := &waylandConnection{windows: []waylandWindow{
		{window: firstWindow, id: 1, surface: firstSurface},
		{window: secondWindow, id: 2, surface: secondSurface},
	}}
	keymap, err := xkb.ReadKeymap(readTestKeymap(t, "us"))
	if err != nil {
		t.Fatal(err)
	}
	c.keyboard.keymap = keymap
	c.keyboard.collected = true
	c.setRepeatInfo(25, 400)
	c.enterKeyboard(firstSurface)
	takeKeyboardChanges(c)
	c.changes = c.changes[:0]
	return c
}

// takeKeyboardChanges answers the input changes c's keyboard decoded since
// the last call, taken as the input source's AppendChanges takes them.
func takeKeyboardChanges(c *waylandConnection) []input.Change {
	return c.keyboard.appendChanges(nil)
}

// keyChange answers the change of key going down in the first window, or
// up, with modifiers in force.
func keyChange(key input.Key, pressed bool, modifiers input.Modifiers) input.Change {
	return input.Change{Kind: input.ChangeKey, Window: firstWindow, Key: key, Pressed: pressed, Modifiers: modifiers}
}

// checkChanges fails the test where c's keyboard decoded other changes than
// want since the last call.
func checkChanges(t *testing.T, c *waylandConnection, what string, want ...input.Change) {
	t.Helper()
	if got := takeKeyboardChanges(c); !slices.Equal(got, want) {
		t.Errorf("%s reported %v, want %v", what, got, want)
	}
}

func TestAKeyHeldRepeatsAfterTheDelayAtTheRate(t *testing.T) {
	c := newKeyboardConnection(t)
	pressed := keyChange(input.KeyA, true, 0)

	c.pressKey(evdevA, wayland.KeyPressed, pressedAt)
	c.countRepeats(at(399))
	checkChanges(t, c, "a press, before the delay passed,", pressed)

	c.countRepeats(at(400))
	checkChanges(t, c, "the delay passing", pressed)

	c.countRepeats(at(519))
	checkChanges(t, c, "119 ms more at 25 a second", pressed, pressed)

	c.countRepeats(at(520))
	c.pressKey(evdevA, wayland.KeyReleased, at(530))
	c.countRepeats(at(2000))
	checkChanges(t, c, "a repeat and the release", pressed, keyChange(input.KeyA, false, 0))
}

func TestARateOfZeroRepeatsNothing(t *testing.T) {
	c := newKeyboardConnection(t)
	c.setRepeatInfo(0, 400)

	c.pressKey(evdevA, wayland.KeyPressed, pressedAt)
	c.countRepeats(at(10_000))

	checkChanges(t, c, "a key held for 10 s at a rate of 0", keyChange(input.KeyA, true, 0))
}

func TestAnotherKeysPressStopsTheRepeatAndTheNewestKeyRepeats(t *testing.T) {
	c := newKeyboardConnection(t)
	c.pressKey(evdevA, wayland.KeyPressed, pressedAt)
	c.countRepeats(at(400))
	takeKeyboardChanges(c)

	c.pressKey(evdevS, wayland.KeyPressed, at(410))
	c.countRepeats(at(809))
	checkChanges(t, c, "S pressed while A repeats, before S's delay passed,", keyChange(input.KeyS, true, 0))

	c.countRepeats(at(810))
	checkChanges(t, c, "S's delay passing", keyChange(input.KeyS, true, 0))

	c.pressKey(evdevS, wayland.KeyReleased, at(820))
	c.countRepeats(at(2000))
	checkChanges(t, c, "S released while A is held", keyChange(input.KeyS, false, 0))
}

func TestAKeyThatDoesNotRepeatStopsTheRepeatAndRepeatsNot(t *testing.T) {
	c := newKeyboardConnection(t)
	c.pressKey(evdevA, wayland.KeyPressed, pressedAt)

	c.pressKey(evdevLeftShift, wayland.KeyPressed, at(100))
	c.countRepeats(at(2000))

	checkChanges(t, c, "Shift pressed while A is held", keyChange(input.KeyA, true, 0), keyChange(input.KeyLeftShift, true, 0))
}

func TestTheFocusLeavingStopsTheRepeat(t *testing.T) {
	c := newKeyboardConnection(t)
	c.pressKey(evdevA, wayland.KeyPressed, pressedAt)

	c.leaveKeyboard()
	c.countRepeats(at(2000))

	checkChanges(t, c, "the focus leaving while A is held",
		keyChange(input.KeyA, true, 0),
		input.Change{Kind: input.ChangeFocus, Window: firstWindow})
	if want := []platform.WindowChange{{Kind: platform.WindowChangeFocus, Window: firstWindow}}; !slices.Equal(c.changes, want) {
		t.Errorf("the focus leaving reported %v to platform, want %v", c.changes, want)
	}
}

func TestARepeatTheCompositorCountsIsAPressAndNoneIsCounted(t *testing.T) {
	c := newKeyboardConnection(t)
	c.keyboard.compositorRepeats = true
	pressed := keyChange(input.KeyA, true, 0)

	c.pressKey(evdevA, wayland.KeyPressed, pressedAt)
	c.countRepeats(at(2000))
	c.pressKey(evdevA, wayland.KeyRepeated, at(2001))

	checkChanges(t, c, "a press and the compositor's repeat", pressed, pressed)
}

func TestAKeyIsReportedInTheWindowWithTheFocusAndNoneWithout(t *testing.T) {
	c := newKeyboardConnection(t)
	c.leaveKeyboard()
	c.pressKey(evdevA, wayland.KeyPressed, pressedAt)
	c.enterKeyboard(secondSurface)
	c.pressKey(evdevS, wayland.KeyPressed, at(1))
	c.pressKey(evdevUnassigned, wayland.KeyPressed, at(2))

	checkChanges(t, c, "a key without the focus, then one in the second window",
		input.Change{Kind: input.ChangeFocus, Window: firstWindow},
		input.Change{Kind: input.ChangeFocus, Window: secondWindow, Focused: true},
		input.Change{Kind: input.ChangeKey, Window: secondWindow, Key: input.KeyS, Pressed: true})
}

func TestTheModifiersInForceAreThoseTheKeymapResolves(t *testing.T) {
	const shift, lock, control, mod1, mod2, mod4, virtualSuper = 0x1, 0x2, 0x4, 0x8, 0x10, 0x40, 1 << 11
	c := newKeyboardConnection(t)

	c.setModifiers(shift|control, mod1, lock|mod2, 0)
	c.pressKey(evdevA, wayland.KeyPressed, pressedAt)
	c.setModifiers(virtualSuper, 0, 0, 0)
	c.pressKey(evdevA, wayland.KeyReleased, at(1))
	c.keyboard.keymap = nil
	c.setModifiers(mod4|shift, 0, mod2, 0)
	c.pressKey(evdevS, wayland.KeyPressed, at(2))

	checkChanges(t, c, "keys with modifiers in force",
		keyChange(input.KeyA, true, input.ModifierShift|input.ModifierControl|input.ModifierAlt|input.ModifierCapsLock|input.ModifierNumLock),
		keyChange(input.KeyA, false, input.ModifierSuper),
		keyChange(input.KeyS, true, input.ModifierShift|input.ModifierSuper|input.ModifierNumLock))
}

// sendKeymap reads text as the keymap the compositor sends, through a
// memfd, as libwayland hands its descriptor over.
func sendKeymap(t *testing.T, c *waylandConnection, text []byte) {
	t.Helper()
	fd, err := unix.MemfdCreate("keymap", unix.MFD_CLOEXEC)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := unix.Write(fd, append(slices.Clone(text), 0)); err != nil {
		t.Fatal(err)
	}
	c.readKeymap(wayland.KeymapFormatXKBV1, fd, uint32(len(text)+1))
	if _, err := unix.FcntlInt(uintptr(fd), unix.F_GETFD, 0); err == nil {
		t.Error("the keymap's descriptor is still open")
		unix.Close(fd)
	}
}

func TestTheLayoutChangesAsTheKeymapOrItsLayoutChangesTheLabels(t *testing.T) {
	c := &waylandConnection{}
	c.keyboard.collected = true
	layoutChanged := input.Change{Kind: input.ChangeLayout}
	if c.keyboard.label(input.KeyY) != 0 {
		t.Errorf("Y is labelled %q with no keymap, want none", c.keyboard.label(input.KeyY))
	}

	sendKeymap(t, c, readTestKeymap(t, "us"))
	checkChanges(t, c, "the first keymap", layoutChanged)
	if y, z, enter := c.keyboard.label(input.KeyY), c.keyboard.label(input.KeyZ), c.keyboard.label(input.KeyEnter); y != 'y' || z != 'z' || enter != 0 {
		t.Errorf("the US keymap labels Y, Z and Enter %q, %q and %q, want 'y', 'z' and none", y, z, enter)
	}

	sendKeymap(t, c, readTestKeymap(t, "us-ru-de"))
	checkChanges(t, c, "a keymap whose first layout labels as the one before")

	c.setModifiers(0, 0, 0, 2)
	checkChanges(t, c, "the switch to its German layout", layoutChanged)
	if y, z := c.keyboard.label(input.KeyY), c.keyboard.label(input.KeyZ); y != 'z' || z != 'y' {
		t.Errorf("German labels Y and Z %q and %q, want 'z' and 'y'", y, z)
	}

	c.setModifiers(0x1, 0, 0, 2)
	checkChanges(t, c, "a change of the modifiers alone")
}

func TestNothingIsKeptUntilTheInputSourceFirstCollects(t *testing.T) {
	c := newKeyboardConnection(t)
	c.keyboard.collected = false
	c.pressKey(evdevA, wayland.KeyPressed, pressedAt)
	c.countRepeats(at(1000))
	sendKeymap(t, c, readTestKeymap(t, "us-ru-de"))
	c.setModifiers(0, 0, 0, 1)

	if got := takeKeyboardChanges(c); len(got) != 0 {
		t.Errorf("before the input source first collected, the keyboard kept %v", got)
	}
	c.pressKey(evdevS, wayland.KeyPressed, at(1001))
	checkChanges(t, c, "a press after it", keyChange(input.KeyS, true, 0))
}

func TestClosingTheFocusedWindowStopsTheRepeatAndDropsItsChanges(t *testing.T) {
	c := newKeyboardConnection(t)
	c.pressKey(evdevA, wayland.KeyPressed, pressedAt)

	c.keyboard.forget(firstWindow)
	c.countRepeats(at(2000))
	c.pressKey(evdevS, wayland.KeyPressed, at(2001))

	checkChanges(t, c, "the focused window's close, and a key after it")
}
