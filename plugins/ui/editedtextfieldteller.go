package ui

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// editedTextFieldTeller is ui's private state of what it told input of the text fields edited.
type editedTextFieldTeller struct {
	// windows are those it told of one being edited in.
	windows []platform.Window
}

// tell tells editedTextFields in which windows a text field is edited, as state has it, in place of
// those it told before. Of another window it says nothing, as one whose text fields others edit.
func (t *editedTextFieldTeller) tell[ID comparable](state *interfaceState[ID], editedTextFields input.WriteEditedTextFields) {
	for _, window := range t.windows {
		editedTextFields.SetEdited(window, false)
	}
	t.windows = state.AppendEditedWindows(t.windows[:0])
	for _, window := range t.windows {
		editedTextFields.SetEdited(window, true)
	}
}
