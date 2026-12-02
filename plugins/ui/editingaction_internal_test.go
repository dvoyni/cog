package ui

import (
	"slices"
	"testing"

	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/input"
)

// Escape ends the editing, and edits nothing, and the modifier keys are held with those that edit.
func TestTheKeysThatEditAreTheSameOnEverySystem(t *testing.T) {
	want := []input.Key{
		input.KeyBackspace, input.KeyEnter, input.KeyDelete, input.KeyHome, input.KeyEnd,
		input.KeyPageUp, input.KeyPageDown, input.KeyLeft, input.KeyRight, input.KeyUp, input.KeyDown,
		input.KeyLeftShift, input.KeyRightShift, input.KeyLeftControl, input.KeyRightControl,
		input.KeyLeftAlt, input.KeyRightAlt, input.KeyLeftSuper, input.KeyRightSuper, input.KeyNumpadEnter,
	}
	if !slices.Equal(keysThatEdit, want) {
		t.Errorf("the keys that edit are %v, want %v", keysThatEdit, want)
	}
}

func TestAKeyDoesInAFieldWhatItsSystemHasItDo(t *testing.T) {
	const (
		control = input.ModifierControl
		alt     = input.ModifierAlt
		super   = input.ModifierSuper
		none    = engine.EditingActionNone
		nothing = engine.EditingActionShortcut
	)
	for _, test := range []struct {
		key       input.Key
		modifiers input.Modifiers
		other     engine.EditingAction
		macOS     engine.EditingAction
	}{
		{input.KeyLeft, 0, engine.EditingActionMoveLeft, engine.EditingActionMoveLeft},
		{input.KeyRight, 0, engine.EditingActionMoveRight, engine.EditingActionMoveRight},
		{input.KeyHome, 0, engine.EditingActionMoveToLineStart, engine.EditingActionMoveToLineStart},
		{input.KeyEnd, 0, engine.EditingActionMoveToLineEnd, engine.EditingActionMoveToLineEnd},
		{input.KeyBackspace, 0, engine.EditingActionDeleteBackward, engine.EditingActionDeleteBackward},
		{input.KeyDelete, 0, engine.EditingActionDeleteForward, engine.EditingActionDeleteForward},
		{input.KeyEscape, 0, engine.EditingActionCancel, engine.EditingActionCancel},
		{input.KeyEnter, 0, engine.EditingActionEnter, engine.EditingActionEnter},
		{input.KeyNumpadEnter, control, engine.EditingActionEnter, engine.EditingActionEnter},
		{input.KeyUp, 0, engine.EditingActionMoveUp, engine.EditingActionMoveUp},
		{input.KeyDown, 0, engine.EditingActionMoveDown, engine.EditingActionMoveDown},
		{input.KeyPageUp, 0, engine.EditingActionMovePageUp, engine.EditingActionMovePageUp},
		{input.KeyPageDown, 0, engine.EditingActionMovePageDown, engine.EditingActionMovePageDown},
		{input.KeyA, 0, none, none},
		{input.KeySpace, 0, none, none},

		{input.KeyLeft, control, engine.EditingActionMoveWordLeft, nothing},
		{input.KeyRight, control, engine.EditingActionMoveWordRight, nothing},
		{input.KeyHome, control, engine.EditingActionMoveToTextStart, nothing},
		{input.KeyEnd, control, engine.EditingActionMoveToTextEnd, nothing},
		{input.KeyBackspace, control, engine.EditingActionDeleteWordBackward, nothing},
		{input.KeyDelete, control, engine.EditingActionDeleteWordForward, nothing},
		{input.KeyPageDown, control, nothing, nothing},
		{input.KeyA, control, engine.EditingActionSelectAll, nothing},
		{input.KeyC, control, nothing, nothing},

		{input.KeyLeft, alt, none, engine.EditingActionMoveWordLeft},
		{input.KeyRight, alt, none, engine.EditingActionMoveWordRight},
		{input.KeyBackspace, alt, none, engine.EditingActionDeleteWordBackward},
		{input.KeyDelete, alt, none, engine.EditingActionDeleteWordForward},
		{input.KeyA, alt, none, none},

		{input.KeyLeft, super, nothing, engine.EditingActionMoveLineLeft},
		{input.KeyRight, super, nothing, engine.EditingActionMoveLineRight},
		{input.KeyUp, super, nothing, engine.EditingActionMoveToTextStart},
		{input.KeyDown, super, nothing, engine.EditingActionMoveToTextEnd},
		{input.KeyBackspace, super, nothing, engine.EditingActionDeleteToLineStart},
		{input.KeyA, super, nothing, engine.EditingActionSelectAll},
		{input.KeyC, super, nothing, nothing},

		// What a layout types with AltGr may be told so.
		{input.KeyA, control | alt, none, none},
		{input.KeyLeft, control | alt, none, none},
		{input.KeyA, control | super, nothing, nothing},
	} {
		for operatingSystem, want := range map[string]engine.EditingAction{
			operatingSystemWindows: test.other, "linux": test.other, operatingSystemMacOS: test.macOS,
		} {
			// Shift selects, and locks change nothing.
			for _, more := range [...]input.Modifiers{0, input.ModifierShift, input.ModifierCapsLock | input.ModifierNumLock} {
				event := input.KeyEvent{Key: test.key, Pressed: true, Modifiers: test.modifiers | more}
				want := want
				if want == engine.EditingActionSelectAll && more == input.ModifierShift {
					want = nothing
				}
				if got := findEditingAction(event, operatingSystem); got != want {
					t.Errorf("on %s %v with modifiers %b does %d, want %d", operatingSystem, test.key, event.Modifiers, got, want)
				}
			}
		}
	}
}

func TestSelectAllIsByTheKeysLabelOrWhereThatIsNoLatinLetterByItsUSPosition(t *testing.T) {
	for name, test := range map[string]struct {
		key   input.Key
		label rune
		want  engine.EditingAction
	}{
		"a US layout":                {input.KeyA, 'a', engine.EditingActionSelectAll},
		"a label of a capital":       {input.KeyA, 'A', engine.EditingActionSelectAll},
		"no label":                   {input.KeyA, 0, engine.EditingActionSelectAll},
		"a Cyrillic letter":          {input.KeyA, 'ф', engine.EditingActionSelectAll},
		"another's position":         {input.KeyQ, 'a', engine.EditingActionSelectAll},
		"another letter":             {input.KeyA, 'q', engine.EditingActionShortcut},
		"a Latin letter with accent": {input.KeyA, 'é', engine.EditingActionShortcut},
		"a Cyrillic letter there":    {input.KeyQ, 'й', engine.EditingActionShortcut},
	} {
		event := input.KeyEvent{Key: test.key, Label: test.label, Pressed: true, Modifiers: input.ModifierControl}
		if got := findEditingAction(event, operatingSystemWindows); got != test.want {
			t.Errorf("%s: the key does %d, want %d", name, got, test.want)
		}
	}
}
