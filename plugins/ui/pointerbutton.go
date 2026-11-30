package ui

import (
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/input"
)

// PointerButton is a button of the pointer, the left one where it is zero.
type PointerButton = engine.PointerButton

// The buttons, as libs/ui documents them.
const (
	ButtonNone   = engine.ButtonNone
	ButtonLeft   = engine.ButtonLeft
	ButtonRight  = engine.ButtonRight
	ButtonMiddle = engine.ButtonMiddle
	Button4      = engine.Button4
	Button5      = engine.Button5
)

// findPointerButton answers the button key is, ButtonNone for a key that is no mouse
// button.
func findPointerButton(key input.Key) PointerButton {
	switch key {
	case input.KeyMouseLeft:
		return ButtonLeft
	case input.KeyMouseRight:
		return ButtonRight
	case input.KeyMouseMiddle:
		return ButtonMiddle
	case input.KeyMouse4:
		return Button4
	case input.KeyMouse5:
		return Button5
	}
	return ButtonNone
}
