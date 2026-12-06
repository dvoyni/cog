package ui

import (
	"math"
	"slices"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// editedTextFieldTeller is ui's private state of what it told input and the on-screen keyboard of
// the text fields edited.
type editedTextFieldTeller struct {
	// windows are those it told of one being edited in, and editedWindows tell's, kept for its
	// capacity.
	windows       []platform.Window
	editedWindows []platform.Window
	// pressableButtons is tell's, kept for its capacity.
	pressableButtons []input.Key
}

// tell tells editedTextFields in which windows a text field is edited, as interactions have it,
// with the buttons that stay pressable, which keys have bound, the keys that edit, and where the
// field edited lies with its caret's distance from the field's left edge, rounded, in place of
// what it told before. It shows keyboard in a window as editing starts there, beside the caret of
// the field edited, and hides it as editing ends there, so the edit moving from one field to
// another of the window leaves it shown. Of another window it says nothing, as one whose text
// fields others edit.
func (t *editedTextFieldTeller) tell[ID comparable](interactions *interactions[ID], keys *focusKeys, inputState *input.State, editedTextFields input.WriteEditedTextFields, keyboard platform.WriteOnScreenKeyboard) {
	state := &interactions.state
	t.editedWindows = state.AppendEditedWindows(t.editedWindows[:0])
	for _, window := range t.windows {
		editedTextFields.SetEdited(window, false)
		if !slices.Contains(t.editedWindows, window) {
			keyboard.Hide(window)
		}
	}
	t.pressableButtons = keys.appendButtonsOfTyping(t.pressableButtons[:0], inputState)
	for _, window := range t.editedWindows {
		id, _ := state.Editing(window)
		field, caret := interactions.drawing.findEditedField(window, id)
		editedTextFields.SetEdited(window, true)
		editedTextFields.SetPressableButtons(window, t.pressableButtons...)
		editedTextFields.SetEditingKeys(window, keysThatEdit...)
		editedTextFields.SetArea(window, field, int(math.Round(float64(caret.X-field.X))))
		if !slices.Contains(t.windows, window) {
			keyboard.Show(window, caret)
		}
	}
	told := t.windows
	t.windows = t.editedWindows
	t.editedWindows = told
}
