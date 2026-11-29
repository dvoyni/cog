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

// Width sets the element's width, in the screen's units, its padding included.
// A width below zero is zero. Without one the element is as wide as its left
// and right padding.
func (element Element[I, M, D, T]) Width(value float32) Element[I, M, D, T] {
	element.requireCurrent().size[axisX] = m.Some(value)
	return element
}

// Height sets the element's height, in the screen's units, its padding
// included. A height below zero is zero. Without one the element is as tall as
// its top and bottom padding.
func (element Element[I, M, D, T]) Height(value float32) Element[I, M, D, T] {
	element.requireCurrent().size[axisY] = m.Some(value)
	return element
}

// Padding sets the space between the element's box and its content on every
// side, in one to four values: one for all sides; top and bottom, then left and
// right; top, left and right, then bottom; or top, right, bottom and left. Any
// other number of values panics. A side's padding below zero is zero, whichever
// call set it.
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
// next. It may be negative.
func (element Element[I, M, D, T]) GapX(value float32) Element[I, M, D, T] {
	element.requireCurrent().gap[axisX] = value
	return element
}

// GapY sets the room a vertical element leaves between one child and the next.
// It may be negative.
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
