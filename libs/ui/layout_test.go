package ui_test

import (
	"fmt"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// v1's TestContainerConstructorsSelectLayout, its containers made by the call
// that v1's constructors made them by.
func TestLayoutSelectsAnElementsLayout(t *testing.T) {
	wants := map[ui.Layout]m.Vec2{
		ui.LayoutNone:       {X: 30, Y: 20},
		ui.LayoutHorizontal: {X: 40, Y: 20},
		ui.LayoutVertical:   {X: 30, Y: 25},
		ui.LayoutGrid:       {X: 40, Y: 20},
	}
	for _, test := range everyContainer {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			measured := tree.NewElement().Columns(2).Layout(test.layout).Children(
				tree.NewElement().Width(10).Height(20),
				tree.NewElement().Width(30).Height(5),
			)

			expectMeasure(t, tree, measured, m.Vec2{X: 100, Y: 100}, wants[test.layout])
		})
	}
}

// setUpForAnyLayout gives container, with ID 0, what every layout reads: children
// to break into lines and columns and to leave without a cell, on baselines,
// placed by edges, taking shares and out of the layout, with IDs from 1 to 6, and
// one inside the last with 7.
func setUpForAnyLayout(tree *tree, container element) element {
	return container.ID(0).Padding(3).GapX(2).GapY(1).ChildrenAlignmentY(ui.AlignBaseline).Children(
		declareGlyphs(tree, 1, 20, 18),
		declareWrapped(tree, 2, "text to wrap"),
		declareBox(tree, 3, 50, 30).Left(7).Top(9).AlignX(ui.AlignEnd),
		declareBox(tree, 4, 20, 10).WidthRel(0.5),
		declareBox(tree, 5, 5, 5).IgnoreLayout().AlignX(ui.AlignCenter),
		tree.Vertical(declareBox(tree, 7, 10, 10)).ID(6),
	)
}

// expectSameRects fails t unless what setUpForAnyLayout declared lies in got where
// it lies in want, a child without a cell nowhere.
func expectSameRects(t *testing.T, got, want *tree) {
	t.Helper()
	for id := range gameID(8) {
		if rect, ok := want.Rect(id); ok {
			expectRect(t, got, id, rect)
		} else {
			expectNoRect(t, got, id, "with no cell")
		}
	}
}

func TestAnElementChangedByLayoutLandsAsOneDeclaredSo(t *testing.T) {
	setUps := []struct {
		name  string
		setUp func(container element) element
	}{
		{"of a set width", func(container element) element { return container.Width(100) }},
		{"wrapping", func(container element) element { return container.Wrap().Width(100).Height(70) }},
		{"of one row", func(container element) element { return container.Columns(2).Rows(1) }},
		{"wrapping with one cell", func(container element) element { return container.Wrap().Width(90).Columns(1).Rows(1) }},
		{"of two rows", func(container element) element { return container.Rows(2).Width(100).Height(70) }},
	}
	for _, setUp := range setUps {
		for _, former := range everyContainer {
			for _, latter := range everyContainer {
				t.Run(fmt.Sprintf("%s, from %s to %s", setUp.name, former.name, latter.name), func(t *testing.T) {
					wantTree := newTree()
					wantTree.Add(0, setUp.setUp(setUpForAnyLayout(wantTree, latter.declare(wantTree))))
					wantTree.LayOut(screen, measurer{})

					tree := newTree()
					changed := setUp.setUp(setUpForAnyLayout(tree, former.declare(tree)))
					tree.Measure(changed, screen.Size(), measurer{})
					tree.Add(0, changed.Layout(latter.layout))
					tree.LayOut(screen, measurer{})
					expectSameRects(t, tree, wantTree)

					changed.Layout(former.layout)
					tree.LayOut(screen, measurer{})
					changed.Layout(latter.layout)
					tree.LayOut(screen, measurer{})
					expectSameRects(t, tree, wantTree)
				})
			}
		}
	}
}

func TestAChildAGridHadNoCellForIsLaidOutUnderAnotherLayout(t *testing.T) {
	tree := newTree()
	grid := tree.Grid(declareBox(tree, 1, 10, 10), tree.Overlay(declareBox(tree, 3, 20, 20)).ID(2)).Columns(1)
	tree.Add(0, grid)
	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 20, Height: 20})

	grid.Rows(1)
	tree.LayOut(screen, measurer{})
	expectNotLaidOut(t, tree, 2)

	// The last LayOut reached neither.
	grid.Layout(ui.LayoutHorizontal)
	expectNotLaidOut(t, tree, 2)
	expectNotLaidOut(t, tree, 3)

	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 2, m.Rect{X: 10, Width: 20, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 10, Width: 20, Height: 20})
}

func TestAnUnknownLayoutPanics(t *testing.T) {
	tree := newTree()
	expectPanic(t, "layout 4", func() { tree.NewElement().Layout(ui.LayoutGrid + 1) })
}
