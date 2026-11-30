package ui

import "github.com/dvoyni/cog/libs/m"

// textField is what makes an element a text field: what it shows its text and its caret
// with, and how an Interface has it edited.
type textField[M, D, T any] struct {
	text fieldText[M, D, T]
	// caret is what Caret set to draw the caret, nil where it was not called, and
	// caretWidth its width, in units.
	caret      elementVisual[M, D, T]
	caretWidth float32
	// textSize is the size the text asked for, in units.
	textSize m.Vec2
	// edit is how SettleTextFields found the field edited, absent where it is not.
	edit m.Maybe[InspectedEdit]
}

// findCharacter answers where the character that offset is in or before starts in text, its
// length where offset is there or past it.
func (field *textField[M, D, T]) findCharacter(measurer M, text string, offset int) int {
	if offset >= len(text) {
		return len(text)
	}
	return field.text.findPreviousCharacter(measurer, text, field.text.findNextCharacter(measurer, text, offset))
}
