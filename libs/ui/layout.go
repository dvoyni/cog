package ui

import "fmt"

// Layout is how an element places its children. The tree's constructors give an
// element its own, and Element.Layout changes it.
type Layout uint8

const (
	// LayoutNone has no main axis: it places each child in the content box by that
	// child's edges, pivots and alignment, as Tree.Overlay says.
	LayoutNone Layout = iota
	// LayoutHorizontal places children from left to right, as Tree.Horizontal
	// says.
	LayoutHorizontal
	// LayoutVertical places children from top to bottom, as Tree.Vertical says.
	LayoutVertical
	// LayoutGrid has no main axis: it places each child in a cell of its columns
	// and rows, as Tree.Grid says.
	LayoutGrid
)

// describe answers the name of the constructor of elements that have the layout.
func (layout Layout) describe() string {
	return [...]string{
		LayoutNone:       "overlay",
		LayoutHorizontal: "horizontal",
		LayoutVertical:   "vertical",
		LayoutGrid:       "grid",
	}[layout]
}

// requireKnown panics for a value that is none of the constants.
func (layout Layout) requireKnown() {
	if layout > LayoutGrid {
		panic(fmt.Sprintf("ui: layout %d is none of the Layout constants", layout))
	}
}
