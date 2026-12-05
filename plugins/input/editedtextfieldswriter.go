package input

import (
	"fmt"
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
)

// editedTextFieldsWriter is the EditedTextFields resource's writing side, which
// ElevateEditedTextFields answers.
type editedTextFieldsWriter struct{ *editedTextFields }

// SetEdited sets whether a text field is being edited in window.
func (w editedTextFieldsWriter) SetEdited(window platform.Window, edited bool) {
	if window == (platform.Window{}) {
		panic("input: a text field edited or not in the zero Window, which names none")
	}
	switch {
	case !edited:
		w.windows = slices.DeleteFunc(w.windows, func(edited editedWindow) bool { return edited.window == window })
	case !w.IsEdited(window):
		w.windows = append(w.windows, editedWindow{window: window})
	}
}

// SetPressableButtons sets the buttons keys press while a text field of window is
// edited.
func (w editedTextFieldsWriter) SetPressableButtons(window platform.Window, buttons ...Key) {
	edited := w.requireEdited(window, "what keys do while typing")
	edited.pressableButtons = keySet{}
	for _, button := range buttons {
		if !button.IsGamepadButton() {
			panic(fmt.Sprintf("input: %v pressable while typing, which is no gamepad button", button))
		}
		edited.pressableButtons.add(button)
	}
}

// SetEditingKeys sets the keys that edit in window's text field.
func (w editedTextFieldsWriter) SetEditingKeys(window platform.Window, keys ...Key) {
	edited := w.requireEdited(window, "what keys do while typing")
	edited.editingKeys = keySet{}
	for _, key := range keys {
		if !key.isKeyboardKey() {
			panic(fmt.Sprintf("input: %v editing text, which is no key of the keyboard", key))
		}
		edited.editingKeys.add(key)
	}
}

// SetArea sets where window's edited text field lies, and its cursor.
func (w editedTextFieldsWriter) SetArea(window platform.Window, area platform.Rect, cursor int) {
	w.requireEdited(window, "where the text field edited lies").area = editedArea{rect: area, cursor: cursor}
}

// requireEdited answers window's, which panics where no text field is edited in
// it, saying what was set there.
func (w editedTextFieldsWriter) requireEdited(window platform.Window, set string) *editedWindow {
	edited := w.find(window)
	if edited == nil {
		panic("input: " + set + " in a window where no text field is edited")
	}
	return edited
}
