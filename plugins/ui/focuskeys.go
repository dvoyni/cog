package ui

import (
	"iter"
	"slices"

	"github.com/dvoyni/cog/plugins/input"
)

// focusKeys is the resource FocusKeys's value: the reads alone, which focusKeysWriter adds
// the writes to.
type focusKeys struct {
	// keys are those bound to each action, indexed by it.
	keys        [NavigationPageDown + 1][]input.Key
	moveStick   Stick
	scrollStick Stick
	gamepad     input.Gamepad
}

// newFocusKeys answers the bindings there are unless the game writes others.
func newFocusKeys() *focusKeys {
	return &focusKeys{
		keys: [NavigationPageDown + 1][]input.Key{
			NavigationUp:      {input.KeyGamepadDpadUp},
			NavigationDown:    {input.KeyGamepadDpadDown},
			NavigationLeft:    {input.KeyGamepadDpadLeft},
			NavigationRight:   {input.KeyGamepadDpadRight},
			NavigationPress:   {input.KeyGamepadOK},
			NavigationDismiss: {input.KeyGamepadCancel},
		},
		moveStick:   StickLeft,
		scrollStick: StickRight,
	}
}

// appendButtonsOfTyping appends to buttons the gamepad buttons that the keyboard gamepad, which
// state has, presses while a text field is edited, and answers it: those bound to what acts
// meanwhile, unless another gamepad is the one that drives the interface.
func (k *focusKeys) appendButtonsOfTyping(buttons []input.Key, state *input.State) []input.Key {
	if k.gamepad != (input.Gamepad{}) && state.GamepadType(k.gamepad) != input.GamepadTypeKeyboard {
		return buttons
	}
	for index, bound := range k.keys {
		if !NavigationAction(index).ActsWhileTyping() {
			continue
		}
		for _, key := range bound {
			if key.IsGamepadButton() {
				buttons = append(buttons, key)
			}
		}
	}
	return buttons
}

// Keys answers the keys bound to action, in their order.
func (k *focusKeys) Keys(action NavigationAction) iter.Seq[input.Key] {
	if int(action) >= len(k.keys) {
		return slices.Values[[]input.Key](nil)
	}
	return slices.Values(k.keys[action])
}

// MoveStick answers the stick that moves focus.
func (k *focusKeys) MoveStick() Stick { return k.moveStick }

// ScrollStick answers the stick that scrolls around focus.
func (k *focusKeys) ScrollStick() Stick { return k.scrollStick }

// Gamepad answers the one gamepad that drives the interface, zero for any.
func (k *focusKeys) Gamepad() input.Gamepad { return k.gamepad }
