package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

func TestAnElementGivenASecondParentPanics(t *testing.T) {
	cases := []struct {
		name        string
		attachTwice func(tree *tree, child element)
	}{
		{"two parents", func(tree *tree, child element) {
			tree.Vertical(child)
			tree.Vertical(child)
		}},
		{"one parent twice", func(tree *tree, child element) { tree.Vertical(child, child) }},
		{"a child as a root", func(tree *tree, child element) {
			tree.Vertical(child)
			tree.Add(0, child)
		}},
		{"a root as a child", func(tree *tree, child element) {
			tree.Add(0, child)
			tree.Vertical(child)
		}},
		{"a root twice", func(tree *tree, child element) {
			tree.Add(0, child)
			tree.Add(1, child)
		}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			child := tree.NewElement()
			expectPanic(t, "second parent", func() { test.attachTwice(tree, child) })
		})
	}
}

func TestAnElementPutInsideItselfPanics(t *testing.T) {
	tree := newTree()
	alone := tree.NewElement()
	expectPanic(t, "inside itself", func() { alone.Children(alone) })

	inner := tree.NewElement()
	outer := tree.Vertical(tree.Vertical(inner))
	expectPanic(t, "inside itself", func() { inner.Children(outer) })
}

func TestAnElementFromBeforeTheLastResetPanics(t *testing.T) {
	cases := []struct {
		name string
		use  func(tree *tree, kept element)
	}{
		{"a setter on it", func(_ *tree, kept element) { kept.Width(10) }},
		{"children given to it", func(tree *tree, kept element) { kept.Children(tree.NewElement()) }},
		{"it given as a child", func(tree *tree, kept element) { tree.Vertical(kept) }},
		{"it added as a root", func(tree *tree, kept element) { tree.Add(0, kept) }},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			kept := tree.NewElement()
			tree.Add(0, kept)
			tree.Reset()
			// The element declared now lies where the kept one lay.
			tree.Add(0, tree.Vertical())

			expectPanic(t, "Reset", func() { test.use(tree, kept) })
		})
	}
}

func TestAnElementOfAnotherTreePanics(t *testing.T) {
	tree := newTree()
	other := newTree()

	expectPanic(t, "another tree", func() { tree.Vertical(other.NewElement()) })
	expectPanic(t, "another tree", func() { tree.Add(0, other.NewElement()) })
}

func TestASetterOnTheZeroElementPanics(t *testing.T) {
	setters := map[string]func(element){
		"ID":                 func(given element) { given.ID(1) },
		"Width":              func(given element) { given.Width(1) },
		"Height":             func(given element) { given.Height(1) },
		"MinWidth":           func(given element) { given.MinWidth(1) },
		"MinHeight":          func(given element) { given.MinHeight(1) },
		"MaxWidth":           func(given element) { given.MaxWidth(1) },
		"MaxHeight":          func(given element) { given.MaxHeight(1) },
		"StretchX":           func(given element) { given.StretchX(1) },
		"StretchY":           func(given element) { given.StretchY(1) },
		"ShrinkX":            func(given element) { given.ShrinkX(1) },
		"ShrinkY":            func(given element) { given.ShrinkY(1) },
		"IgnoreChildrenSize": func(given element) { given.IgnoreChildrenSize() },
		"Padding":            func(given element) { given.Padding(1) },
		"PaddingTop":         func(given element) { given.PaddingTop(1) },
		"PaddingRight":       func(given element) { given.PaddingRight(1) },
		"PaddingBottom":      func(given element) { given.PaddingBottom(1) },
		"PaddingLeft":        func(given element) { given.PaddingLeft(1) },
		"GapX":               func(given element) { given.GapX(1) },
		"GapY":               func(given element) { given.GapY(1) },
		"Children":           func(given element) { given.Children() },
		"WidthRel":           func(given element) { given.WidthRel(1) },
		"HeightRel":          func(given element) { given.HeightRel(1) },
		"MinWidthRel":        func(given element) { given.MinWidthRel(1) },
		"MinHeightRel":       func(given element) { given.MinHeightRel(1) },
		"MaxWidthRel":        func(given element) { given.MaxWidthRel(1) },
		"MaxHeightRel":       func(given element) { given.MaxHeightRel(1) },
		"PaddingRel":         func(given element) { given.PaddingRel(1) },
		"PaddingTopRel":      func(given element) { given.PaddingTopRel(1) },
		"PaddingRightRel":    func(given element) { given.PaddingRightRel(1) },
		"PaddingBottomRel":   func(given element) { given.PaddingBottomRel(1) },
		"PaddingLeftRel":     func(given element) { given.PaddingLeftRel(1) },
		"GapXRel":            func(given element) { given.GapXRel(1) },
		"GapYRel":            func(given element) { given.GapYRel(1) },
		"AlignX":             func(given element) { given.AlignX(ui.AlignStart) },
		"AlignY":             func(given element) { given.AlignY(ui.AlignStart) },
		"ChildrenAlignmentX": func(given element) { given.ChildrenAlignmentX(ui.AlignStart) },
		"ChildrenAlignmentY": func(given element) { given.ChildrenAlignmentY(ui.AlignStart) },
		"Visual": func(given element) {
			given.Visual(pictureVisual{}, pictureParams{})
		},
		"IgnoreVisualSize":    func(given element) { given.IgnoreVisualSize() },
		"PreserveAspectRatio": func(given element) { given.PreserveAspectRatio() },
		"AspectRatio":         func(given element) { given.AspectRatio(1) },
		"Left":                func(given element) { given.Left(1) },
		"Right":               func(given element) { given.Right(1) },
		"Top":                 func(given element) { given.Top(1) },
		"Bottom":              func(given element) { given.Bottom(1) },
		"LeftRel":             func(given element) { given.LeftRel(1) },
		"RightRel":            func(given element) { given.RightRel(1) },
		"TopRel":              func(given element) { given.TopRel(1) },
		"BottomRel":           func(given element) { given.BottomRel(1) },
		"PivotLeft":           func(given element) { given.PivotLeft(1) },
		"PivotRight":          func(given element) { given.PivotRight(1) },
		"PivotTop":            func(given element) { given.PivotTop(1) },
		"PivotBottom":         func(given element) { given.PivotBottom(1) },
		"PivotLeftRel":        func(given element) { given.PivotLeftRel(1) },
		"PivotRightRel":       func(given element) { given.PivotRightRel(1) },
		"PivotTopRel":         func(given element) { given.PivotTopRel(1) },
		"PivotBottomRel":      func(given element) { given.PivotBottomRel(1) },
		"Fill":                func(given element) { given.Fill() },
		"IgnoreLayout":        func(given element) { given.IgnoreLayout() },
		"Wrap":                func(given element) { given.Wrap() },
		"IgnoreClip":          func(given element) { given.IgnoreClip() },
		"StayOnScreen":        func(given element) { given.StayOnScreen() },
		"Layer":               func(given element) { given.Layer(1) },
		"WithFloating's anchor": func(given element) {
			ui.WithFloating(given, newTree().NewElement())
		},
		"WithFloating's floating": func(given element) {
			ui.WithFloating(newTree().NewElement(), given)
		},
		"Columns": func(given element) { given.Columns(1) },
		"Rows":    func(given element) { given.Rows(1) },
	}
	for name, set := range setters {
		t.Run(name, func(t *testing.T) {
			expectPanic(t, "NewElement", func() { set(element{}) })
		})
	}
}

