package ui

import (
	"fmt"
	"slices"

	"github.com/dvoyni/cog/plugins/input"
)

// focusKeysWriter is the FocusKeys resource's writing side, which ElevateFocusKeys
// answers.
type focusKeysWriter struct{ *focusKeys }

// SetKeys binds keys to action, in place of those bound to it.
func (w focusKeysWriter) SetKeys(action NavigationAction, keys ...input.Key) {
	if action < NavigationUp || int(action) >= len(w.keys) {
		panic(fmt.Sprintf("ui: keys were bound to navigation action %d, which is none", action))
	}
	for _, key := range keys {
		if key == input.KeyUnknown || key.IsMouseButton() {
			panic(fmt.Sprintf("ui: %v was bound to a navigation action, and is neither a key of the keyboard nor a gamepad button", key))
		}
	}
	w.keys[action] = w.keys[action][:0]
	for _, key := range keys {
		if !slices.Contains(w.keys[action], key) {
			w.keys[action] = append(w.keys[action], key)
		}
	}
}

// SetMoveStick has stick move focus.
func (w focusKeysWriter) SetMoveStick(stick Stick) {
	if !stick.isValid() {
		panic(fmt.Sprintf("ui: stick %d was to move focus, which is none", stick))
	}
	w.moveStick = stick
}

// SetScrollStick has stick scroll around focus.
func (w focusKeysWriter) SetScrollStick(stick Stick) {
	if !stick.isValid() {
		panic(fmt.Sprintf("ui: stick %d was to scroll, which is none", stick))
	}
	w.scrollStick = stick
}

// SetGamepad has gamepad alone drive the interface, or any for the zero one.
func (w focusKeysWriter) SetGamepad(gamepad input.Gamepad) { w.gamepad = gamepad }
