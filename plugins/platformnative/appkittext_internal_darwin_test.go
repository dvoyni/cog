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
	codeN, codeI, codeK, codeX = 0x2D, 0x22, 0x28, 0x07
	codeReturn, codeUp, codeF2 = 0x24, 0x7E, 0x78
	codeF3                     = 0x63
)

// typeThroughAnInputMethod opens a hidden window with a text field edited in
// it, stands method in for the text input system there, which takes each key
// going down by its code and calls the window's text input client back, and
// posts the keys of codes to it, each going down and up, pumped through the window socket as platform does until
// F3's release posted after them is read, since AppKit may deliver posted
// events a few pumps late, as it did after this package's quit tests: it
// answers what the input source reports of them, and the window.
func typeThroughAnInputMethod(t *testing.T, method func(window appkit.Window, code uint16), codes ...uint16) ([]input.Change, platform.Window) {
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
		errs = append(errs, native.StandInInputMethod(func(code uint16) { method(native, code) }))
		defer native.StandInInputMethod(nil)
		windows.Pump(nil)
		source.AppendChanges(nil)
		for _, code := range codes {
			errs = append(errs,
				appkit.PostKey(native, appkit.EventKeyDown, code, 0, false, 0),
				appkit.PostKey(native, appkit.EventKeyUp, code, 0, false, 0))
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
// mark the composition's kana, Up picks another candidate, F2 it ignores,
// and Return commits what is marked; with nothing marked, X commits x and
// Return and F2 type nothing.
func romaji(native appkit.Window, code uint16) {
	switch code {
	case codeN:
		native.MarkText("n")
	case codeI:
		native.MarkText("に")
	case codeUp:
		native.MarkText("日本語")
	case codeReturn:
		if native.Composing() {
			native.CommitText("日本語")
		}
	case codeX:
		native.CommitText("x")
	}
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
	changes, window := typeThroughAnInputMethod(t, func(native appkit.Window, _ uint16) {
		native.MarkText("k")
		native.CommitText("ｋ")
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

// TestAKeyWithNoCompositionIsPressed types X, which the input method commits
// as it is, and Return and F2, which type nothing, with nothing marked
// before or after: each is pressed and released, X's press before its text.
func TestAKeyWithNoCompositionIsPressed(t *testing.T) {
	changes, window := typeThroughAnInputMethod(t, romaji, codeX, codeReturn, codeF2)

	want := []input.Change{
		keyChange(window, input.KeyX, true), textChange(window, 'x'), keyChange(window, input.KeyX, false),
		keyChange(window, input.KeyEnter, true), keyChange(window, input.KeyEnter, false),
		keyChange(window, input.KeyF2, true), keyChange(window, input.KeyF2, false),
	}
	if !slices.Equal(changes, want) {
		t.Errorf("keys with no composition reported %v, want %v", changes, want)
	}
}
