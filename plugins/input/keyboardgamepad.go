package input

import (
	"iter"

	"github.com/dvoyni/cog/plugins/platform"
)

// keyboardGamepad is the resource KeyboardGamepad's value: the reads alone,
// which keyboardGamepadWriter adds the writes to.
type keyboardGamepad struct {
	// targets is what each key is mapped to, the zero one for nothing.
	targets [keyCount]keyboardGamepadTarget
}

// Buttons answers each key mapped to a button, in Key order, with the button.
func (g *keyboardGamepad) Buttons() iter.Seq2[Key, Key] {
	return func(yield func(Key, Key) bool) {
		for key := range keyCount {
			if button := g.targets[key].button; button != KeyUnknown && !yield(key, button) {
				return
			}
		}
	}
}

// StickDirections answers each key mapped to a stick direction, in Key order,
// with the direction.
func (g *keyboardGamepad) StickDirections() iter.Seq2[Key, StickDirection] {
	return func(yield func(Key, StickDirection) bool) {
		for key := range keyCount {
			if direction := g.targets[key].direction; direction.isValid() && !yield(key, direction) {
				return
			}
		}
	}
}

// targetIn answers what key, pressed in window, presses: what it is mapped to, or
// nothing while typing there, as editedTextFields says, holds it off.
func (g *keyboardGamepad) targetIn(window platform.Window, key Key, editedTextFields *editedTextFields) keyboardGamepadTarget {
	target := g.targets[key]
	if edited := editedTextFields.find(window); edited != nil && edited.holdsOff(key, target) {
		return keyboardGamepadTarget{}
	}
	return target
}
