package ui

import "github.com/dvoyni/cog/libs/m"

// Visual gives an element its own look and the size that look asks for, such as
// an image, a label or one a game writes. It is stateless: what one element
// shows is in its params, of type P, so one visual serves many elements, and
// Element.Visual takes any with no registration. M is the tree's measuring
// object, which LayOut and Measure are given and hand on, D what its visuals draw
// with, and T the material they are painted by.
//
// An element's size along an axis is its visual's or its children's, whichever
// is larger, plus its padding, so every size a visual answers or is told is of
// the content box, in the screen's units. What it answers is rounded up to a
// whole pixel of the screen's, and a size below zero is zero. A width or height
// it is told stands for the content box's pixels and can be a thousandth of a
// pixel over them, so that it is never less than the visual asked for: compare
// it with that tolerance, not for equality. DrawnElement's MeasuredWidth is the
// width told, for Draw to wrap at.
//
// A visual may answer more by implementing MinimumSizeVisual,
// HeightForWidthVisual and BaselineVisual with the same M and P. One whose
// method differs in its parameters or results implements none of them, so
// assert it where the visual is declared:
//
//	var _ ui.HeightForWidthVisual[*Measurer, TextParams] = textVisual{}
type Visual[M, D, T, P any] interface {
	// DefaultSize is the size the visual asks for with nothing wrapped: a
	// label's whole line, an image's own size.
	DefaultSize(measurer M, params P) m.Vec2
	// Draw draws what element shows with params, into drawing, which Tree.Draw was
	// answered for the element, its layer and clip already in force. It is called every
	// time the tree is drawn, so what params point to is read then. It paints by
	// element's Material, and text by its TextMaterial, so that those set around the
	// element hold.
	Draw(drawing D, element DrawnElement[M, T], params P)
}

// MinimumSizeVisual is a Visual with a size it cannot be shrunk below, such as a
// label's longest word or a nine-slice's corners. A visual that is none has a
// minimum of zero.
type MinimumSizeVisual[M, P any] interface {
	MinimumSize(measurer M, params P) m.Vec2
}

// HeightForWidthVisual is a Visual whose height depends on its width, as
// wrapped text's does. Layout asks it once the width is final, and the answer
// replaces the height DefaultSize and MinimumSize gave: the element cannot be
// shrunk below it, unless its author set a size, a minimum or a maximum there.
type HeightForWidthVisual[M, P any] interface {
	HeightForWidth(measurer M, params P, width float32) float32
}

// BaselineVisual is a Visual that sits what it shows on a baseline, which
// AlignBaseline lines up across a horizontal. It answers how far below the top
// of a content box of that width and height its first baseline lies, and false
// when it has none.
//
// It is asked only where a horizontal aligns on it, and told the height the
// element sizes its parent with: an element that ends up another height keeps
// the baseline answered for that one.
type BaselineVisual[M, P any] interface {
	Baseline(measurer M, params P, width, height float32) (float32, bool)
}
