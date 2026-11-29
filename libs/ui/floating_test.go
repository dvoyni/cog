package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

func TestWithFloatingAnswersItsAnchor(t *testing.T) {
	tree := newTree()
	anchor := tree.NewElement()

	if answered := ui.WithFloating(anchor, tree.NewElement()); answered != anchor {
		t.Errorf("WithFloating answered %+v, want the anchor, %+v", answered, anchor)
	}
}

// v1's TestWithFloatingMeasuresToAnchorOnly, by where things land: neither the
// anchor nor what sizes around it grows for what floats on it.
func TestAFloatingElementNeverResizesItsAnchor(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		ui.WithFloating(
			tree.NewElement().ID(2).Width(30).Height(20),
			tree.NewElement().ID(3).Width(200).Height(80),
		),
		tree.NewElement().ID(4).Width(10).Height(10),
	).ID(1))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 30, Height: 30})
	expectRect(t, tree, 2, m.Rect{Width: 30, Height: 20})
	expectRect(t, tree, 3, m.Rect{Width: 200, Height: 80})
	expectRect(t, tree, 4, m.Rect{Y: 20, Width: 10, Height: 10})
}

// v1's TestWithFloatingStretchesAnchorAndUnclipsFloating. v1's alignment was
// across the row alone, as ChildrenAlignmentY is.
func TestAFloatingElementLeavesItsAnchorAsItWasAndIsNotClipped(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		ui.WithFloating(
			tree.NewElement().ID(1).Width(30),
			tree.NewElement().ID(2).Width(60).Height(40).TopRel(1),
		),
	).ChildrenAlignmentY(ui.AlignStretch).Width(100).Height(50).Left(0).Top(0))
	tree.LayOut(m.Rect{Width: 200, Height: 200}, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 30, Height: 50})
	expectRect(t, tree, 2, m.Rect{Y: 50, Width: 60, Height: 40})
	expectNoClip(t, tree, 2)
}

// v1's TestWithFloatingUnderAFlowAnchorStaysOutOfTheFlow: the anchor need not
// be a leaf.
func TestAFloatingElementOfARowStaysOutOfTheRow(t *testing.T) {
	tree := newTree()
	tree.Add(0, ui.WithFloating(
		tree.Horizontal(
			tree.NewElement().ID(1).Width(20).Height(10),
			tree.NewElement().ID(2).Width(20).Height(10),
		).GapX(4),
		tree.NewElement().ID(3).Width(60).Height(40).TopRel(1),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 20, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 24, Width: 20, Height: 10})
	expectRect(t, tree, 3, m.Rect{Y: 10, Width: 60, Height: 40})
}

// v1's TestWithFloatingKeepsAnchorAspectRatioInFlow: an image that floats
// something keeps its ratio in a row as one that floats nothing does.
func TestWithFloatingKeepsItsAnchorsAspectRatioInARow(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareImage(tree, 1, 512, 512),
		ui.WithFloating(
			declareImage(tree, 2, 512, 512),
			declarePicture(tree, 3, 300, 100).TopRel(1),
		),
	).ChildrenAlignmentY(ui.AlignStretch).Width(500).Height(40).Left(0).Top(0))
	tree.LayOut(m.Rect{Width: 600, Height: 600}, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 40, Height: 40})
	expectRect(t, tree, 2, m.Rect{X: 40, Width: 40, Height: 40})
	expectRect(t, tree, 3, m.Rect{X: 40, Y: 40, Width: 300, Height: 100})
}

// A floating element is its anchor's child: it is on the anchor's layer unless
// given one of its own, and over what the anchor held when it was hung.
func TestAFloatingElementLiesOverItsAnchor(t *testing.T) {
	tree := newTree()
	tree.Add(2, ui.WithFloating(
		tree.Overlay(tree.NewElement().ID(2)).ID(1),
		tree.NewElement().ID(3),
	))
	tree.LayOut(screen, measurer{})

	expectLayer(t, tree, 3, 2)
	expectDrawn(t, tree, 1, 2, 3)
}

func TestAFloatingElementThatHasAParentPanics(t *testing.T) {
	tree := newTree()
	floating := tree.NewElement()
	tree.Vertical(floating)

	expectPanic(t, "second parent", func() { ui.WithFloating(tree.NewElement(), floating) })
}
