package input

import "github.com/dvoyni/cog/plugins/platform"

// editedTextFieldsWriter is the EditedTextFields resource's writing side, which
// ElevateEditedTextFields answers.
type editedTextFieldsWriter struct{ *editedTextFields }

// SetEdited sets whether a text field is being edited in window.
func (w editedTextFieldsWriter) SetEdited(window platform.Window, edited bool) {
	if window == (platform.Window{}) {
		panic("input: a text field edited or not in the zero Window, which names none")
	}
	w.set(window, edited)
}
