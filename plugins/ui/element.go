package ui

import (
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
)

// Element is a checked reference to one element of a Tree, whose constructors
// answer it. A setter changes the element it is called on and answers the same
// reference, so calls chain. It is libs/ui's Element, whose documentation says
// what each setter does.
//
// An element has one parent and lives for one update: giving it a second parent,
// or using it once its tree was laid out, panics. The zero Element names none:
// Children and Tree.Add take it as an empty element, and a setter on it panics.
type Element[ID comparable] = engine.Element[ID, Measurer, canvas.CommandList, canvas.Material]

// WithFloating hangs floating on anchor, as a tooltip or a badge hangs, and answers
// anchor: floating becomes the anchor's next child, takes no room in it, gives it
// no size and shows past it. The zero Element panics.
func WithFloating[ID comparable](anchor, floating Element[ID]) Element[ID] {
	return engine.WithFloating(anchor, floating)
}
