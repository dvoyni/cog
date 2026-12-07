//go:build amd64 || arm64

package platformnative

import (
	"errors"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// The key codes the tests below type.
const (
	codeN, codeI, codeK, codeX, codeE, code2 = 0x2D, 0x22, 0x28, 0x07, 0x0E, 0x13
	codeReturn, codeUp, codeLeft, codeF2     = 0x24, 0x7E, 0x7B, 0x78
	codeEscape, codeBackspace, codeF3        = 0x35, 0x33, 0x63
)

// typedChars are the characters AppKit gives the keys the tests below type,
// on a US layout, which the text input system types or binds to a command.
var typedChars = map[uint16]rune{
	codeN: 'n', codeI: 'i', codeK: 'k', codeX: 'x', codeE: 'e', code2: '2',
	codeReturn: '\r', codeUp: 0xF700, codeLeft: 0xF702, codeF2: 0xF705,
	codeEscape: 0x1B, codeBackspace: 0x7F,
}

// typeThroughAnInputMethod opens a hidden window with a text field edited in
// it, stands method in there before the text input system, which takes each
// key going down by its code, calling the window's text input client back or
// nothing, or leaves it to the text input system, and posts the keys of
// codes to it, each going down and up, pumped through the window socket as
// platform does until F3's release posted after them is read, since AppKit
// may deliver posted events a few pumps late, as it did after this package's
// quit tests: it answers what the input source reports of them, and the
// window.
func typeThroughAnInputMethod(t *testing.T, method func(window appkit.Window, code uint16) (took bool), codes ...uint16) ([]input.Change, platform.Window) {
	t.Helper()
	if err := appkit.Load(); err != nil {
		t.Fatal(err)
	}
	p := NewPlugin()
	windows := appKitWindows{unbuiltWindows: newUnbuiltWindows("macOS"), plugin: p}
	source := appKitInput{plugin: p}
	var changes []input.Change
	var window platform.Window
	var errs []error
	platformtest.RunOnMainThread(func() {
		if err := startSystem(p); err != nil {
			errs = append(errs, err)
			return
		}
		defer stopSystem(p)
		if err := windows.Open(platform.Window{}, platform.WindowEntry{Title: "platformnative text", Size: platform.Size{Width: 160, Height: 120}, Hidden: true}); err != nil {
			errs = append(errs, err)
			return
		}
		window = p.native.windows[0].window
		native := p.native.windows[0].native
		source.SetEdited(window, true)
		errs = append(errs, native.StandInInputMethod(func(code uint16) bool { return method(native, code) }))
		defer native.StandInInputMethod(nil)
		windows.Pump(nil)
		source.AppendChanges(nil)
		for _, code := range codes {
			errs = append(errs,
				appkit.PostKey(native, appkit.EventKeyDown, code, 0, false, typedChars[code]),
				appkit.PostKey(native, appkit.EventKeyUp, code, 0, false, typedChars[code]))
		}
		errs = append(errs, appkit.PostKey(native, appkit.EventKeyUp, codeF3, 0, false, 0))
		last := keyChange(window, input.KeyF3, false)
		for deadline := time.Now().Add(5 * time.Second); time.Now().Before(deadline); time.Sleep(10 * time.Millisecond) {
			windows.Pump(nil)
			if changes = source.AppendChanges(changes); len(changes) > 0 && changes[len(changes)-1] == last {
				changes = changes[:len(changes)-1]
				return
			}
		}
		errs = append(errs, errors.New("the keys posted were not all read within 5s"))
	})
	for _, err := range errs {
		if err != nil {
			t.Fatal(err)
		}
	}
	return changes, window
}

// keyChange answers the change of key pressed or released in window.
func keyChange(window platform.Window, key input.Key, pressed bool) input.Change {
	return input.Change{Kind: input.ChangeKey, Window: window, Key: key, Pressed: pressed}
}

// textChange answers the change of char typed in window.
func textChange(window platform.Window, char rune) input.Change {
	return input.Change{Kind: input.ChangeText, Window: window, Char: char}
}

// romaji stands in a Romaji input method, as Japanese's types: N and I
// mark the composition's kana, and while it marks text Up picks another
// candidate, Return commits it and F2 goes to the text input system, which
// binds it to no command; with nothing marked, X commits x, and the other
// keys go to the text input system.
func romaji(native appkit.Window, code uint16) (took bool) {
	composing := native.Composing()
	switch {
	case code == codeN:
		native.MarkText("n")
	case code == codeI:
		native.MarkText("に")
	case code == codeUp && composing:
		native.MarkText("日本語")
	case code == codeReturn && composing:
		native.CommitText("日本語")
	case code == codeX:
		native.CommitText("x")
	default:
		return false
	}
	return true
}

// pressAndHold stands in press-and-hold's menu of accents, open on E held:
// E commits e as it is, 2 picks é, which replaces the e, and Escape and Left
// it takes calling nothing, as the menu closes or moves its choice.
func pressAndHold(native appkit.Window, code uint16) (took bool) {
	switch code {
	case codeE:
		native.CommitText("e")
	case code2:
		native.ReplaceText("é", 0, 1)
	case codeEscape, codeLeft:
	default:
		return false
	}
	return true
}

// TestAKeyBeginningACompositionIsNoPress types N, which the input method
// marks as the composition's first letter: it is not pressed, as SDL does
// not press it, its release alone reported, which input drops, holding no
// such key, as it drops the release of a key Windows' input method takes.
func TestAKeyBeginningACompositionIsNoPress(t *testing.T) {
	changes, window := typeThroughAnInputMethod(t, romaji, codeN)

	if want := []input.Change{keyChange(window, input.KeyN, false)}; !slices.Equal(changes, want) {
		t.Errorf("N beginning a composition reported %v, want its release alone", changes)
	}
}

// TestAKeyMarkingAndCommittingAtOnceIsNoPress types K, which an input method
// marks and commits while it types it: it is not pressed, as SDL does not
// press it, the text it commits reported before its release.
func TestAKeyMarkingAndCommittingAtOnceIsNoPress(t *testing.T) {
	changes, window := typeThroughAnInputMethod(t, func(native appkit.Window, _ uint16) bool {
		native.MarkText("k")
		native.CommitText("ｋ")
		return true
	}, codeK)

	if want := []input.Change{textChange(window, 'ｋ'), keyChange(window, input.KeyK, false)}; !slices.Equal(changes, want) {
		t.Errorf("K marked and committed at once reported %v, want %v", changes, want)
	}
}

// TestKeysDuringACompositionAreNoPresses types N, then I, Up and F2 while
// the input method marks text: I and Up, which it marks text for, and F2,
// which it ignores, are no presses, their releases alone reported.
func TestKeysDuringACompositionAreNoPresses(t *testing.T) {
	changes, window := typeThroughAnInputMethod(t, romaji, codeN, codeI, codeUp, codeF2)

	want := []input.Change{
		keyChange(window, input.KeyN, false), keyChange(window, input.KeyI, false),
		keyChange(window, input.KeyUp, false), keyChange(window, input.KeyF2, false),
	}
	if !slices.Equal(changes, want) {
		t.Errorf("keys during a composition reported %v, want their releases alone", changes)
	}
}

// TestTheReturnCommittingACompositionReportsTheTextAlone types N, Up and
// Return, which commits the composition, 日本語: the text is reported a
// character at a time, and Return is no press, which a text field would take
// for its submit before the text.
func TestTheReturnCommittingACompositionReportsTheTextAlone(t *testing.T) {
	changes, window := typeThroughAnInputMethod(t, romaji, codeN, codeUp, codeReturn)

	want := []input.Change{
		keyChange(window, input.KeyN, false), keyChange(window, input.KeyUp, false),
		textChange(window, '日'), textChange(window, '本'), textChange(window, '語'),
		keyChange(window, input.KeyEnter, false),
	}
	if !slices.Equal(changes, want) {
		t.Errorf("Return committing 日本語 reported %v, want %v", changes, want)
	}
}

// TestAKeyTheTextInputSystemTypesOrBindsIsPressed types X, which the input
// method commits as it is, then Return, F2, Escape, Left and Backspace,
// which it leaves to the text input system, which binds each to a command,
// noop: for F2, with nothing marked before or after: each is pressed and
// released, X's press before its text.
func TestAKeyTheTextInputSystemTypesOrBindsIsPressed(t *testing.T) {
	codes := []uint16{codeX, codeReturn, codeF2, codeEscape, codeLeft, codeBackspace}
	changes, window := typeThroughAnInputMethod(t, romaji, codes...)

	want := []input.Change{keyChange(window, input.KeyX, true), textChange(window, 'x'), keyChange(window, input.KeyX, false)}
	for _, key := range []input.Key{input.KeyEnter, input.KeyF2, input.KeyEscape, input.KeyLeft, input.KeyBackspace} {
		want = append(want, keyChange(window, key, true), keyChange(window, key, false))
	}
	if !slices.Equal(changes, want) {
		t.Errorf("keys the text input system typed or bound reported %v, want %v", changes, want)
	}
}

// TestAKeyAnInputMethodConsumesCallingNothingIsNoPress types E, which
// press-and-hold's menu commits as it is, then Left and Escape, which the
// menu takes calling none of the client's methods, as it moves its choice
// and closes: neither is pressed, their releases alone reported, so that a
// field does not take Escape for its cancel. SDL presses them.
func TestAKeyAnInputMethodConsumesCallingNothingIsNoPress(t *testing.T) {
	changes, window := typeThroughAnInputMethod(t, pressAndHold, codeE, codeLeft, codeEscape)

	want := []input.Change{
		keyChange(window, input.KeyE, true), textChange(window, 'e'), keyChange(window, input.KeyE, false),
		keyChange(window, input.KeyLeft, false), keyChange(window, input.KeyEscape, false),
	}
	if !slices.Equal(changes, want) {
		t.Errorf("keys the menu consumed reported %v, want %v", changes, want)
	}
}

// TestAKeyReplacingCommittedTextIsNoPress types E, then 2, with which
// press-and-hold's menu picks é in place of the e: 2 is not pressed, as
// Return picking the accent is not, which a field would take for its submit
// before the accent; the e taken back is a Backspace pressed and released,
// before é. SDL presses 2.
func TestAKeyReplacingCommittedTextIsNoPress(t *testing.T) {
	changes, window := typeThroughAnInputMethod(t, pressAndHold, codeE, code2)

	want := []input.Change{
		keyChange(window, input.KeyE, true), textChange(window, 'e'), keyChange(window, input.KeyE, false),
		keyChange(window, input.KeyBackspace, true), keyChange(window, input.KeyBackspace, false),
		textChange(window, 'é'), keyChange(window, input.Key2, false),
	}
	if !slices.Equal(changes, want) {
		t.Errorf("2 picking é reported %v, want %v", changes, want)
	}
}
