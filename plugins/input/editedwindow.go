package input

import "github.com/dvoyni/cog/plugins/platform"

// editedWindow is a window in which a text field is being edited.
type editedWindow struct {
	window platform.Window
	// pressableButtons are the keyboard gamepad's buttons that keys press all the
	// same, and editingKeys the keys that press none, beside those that print.
	pressableButtons keySet
	editingKeys      keySet
}

// holdsOff answers whether typing in the window holds key off target, which it is
// mapped to on the keyboard gamepad.
func (w *editedWindow) holdsOff(key Key, target keyboardGamepadTarget) bool {
	if !key.isKeyboardKey() {
		return false
	}
	isPressable := w.pressableButtons.has(target.button) || w.pressableButtons.has(GamepadTypeKeyboard.keyMeantBy(target.button))
	return !isPressable || key.PrintsCharacter() || w.editingKeys.has(key)
}
