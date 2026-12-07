//go:build amd64 || arm64

package platformnative

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// sendCharacters sends handle WM_CHAR for each of units, UTF-16 units as
// Windows sends them, through the window procedure.
func sendCharacters(handle win32.Window, units ...uint16) {
	for _, unit := range units {
		win32.SendMessage(handle, win32.MessageCharacter, uintptr(unit), 1)
	}
}

// editTextField has a text field edited in window, or not, as input's
// ProcessInput tells the input source.
func editTextField(windows win32Windows, window platform.Window, edited bool) {
	platformtest.RunOnMainThread(func() { win32Input{plugin: windows.plugin}.SetEdited(window, edited) })
}

// textChange answers the change of char typed in window.
func textChange(window platform.Window, char rune) input.Change {
	return input.Change{Kind: input.ChangeText, Window: window, Char: char}
}

// TestASurrogateNotPairedIsDroppedAndTheNextCharacterKept sends a low
// surrogate alone, a high one before a character that is no low one, and a
// pair, while a field is edited: the pair alone is reported, with the
// characters after the stray surrogates, as SDL drops what does not decode.
func TestASurrogateNotPairedIsDroppedAndTheNextCharacterKept(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	editTextField(windows, opened[0], true)

	changes := pumpKeys(windows, func() {
		sendCharacters(handle, 0xDE00, 'a', 0xD83D, 'b', 'c', 0xD83D, 0xDE00)
	})

	if want := []input.Change{textChange(opened[0], 'a'), textChange(opened[0], 'c'), textChange(opened[0], '😀')}; !slices.Equal(changes, want) {
		t.Errorf("stray surrogates among characters reported %v, want %v", changes, want)
	}
}

// TestAControlCharacterTypesNoText sends Backspace's, Tab's, Enter's and
// Escape's characters, as TranslateMessage posts them, while a field is
// edited: none is text, the keys alone telling them.
func TestAControlCharacterTypesNoText(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	editTextField(windows, opened[0], true)

	changes := pumpKeys(windows, func() { sendCharacters(handle, '\b', '\t', '\r', 0x1B, 'x') })

	if want := []input.Change{textChange(opened[0], 'x')}; !slices.Equal(changes, want) {
		t.Errorf("control characters and x reported %v, want x alone", changes)
	}
}

// TestCharactersAreTextOnlyInAWindowWhileAFieldIsEditedThere sends
// characters to two windows, a field edited in the first alone, then after
// editing stops: only those sent to the first while it is edited are
// reported.
func TestCharactersAreTextOnlyInAWindowWhileAFieldIsEditedThere(t *testing.T) {
	windows, opened := openTestWindows(t, 2)
	edited, _ := WindowHandle(windows.plugin, opened[0])
	other, _ := WindowHandle(windows.plugin, opened[1])
	editTextField(windows, opened[0], true)

	whileEdited := pumpKeys(windows, func() {
		sendCharacters(other, 'o')
		sendCharacters(edited, 'e')
	})
	editTextField(windows, opened[0], false)
	afterwards := pumpKeys(windows, func() { sendCharacters(edited, 'a') })

	if want := []input.Change{textChange(opened[0], 'e')}; !slices.Equal(whileEdited, want) {
		t.Errorf("characters to both windows reported %v, want the edited window's alone", whileEdited)
	}
	if len(afterwards) != 0 {
		t.Errorf("a character after editing stopped reported %v, want nothing", afterwards)
	}
}

// TestAKeyTheInputMethodTakesIsNotReported sends A going down as Windows
// sends it while the input method takes it, VK_PROCESSKEY in place of its
// virtual key: no key is reported, as SDL reports none.
func TestAKeyTheInputMethodTakesIsNotReported(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	editTextField(windows, opened[0], true)
	none := keyboardOf()

	pressed := pumpKeys(windows, func() { sendKey(handle, win32.MessageKeyDown, win32.VirtualKeyProcessKey, 0x1E, &none) })

	if len(pressed) != 0 {
		t.Errorf("a key the input method took reported %v, want nothing", pressed)
	}
}

// TestAUnicodeCharacterIsTextAndItsQuestionIsAnsweredYes asks the window
// procedure whether a window takes UTF-32 characters, as another program
// asks with WM_UNICHAR, then sends one past the Basic Multilingual Plane: it
// answers 1, and the character is reported whole.
func TestAUnicodeCharacterIsTextAndItsQuestionIsAnsweredYes(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	editTextField(windows, opened[0], true)
	var answer uintptr

	changes := pumpKeys(windows, func() {
		answer = win32.SendMessage(handle, win32.MessageUnicodeCharacter, win32.UnicodeNoCharacter, 0)
		win32.SendMessage(handle, win32.MessageUnicodeCharacter, '😀', 0)
	})

	if answer != 1 {
		t.Errorf("asked whether it takes UTF-32, the window answered %d, want 1", answer)
	}
	if want := []input.Change{textChange(opened[0], '😀')}; !slices.Equal(changes, want) {
		t.Errorf("a UTF-32 character reported %v, want %v", changes, want)
	}
}

// TestADeadKeyComposesTheNextCharacterUntilEditingStartsOrStops posts, on
// German's layout, the circumflex's dead key and A going down, which the pump
// translates as Windows does, then the dead key, editing stopped and started
// again, and A: the first types â, and the second a alone, the dead key
// dropped as editing starts and stops, as SDL drops it.
func TestADeadKeyComposesTheNextCharacterUntilEditingStartsOrStops(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	source := win32Input{plugin: windows.plugin}
	var composed, dropped []input.Change
	var layoutErr error

	platformtest.RunOnMainThread(func() {
		before := win32.KeyboardLayout()
		loaded := win32.KeyboardLayouts()
		german, err := win32.LoadKeyboardLayout("00000407")
		if err == nil {
			err = win32.ActivateKeyboardLayout(german)
		}
		if layoutErr = err; err != nil {
			return
		}
		defer func() {
			_ = win32.ActivateKeyboardLayout(before)
			if !slices.Contains(loaded, german) {
				win32.UnloadKeyboardLayout(german)
			}
		}()
		none := keyboardOf()
		win32.SetKeyboard(&none)
		postKey := func(scancode uint32) {
			_ = win32.PostMessage(handle, win32.MessageKeyDown, uintptr(win32.VirtualKey(scancode, german)), 1|uintptr(scancode)<<16)
		}
		takeText := func() []input.Change {
			windows.Pump(nil)
			return slices.DeleteFunc(source.AppendChanges(nil), func(change input.Change) bool { return change.Kind != input.ChangeText })
		}
		source.SetEdited(opened[0], true)
		postKey(0x29)
		postKey(0x1E)
		composed = takeText()
		postKey(0x29)
		takeText()
		source.SetEdited(opened[0], false)
		source.SetEdited(opened[0], true)
		postKey(0x1E)
		dropped = takeText()
	})

	if layoutErr != nil {
		t.Skipf("Windows has no German layout to switch to: %v", layoutErr)
	}
	if want := []input.Change{textChange(opened[0], 'â')}; !slices.Equal(composed, want) {
		t.Errorf("the circumflex's dead key and A typed %v, want %v", composed, want)
	}
	if want := []input.Change{textChange(opened[0], 'a')}; !slices.Equal(dropped, want) {
		t.Errorf("A after the dead key and editing stopped and started typed %v, want %v", dropped, want)
	}
}
