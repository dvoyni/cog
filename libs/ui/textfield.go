package ui

import "github.com/dvoyni/cog/libs/m"

// textField is what makes an element a text field: what it shows its text, its selection and its
// caret with, and how an Interface has it edited.
type textField[M, D, T any] struct {
	text fieldText[M, D, T]
	// caret and selection are what Caret and Selection set to draw those with, nil where they were
	// not called, and caretWidth what CaretWidth set, in units.
	caret      elementVisual[M, D, T]
	selection  elementVisual[M, D, T]
	caretWidth m.Maybe[float32]
	// submitsOnEnter is whether SubmitOnEnter was called.
	submitsOnEnter bool
	// mask is what Mask set, maxLength what MaxLength did and allowsRune what AllowRunes did, nil
	// where it was not called.
	mask       m.Maybe[rune]
	maxLength  m.Maybe[int]
	allowsRune func(character rune) bool
	// textSize is the size the text asked for, in units, and textMask how it shows, nil where as it
	// is.
	textSize m.Vec2
	textMask *textMask
	// edit is how SettleTextFields found the field edited, absent where it is not. Its
	// SelectionBoxes are among the tree's.
	edit m.Maybe[InspectedEdit]
}
