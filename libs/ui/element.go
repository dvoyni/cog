package ui

import (
	"fmt"

	"github.com/dvoyni/cog/libs/m"
)

// Element is a checked reference to one element of a Tree, whose constructors
// answer it. A setter changes the element it is called on and answers the same
// reference, so calls chain, and every copy of a reference names the one
// element.
//
// An element has one parent: giving it a second, as a child or a root, panics.
// It lives until its tree's next Reset: using it after panics. The zero Element
// names no element: Children and Tree.Add take it as an empty one, which has
// its place among its siblings and their gaps, and a setter on it panics, so an
// element to set is made with Tree.NewElement.
type Element[I comparable, M, D, T any] struct {
	declared *declaredElement[I, M, D, T]
	// declarationNumber is the tree's when the element was declared.
	declarationNumber uint64
}

// ID gives the element the game's ID, by which Tree.Rect finds it. Every value
// of I is an ID, its zero value too, and an element given none has none.
// Several elements may share one.
func (element Element[I, M, D, T]) ID(id I) Element[I, M, D, T] {
	element.requireCurrent().id = m.Some(id)
	return element
}

// Children adds children after those the element has, in their order. A
// horizontal element places them from left to right, a vertical one from top to
// bottom, and any other all at the top left of its content box.
//
// Each child takes its one place: one that has a parent or is a root panics, as
// do one of another tree, one from before the tree's last Reset, the element
// itself and one the element is inside. A zero child is an empty element.
func (element Element[I, M, D, T]) Children(children ...Element[I, M, D, T]) Element[I, M, D, T] {
	declared := element.requireCurrent()
	for _, child := range children {
		declared.addChild(declared.tree.attach(child))
	}
	return element
}

// Width sets the element's width, in the screen's units, its padding included,
// in place of the one its children give. It is rounded up to a whole number,
// and one below zero is zero.
//
// The element's parent is sized from it, held within MinWidth and MaxWidth, but
// the element can still end up another width: shrinking, on unless ShrinkX
// turns it off, fits it into its parent, and StretchX grows it along a
// horizontal.
//
// Without one the element is as wide as its children give: side by side with
// their gaps in a horizontal, the widest of them in any other element, and its
// left and right padding with that.
func (element Element[I, M, D, T]) Width(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorSize[axisX] = m.Some(value)
	return element
}

// Height sets the element's height, in the screen's units, its padding
// included, in place of the one its children give. It is rounded up to a whole
// number, and one below zero is zero.
//
// The element's parent is sized from it, held within MinHeight and MaxHeight,
// but the element can still end up another height: shrinking, on unless ShrinkY
// turns it off, fits it into its parent, and StretchY grows it along a
// vertical.
//
// Without one the element is as tall as its children give: one under another
// with their gaps in a vertical, the tallest of them in any other element, and
// its top and bottom padding with that.
func (element Element[I, M, D, T]) Height(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorSize[axisY] = m.Some(value)
	return element
}

// MinWidth sets the least the element is wide, in the screen's units, its
// padding included, rounded up and not below zero. Shrinking stops there. It
// beats MaxWidth and a smaller Width.
//
// Without one the minimum is what the children's minimums give, with the gaps
// and padding, and no more than Width or MaxWidth.
func (element Element[I, M, D, T]) MinWidth(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorMinimum[axisX] = m.Some(value)
	return element
}

// MinHeight sets the least the element is tall, in the screen's units, its
// padding included, rounded up and not below zero. Shrinking stops there. It
// beats MaxHeight and a smaller Height.
//
// Without one the minimum is what the children's minimums give, with the gaps
// and padding, and no more than Height or MaxHeight.
func (element Element[I, M, D, T]) MinHeight(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorMinimum[axisY] = m.Some(value)
	return element
}

// MaxWidth sets the most the element is wide, in the screen's units, its
// padding included, rounded up and not below zero. Neither Width, the children
// nor stretching take it past, and MinWidth beats it. Without one there is no
// most.
func (element Element[I, M, D, T]) MaxWidth(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorMaximum[axisX] = m.Some(value)
	return element
}

// MaxHeight sets the most the element is tall, in the screen's units, its
// padding included, rounded up and not below zero. Neither Height, the children
// nor stretching take it past, and MinHeight beats it. Without one there is no
// most.
func (element Element[I, M, D, T]) MaxHeight(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorMaximum[axisY] = m.Some(value)
	return element
}

// StretchX lets the element grow along the X axis into room its parent has to
// spare, never past its maximum. It is off unless set, and a weight of zero or
// less leaves it off.
//
// In a horizontal, the children that stretch split the spare room by their
// weights, each growing from the width it has, one its author set among them.
// In any other parent, and for a root, any weight above zero means on: the
// element fills its parent's content box, or the screen, unless its author set
// a width.
func (element Element[I, M, D, T]) StretchX(weight float32) Element[I, M, D, T] {
	element.requireCurrent().stretchWeight[axisX] = weight
	return element
}

