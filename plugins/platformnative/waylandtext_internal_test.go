//go:build linux && (amd64 || arm64)

package platformnative

import (
	"os"
	"path/filepath"
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/dbus"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// The evdev codes of the keys the text tests press besides evdevA and
// evdevS.
const (
	evdevD     = 32
	evdevEnter = 28
)

// The modifiers' bits the text tests set in wl_keyboard.modifiers, as the
// US keymap numbers them.
const (
	modifierShift   = 0x1
	modifierControl = 0x4
)

// startTextWithoutIBus has the text started in the test find no IME, as
// where there is no session bus, no IBUS_ADDRESS and no address file, and
// read a Compose file in which a then s compose ß.
func startTextWithoutIBus(t *testing.T) {
	t.Helper()
	t.Setenv("DBUS_SESSION_BUS_ADDRESS", "")
	t.Setenv("IBUS_ADDRESS", "")
	t.Setenv("XDG_CONFIG_HOME", t.TempDir())
	compose := filepath.Join(t.TempDir(), "Compose")
	if err := os.WriteFile(compose, []byte("<a> <s> : \"ß\"\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	t.Setenv("XCOMPOSEFILE", compose)
}

// newTextConnection answers the connection of newKeyboardConnection, with a
// text field edited in the first window, the one with the keyboard's focus,
// and IBus started where none answers, over the Compose file of
// startTextWithoutIBus.
func newTextConnection(t *testing.T) *waylandConnection {
	t.Helper()
	startTextWithoutIBus(t)
	c := newKeyboardConnection(t)
	c.startText(0)
	t.Cleanup(c.stopText)
	c.setEdited(firstWindow, true)
	return c
}

// textChange answers the change of char typed in the first window.
func textChange(char rune) input.Change {
	return input.Change{Kind: input.ChangeText, Window: firstWindow, Char: char}
}

func TestAKeyPressedWhereAFieldIsEditedTypesItsCharacterAfterIt(t *testing.T) {
	c := newTextConnection(t)

	c.setModifiers(modifierShift, 0, 0, 0)
	c.pressKey(evdevS, wayland.KeyPressed, pressedAt)
	c.pressKey(evdevS, wayland.KeyReleased, at(1))
	c.setModifiers(0, 0, 0, 0)
	c.pressKey(evdevEnter, wayland.KeyPressed, at(2))
	c.setModifiers(modifierControl, 0, 0, 0)
	c.pressKey(evdevD, wayland.KeyPressed, at(3))
	c.setModifiers(0, 0, 0, 0)
	c.setEdited(firstWindow, false)
	c.pressKey(evdevD, wayland.KeyPressed, at(4))

	checkChanges(t, c, "Shift and S, Enter, Control and D, and D once editing stopped",
		keyChange(input.KeyS, true, input.ModifierShift), textChange('S'),
		keyChange(input.KeyS, false, input.ModifierShift),
		keyChange(input.KeyEnter, true, 0),
		keyChange(input.KeyD, true, input.ModifierControl),
		keyChange(input.KeyD, true, 0))
}

func TestTheKeysComposeThroughTheComposeFile(t *testing.T) {
	c := newTextConnection(t)

	c.pressKey(evdevA, wayland.KeyPressed, pressedAt)
	c.pressKey(evdevA, wayland.KeyReleased, at(1))
	c.pressKey(evdevS, wayland.KeyPressed, at(2))
	c.pressKey(evdevA, wayland.KeyPressed, at(3))
	c.pressKey(evdevD, wayland.KeyPressed, at(4))
	c.pressKey(evdevS, wayland.KeyPressed, at(5))

	checkChanges(t, c, "A then S, A then D, and S",
		keyChange(input.KeyA, true, 0), keyChange(input.KeyA, false, 0),
		keyChange(input.KeyS, true, 0), textChange('ß'),
		keyChange(input.KeyA, true, 0), keyChange(input.KeyD, true, 0),
		keyChange(input.KeyS, true, 0), textChange('s'))
}

func TestARepeatTypesItsCharacterAsAPressDoes(t *testing.T) {
	c := newTextConnection(t)

	c.pressKey(evdevS, wayland.KeyPressed, pressedAt)
	c.countRepeats(at(400))

	checkChanges(t, c, "S held past the delay",
		keyChange(input.KeyS, true, 0), textChange('s'),
		keyChange(input.KeyS, true, 0), textChange('s'))
}

// dispatchTextInput feeds the dispatcher the text input's event opcode with
// arguments, as libwayland calls it, and c decodes it.
func dispatchTextInput(c *waylandConnection, opcode uint32, arguments ...uint64) {
	dispatchTextInputEvent(c, opcode, arguments...)
	c.decode()
}

// commitTextInput feeds c the text input's commit_string of cString, text
// ending in its null, and its done, as the compositor sends an input
// method's commit.
func commitTextInput(c *waylandConnection, cString string) {
	dispatchTextInput(c, wayland.TextInputCommitString, uint64(uintptr(unsafe.Pointer(unsafe.StringData(cString)))))
	dispatchTextInput(c, wayland.TextInputDone, 1)
}

func TestTextTheInputMethodCommitsOverTheTextInputIsTypedAtDoneInTheWindowItEntered(t *testing.T) {
	c := newTextConnection(t)
	preedit := "x\x00"

	commitTextInput(c, "a\x00")
	dispatchTextInput(c, wayland.TextInputEnter, uint64(firstSurface))
	dispatchTextInput(c, wayland.TextInputPreeditString, uint64(uintptr(unsafe.Pointer(unsafe.StringData(preedit)))), 0, 1)
	checkChanges(t, c, "a commit before the text input entered a window, and a preedit")
	commitTextInput(c, "日本\x00")
	checkChanges(t, c, "a commit in the window edited", textChange('日'), textChange('本'))

	dispatchTextInput(c, wayland.TextInputLeave, uint64(firstSurface))
	commitTextInput(c, "b\x00")
	dispatchTextInput(c, wayland.TextInputEnter, uint64(secondSurface))
	commitTextInput(c, "c\x00")
	checkChanges(t, c, "a commit after the text input left the window edited, and one in a window not edited")
}

func TestIBusReportsTheKeysItLetsThroughWithTheirTextAndWhatItForwardsAndCommits(t *testing.T) {
	c := newTextConnection(t)
	handler := linuxInputMethod{text: &c.text.linuxText, system: c}
	c.text.held[1] = linuxHeldKey{tag: 1, change: keyChange(input.KeyA, true, 0), keysym: 'a'}
	c.text.held[2] = linuxHeldKey{tag: 2, change: input.Change{Kind: input.ChangeKey, Window: secondWindow, Key: input.KeyS, Pressed: true}, keysym: 's'}
	c.windows = c.windows[:1]

	handler.Key(1)
	handler.Key(1 + linuxHeldKeyCount)
	handler.Key(2)
	handler.ForwardKey('d', evdevD, 0)
	handler.ForwardKey('d', evdevD, dbus.ReleaseMask)
	handler.CommitText([]byte("日"))

	checkChanges(t, c, "a key let through, one held so long its place was given another, one of a window closed since, D forwarded and a commit",
		keyChange(input.KeyA, true, 0), textChange('a'),
		keyChange(input.KeyD, true, 0), textChange('d'),
		keyChange(input.KeyD, false, 0),
		textChange('日'))
}

func TestTheAreaGivenTheInputMethodRunsFromTheCursorToTheFieldsRightEdgeInWholePoints(t *testing.T) {
	c := newTextConnection(t)
	c.setEditedArea(firstWindow, platform.Rect{X: 40.5, Y: 60.25, Width: 120, Height: 24}, 30)
	c.setEditedArea(secondWindow, platform.Rect{X: 1, Y: 1, Width: 1, Height: 1}, 0)

	edited := c.text.edited
	if len(edited) != 1 || edited[0].x != 70 || edited[0].y != 60 || edited[0].width != 91 || edited[0].height != 25 || edited[0].cursor != 30 {
		t.Errorf("the field edited and one in a window not edited gave %+v, want the first at 70, 60, 91 by 25, its cursor at 30", edited)
	}
}

// TestAWaylandTextInputIsEnabledPlacedAndDisabledWithoutAProtocolError has
// the compositor's text input enter a window shown, where no IME answers on
// the bus, while a field is edited there, places the field and stops
// editing: the compositor takes every request. It skips where the
// compositor offers no text-input-v3 or no seat.
func TestAWaylandTextInputIsEnabledPlacedAndDisabledWithoutAProtocolError(t *testing.T) {
	t.Setenv("DBUS_SESSION_BUS_ADDRESS", "")
	t.Setenv("IBUS_ADDRESS", "")
	t.Setenv("XDG_CONFIG_HOME", t.TempDir())
	var c waylandConnection
	connectForTest(t, &c)
	if c.text.proxy == 0 {
		t.Skip("the compositor offers no zwp_text_input_manager_v3, or no seat")
	}
	c.startText(0)
	if err := c.openWindow(firstWindow, platform.WindowEntry{Title: "platformnative text", Size: platform.Size{Width: 320, Height: 240}}); err != nil {
		t.Fatal(err)
	}
	c.enterKeyboard(c.windows[0].surface)
	c.setEdited(firstWindow, true)
	dispatchTextInput(&c, wayland.TextInputEnter, uint64(c.windows[0].surface))
	if !c.text.enabled {
		t.Fatal("the text input is not enabled in the window edited it entered, with no IME on the bus")
	}
	c.setEditedArea(firstWindow, platform.Rect{X: 10, Y: 20, Width: 200, Height: 24}, 5)
	roundtripForTest(t, &c)

	c.setEdited(firstWindow, false)
	roundtripForTest(t, &c)
	if c.text.enabled {
		t.Error("the text input is still enabled after editing stopped")
	}
}