func TestTheZeroElementIsAnEmptyChildThatHasItsGap(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Overlay().ID(1).Width(10).Height(10),
		element{},
		tree.Overlay().ID(2).Width(10).Height(10),
	).GapX(5))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 20, Width: 10, Height: 10})
}

func TestTheZeroElementIsAnEmptyRoot(t *testing.T) {
	tree := newTree()
	tree.Add(0, element{}, tree.Overlay().ID(1).Width(10).Height(10), element{})
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 10})
}

func TestTheZeroValueOfTheIDTypeIsAnIDAndAnElementWithoutOneHasNone(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay().Width(10).Height(10))
	tree.LayOut(screen, measurer{})
	expectNoRect(t, tree, 0, "given no ID")

	tree.Reset()
	tree.Add(0, tree.Vertical(
		tree.Overlay().Width(10).Height(10),
		tree.Overlay().ID(0).Width(20).Height(20),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 0, m.Rect{Y: 10, Width: 20, Height: 20})
}

// The calls that make the elements run the other way round: the second root is
// made first, and a child before its parent.
func TestWhereSeveralElementsShareAnIDRectAnswersTheFirstInTheTree(t *testing.T) {
	tree := newTree()
	secondRoot := tree.Overlay().ID(1).Width(30).Height(30)
	tree.Add(0, tree.Vertical(
		tree.Overlay().ID(1).Width(20).Height(20),
	).ID(1).Width(100).Height(100))
	tree.Add(0, secondRoot)
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 100})
}

func TestRectAnswersOnlyWhatWasLaidOut(t *testing.T) {
	tree := newTree()
	root := tree.Overlay().ID(1).Width(10).Height(10)
	tree.Add(0, root)
	tree.Overlay().ID(2).Width(10).Height(10)
	expectNoRect(t, tree, 1, "not yet laid out")

	tree.LayOut(screen, measurer{})
	expectNoRect(t, tree, 2, "of no root")
	expectNoRect(t, tree, 3, "never declared")

	root.Children(tree.Overlay().ID(4))
	expectNoRect(t, tree, 4, "added since the layout")

	tree.Reset()
	expectNoRect(t, tree, 1, "of before the reset")
}

func TestAResetTreeIsDeclaredAnew(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(tree.Overlay().ID(1).Height(10)).ID(2).Padding(8).Width(100))
	tree.LayOut(screen, measurer{})

	tree.Reset()
	tree.Add(0, tree.Vertical(tree.Overlay().ID(1)))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{})
	expectNoRect(t, tree, 2, "of the tree before")
}

// An Element declared before the tree grew still names the element it named.
func TestATreeGrowsPastTheElementsItStartsWith(t *testing.T) {
	tree := ui.NewTree[gameID, measurer, drawer, material](1)
	// The list is taller than the screen, and keeps its rows' heights.
	list := tree.Vertical().Width(10).ShrinkY(0)
	firstRow := tree.Overlay().ID(0).Height(1)
	list.Children(firstRow)
	const rowCount = 3000
	for id := gameID(1); id < rowCount; id++ {
		list.Children(tree.Overlay().ID(id).Height(1))
	}
	firstRow.Width(7)
	tree.Add(0, list)
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 0, m.Rect{Width: 7, Height: 1})
	expectRect(t, tree, rowCount-1, m.Rect{Y: rowCount - 1, Height: 1})
}

func TestATreeOfFewerThanNoElementsPanics(t *testing.T) {
	expectPanic(t, "-1 elements", func() { ui.NewTree[gameID, measurer, drawer, material](-1) })
}

// expectNoRect fails t if tree answers a rectangle for id, whose element is as
// described says.
func expectNoRect(t *testing.T, tree *tree, id gameID, described string) {
	t.Helper()
	if rect, ok := tree.Rect(id); ok {
		t.Errorf("an element %s answered %+v, want no rectangle", described, rect)
	}
}