// StretchY lets the element grow along the Y axis, as StretchX does along the X
// axis: a vertical's children split its spare room by their weights, and in any
// other parent a weight above zero fills it, unless the author set a height.
func (element Element[I, M, D, T]) StretchY(weight float32) Element[I, M, D, T] {
	element.requireCurrent().stretchWeight[axisY] = weight
	return element
}

// ShrinkX sets how the element gives way along the X axis when its parent has
// too little room. Every element shrinks, with a weight of 1, unless set
// otherwise, one with a width set among them. A weight of zero or less keeps it
// at its width, which its parent may then not hold: its minimum, from which its
// parent's comes, stays what it was.
//
// A horizontal takes what its children are too wide by from the largest first,
// until it matches the next, and so on, none below its minimum; weights split
// only what is taken from equal ones. In any other parent, and for a root, the
// element is kept within its parent's content box, or the screen, down to its
// minimum.
func (element Element[I, M, D, T]) ShrinkX(weight float32) Element[I, M, D, T] {
	element.requireCurrent().shrinkWeight[axisX] = weight
	return element
}

// ShrinkY sets how the element gives way along the Y axis, as ShrinkX does
// along the X axis: a vertical takes what its children are too tall by from the
// largest first, and any other parent keeps the element within itself.
func (element Element[I, M, D, T]) ShrinkY(weight float32) Element[I, M, D, T] {
	element.requireCurrent().shrinkWeight[axisY] = weight
	return element
}

// IgnoreChildrenSize keeps the element's children from giving it a size or a
// minimum, on both axes, so it is sized by what is set on it, its padding and
// its parent. The children are still laid out within it, and shrink to fit it
// where they can.
func (element Element[I, M, D, T]) IgnoreChildrenSize() Element[I, M, D, T] {
	element.requireCurrent().ignoresChildrenSize = true
	return element
}

// Padding sets the space between the element's box and its content on every
// side, in one to four values: one for all sides; top and bottom, then left and
// right; top, left and right, then bottom; or top, right, bottom and left. Any
// other number of values panics. A side's padding is rounded up to a whole
// number, and one below zero is zero, whichever call set it.
func (element Element[I, M, D, T]) Padding(values ...float32) Element[I, M, D, T] {
	declared := element.requireCurrent()
	if len(values) < 1 || len(values) > 4 {
		panic(fmt.Sprintf("ui: Padding takes one to four values, given %d", len(values)))
	}
	top := values[0]
	right := top
	if len(values) > 1 {
		right = values[1]
	}
	bottom := top
	if len(values) > 2 {
		bottom = values[2]
	}
	left := right
	if len(values) > 3 {
		left = values[3]
	}
	declared.padding[axisX] = [2]float32{left, right}
	declared.padding[axisY] = [2]float32{top, bottom}
	return element
}

// PaddingTop sets the padding of the top side alone, zero where below it.
func (element Element[I, M, D, T]) PaddingTop(value float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisY][0] = value
	return element
}

// PaddingRight sets the padding of the right side alone, zero where below it.
func (element Element[I, M, D, T]) PaddingRight(value float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisX][1] = value
	return element
}

// PaddingBottom sets the padding of the bottom side alone, zero where below it.
func (element Element[I, M, D, T]) PaddingBottom(value float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisY][1] = value
	return element
}

// PaddingLeft sets the padding of the left side alone, zero where below it.
func (element Element[I, M, D, T]) PaddingLeft(value float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisX][0] = value
	return element
}

// GapX sets the room a horizontal element leaves between one child and the
// next, rounded up to a whole number. It may be negative.
func (element Element[I, M, D, T]) GapX(value float32) Element[I, M, D, T] {
	element.requireCurrent().gap[axisX] = value
	return element
}

// GapY sets the room a vertical element leaves between one child and the next,
// rounded up to a whole number. It may be negative.
func (element Element[I, M, D, T]) GapY(value float32) Element[I, M, D, T] {
	element.requireCurrent().gap[axisY] = value
	return element
}

// requireCurrent answers the element the reference names, panicking for the
// zero Element and for one from before its tree's last Reset.
func (element Element[I, M, D, T]) requireCurrent() *declaredElement[I, M, D, T] {
	if element.declared == nil {
		panic("ui: a setter was called on the zero Element, which names none: make one with Tree.NewElement")
	}
	if element.declarationNumber != element.declared.tree.declarationNumber {
		panic("ui: an Element from before its tree's last Reset was used")
	}
	return element.declared
}
