package ui

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// editedTextFieldTeller is ui's private state of what it told input of the text fields edited.
type editedTextFieldTeller struct {
	// windows are those it told of one being edited in.
	windows []platform.Window
	// pressableButtons is tell's, kept for its capacity.
	pressableButtons []input.Key
}

// tell tells editedTextFields in which windows a text field is edited, as state has it, with the
// buttons that stay pressable, which keys have bound, and the keys that edit, in place of what it
// told before. Of another window it says nothing, as one whose text fields others edit.
func (t *editedTextFieldTeller) tell[ID comparable](state *interfaceState[ID], keys *focusKeys, inputState *input.State, editedTextFields input.WriteEditedTextFields) {
	for _, window := range t.windows {
		editedTextFields.SetEdited(window, false)
	}
	t.windows = state.AppendEditedWindows(t.windows[:0])
	t.pressableButtons = keys.appendButtonsOfTyping(t.pressableButtons[:0], inputState)
	for _, window := range t.windows {
		editedTextFields.SetEdited(window, true)
		editedTextFields.SetPressableButtons(window, t.pressableButtons...)
		editedTextFields.SetEditingKeys(window, keysThatEdit...)
	}
}
