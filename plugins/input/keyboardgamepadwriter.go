package input

import "fmt"

// keyboardGamepadWriter is the KeyboardGamepad resource's writing side, which
// ElevateKeyboardGamepad answers.
type keyboardGamepadWriter struct{ *keyboardGamepad }

// MapButton maps key to button, in place of what key was mapped to.
func (w keyboardGamepadWriter) MapButton(key, button Key) {
	if button == KeyGamepadOK || button == KeyGamepadCancel {
		panic(fmt.Sprintf("input: mapping %v to %v, which follows the button that means it", key, button))
	}
	if !button.IsGamepadButton() {
		panic(fmt.Sprintf("input: mapping %v to %v, which is no gamepad button", key, button))
	}
	w.mapKey(key, keyboardGamepadTarget{button: button})
}

// MapStick maps key to direction, in place of what key was mapped to.
func (w keyboardGamepadWriter) MapStick(key Key, direction StickDirection) {
	if !direction.isValid() {
		panic(fmt.Sprintf("input: mapping %v to stick direction %d, which is none", key, direction))
	}
	w.mapKey(key, keyboardGamepadTarget{direction: direction})
}

// Unmap maps key to nothing.
func (w keyboardGamepadWriter) Unmap(key Key) { w.mapKey(key, keyboardGamepadTarget{}) }

// Clear maps every key to nothing.
func (w keyboardGamepadWriter) Clear() { w.targets = [keyCount]keyboardGamepadTarget{} }

// mapKey maps key, which panics unless it is the keyboard's or mouse's, to target.
func (w keyboardGamepadWriter) mapKey(key Key, target keyboardGamepadTarget) {
	if !key.isValid() || key.IsGamepadButton() {
		panic(fmt.Sprintf("input: mapping %v, which is no key of the keyboard or mouse", key))
	}
	w.targets[key] = target
}
