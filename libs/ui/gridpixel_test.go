package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// 7 is 11 pixels at 150%, for what a visual asks for and for a gap alike.
func TestAGridsVisualsAndGapsLieOnWholePixels(t *testing.T) {
	const seven = 11 / 1.5
	tree := newTreeAt(1.5)
	grid := tree.Grid(
		declarePicture(tree, 1, 7, 7),
		declarePicture(tree, 2, 7, 7),
		declarePicture(tree, 3, 7, 7),
		declarePicture(tree, 4, 7, 7),
	).ID(9).Columns(2).GapX(7).GapY(7)
	expectMeasure(t, tree, grid, screen.Size(), m.Vec2{X: 22, Y: 22})
	tree.Add(0, grid)
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 22 / 1.5, Width: seven, Height: seven})
	expectRect(t, tree, 3, m.Rect{Y: 22 / 1.5, Width: seven, Height: seven})
	expectRect(t, tree, 4, m.Rect{X: 22 / 1.5, Y: 22 / 1.5, Width: seven, Height: seven})
	expectRect(t, tree, 9, m.Rect{Width: 22, Height: 22})
}

// 101 units are 151.5 pixels, so 152, which less two gaps of 2 the columns
// split into 50, 49 and 49.
func TestAGridsColumnsSplitItsWidthIntoWholePixels(t *testing.T) {
	declareCells := func(tree *tree) element {
		return tree.Grid(
			tree.NewElement().ID(1).Height(10),
			tree.NewElement().ID(2).Height(10),
			tree.NewElement().ID(3).Height(10),
		).Columns(3).Width(101).GapX(1).ChildrenAlignmentX(ui.AlignStretch)
	}
	tree := newTreeAt(1.5)
	tree.Add(0, declareCells(tree))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 50 / 1.5, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 52 / 1.5, Width: 49 / 1.5, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 103 / 1.5, Width: 49 / 1.5, Height: 10})

	// With floating point positions the columns are as the arithmetic leaves
	// them: 151.5 pixels less 3 of gaps in three.
	tree.Reset()
	tree.SetFloatingPointPosition(true)
	tree.Add(0, declareCells(tree))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 33, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 34, Width: 33, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 68, Width: 33, Height: 10})
}

// As at 100%: the text's column gives by its room above its longest word, and
// the text is as tall as it is at the width in units its column got.
func TestAGridsCellsAreSizedByVisualsAtAScale(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Add(0, tree.Grid(
		declareWrapped(tree, 1, makeWords(20)),
		declareBox(tree, 2, 40, 10),
		declareBox(tree, 3, 10, 10),
		// A share of its cell, 16 by 10 units, which is 24 by 15 pixels, and a
		// part of a pixel rounds up.
		tree.NewElement().ID(4).WidthRel(0.35).HeightRel(1),
	).ID(9).Columns(2).Width(120))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 104, Height: 40})
	expectRect(t, tree, 2, m.Rect{X: 104, Width: 16, Height: 10})
	expectRect(t, tree, 4, m.Rect{X: 104, Y: 40, Width: 9 / 1.5, Height: 10})
	expectRect(t, tree, 9, m.Rect{Width: 120, Height: 50})
}

// A cell cuts nothing, being no element: what sticks out of its cell and not of
// the grid is not clipped, and what sticks out of the grid is cut to the grid.
// What a cell's child holds is cut to the child, as anywhere.
func TestAGridClipsWhatSticksOutOfItAndNotOfItsCell(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Add(0, tree.Grid(
		tree.NewElement().ID(1).Width(30).Height(10).ShrinkX(0),
		tree.Overlay(
			tree.NewElement().ID(3).Width(40).Height(10).ShrinkX(0),
		).ID(2).Width(30).Height(10).ShrinkX(0),
	).Columns(2).Width(40))
	tree.LayOut(screen, measurer{})

	grid := m.Rect{Width: 40, Height: 10}
	expectRect(t, tree, 1, m.Rect{Width: 30, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 20, Width: 30, Height: 10})
	expectNoClip(t, tree, 1)
	expectClip(t, tree, 2, grid)
	// Inside the second child's part that the grid shows.
	expectClip(t, tree, 3, m.Rect{X: 20, Width: 20, Height: 10})
}

// What a grid has no cell for is reached by no pass: it is not drawn, and
// nothing answers for it, nor for what it holds.
func TestWhatAGridHasNoCellForIsNotDrawnNorFound(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Add(0, tree.Grid(
		declareBox(tree, 1, 10, 10),
		tree.Overlay(declareBox(tree, 3, 50, 50).Layer(-1).ShrinkX(0)).ID(2),
	).ID(9).Columns(1).Rows(1))
	tree.Add(0, declareBox(tree, 4, 10, 10))
	tree.LayOut(screen, measurer{})

	expectDrawn(t, tree, 9, 1, 4)
	expectNotLaidOut(t, tree, 2)
	expectNotLaidOut(t, tree, 3)
}

// The counts may change between two layouts of one tree, and what had a cell
// then has none now.
func TestWhatLosesItsCellBetweenTwoLayoutsIsNotFound(t *testing.T) {
	tree := newTree()
	grid := tree.Grid(
		declareBox(tree, 1, 10, 10),
		tree.Overlay(declareBox(tree, 3, 5, 5)).ID(2),
	).ID(9).Columns(1)
	tree.Add(0, grid)
	tree.LayOut(screen, measurer{})
	expectDrawn(t, tree, 9, 1, 2, 3)

	grid.Rows(1)
	tree.LayOut(screen, measurer{})

	expectDrawn(t, tree, 9, 1)
	expectNotLaidOut(t, tree, 2)
	expectNotLaidOut(t, tree, 3)
}

// expectNotLaidOut fails t if tree answers anything for the element with id.
func expectNotLaidOut(t *testing.T, tree *tree, id gameID) {
	t.Helper()
	expectNoRect(t, tree, id, "with no cell, or inside one")
	if layer, ok := tree.Layer(id); ok {
		t.Errorf("element %d is on layer %d, want none", id, layer)
	}
	if clip, ok := tree.Clip(id); ok {
		t.Errorf("element %d is cut to %+v, want no clip", id, clip)
	}
	if order, ok := tree.DrawOrder(id); ok {
		t.Errorf("element %d is drawn %d, want not at all", id, order)
	}
}
