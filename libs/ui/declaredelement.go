package ui

import "github.com/dvoyni/cog/libs/m"

// axis indexes what is kept for each screen axis.
type axis int

const (
	axisX axis = iota
	axisY
)

// layout is how an element places its children.
type layout uint8

const (
	// layoutNone places every child at the top left of the content box.
	layoutNone layout = iota
	// layoutHorizontal places children from left to right.
	layoutHorizontal
	// layoutVertical places children from top to bottom.
	layoutVertical
)

// declaredElement is one element as declared, with what layout found of it. It
// lies in one of its tree's chunks, which never move, until the tree hands it
// out again after a Reset.
type declaredElement[I comparable, M, D, T any] struct {
	tree        *Tree[I, M, D, T]
	parent      *declaredElement[I, M, D, T]
	firstChild  *declaredElement[I, M, D, T]
	lastChild   *declaredElement[I, M, D, T]
	nextSibling *declaredElement[I, M, D, T]

	id   m.Maybe[I]
	size [2]m.Maybe[float32]
	// padding is indexed by axis, then by the start or the end of it.
	padding [2][2]float32
	gap     [2]float32
	rect    m.Rect

	layout layout
	// attached is whether it is a child or a root, which it may be only once.
	attached bool
	laidOut  bool
}

// addChild makes child, which is attached nowhere else, the last child of
// declared.
func (declared *declaredElement[I, M, D, T]) addChild(child *declaredElement[I, M, D, T]) {
	for ancestor := declared; ancestor != nil; ancestor = ancestor.parent {
		if ancestor == child {
			panic("ui: an element was put inside itself")
		}
	}
	child.parent = declared
	if declared.lastChild == nil {
		declared.firstChild = child
	} else {
		declared.lastChild.nextSibling = child
	}
	declared.lastChild = child
}

// layOut gives declared and everything inside it their rectangles, its own top
// left at position. Along each axis it is as long as the size set there, else
// as its padding. A size below zero is zero, as is the padding of any side.
func (declared *declaredElement[I, M, D, T]) layOut(position m.Vec2) {
	left := max(declared.padding[axisX][0], 0)
	right := max(declared.padding[axisX][1], 0)
	top := max(declared.padding[axisY][0], 0)
	bottom := max(declared.padding[axisY][1], 0)
	declared.rect = m.Rect{
		X:      position.X,
		Y:      position.Y,
		Width:  max(declared.size[axisX].Or(left+right), 0),
		Height: max(declared.size[axisY].Or(top+bottom), 0),
	}
	declared.laidOut = true

	childPosition := m.Vec2{X: position.X + left, Y: position.Y + top}
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		child.layOut(childPosition)
		switch declared.layout {
		case layoutHorizontal:
			childPosition.X += child.rect.Width + declared.gap[axisX]
		case layoutVertical:
			childPosition.Y += child.rect.Height + declared.gap[axisY]
		}
	}
}

// find answers the first of declared and everything inside it, in the tree's
// order, that has id and was laid out, or nil.
func (declared *declaredElement[I, M, D, T]) find(id I) *declaredElement[I, M, D, T] {
	if ownID, hasID := declared.id.Get(); hasID && ownID == id && declared.laidOut {
		return declared
	}
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		if found := child.find(id); found != nil {
			return found
		}
	}
	return nil
}
