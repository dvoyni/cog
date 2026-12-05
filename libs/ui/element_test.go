package ui_test

import (
	"math"
	"runtime"
	"testing"
	"unicode"
	"weak"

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

	// Refused, each still has its one place to take.
	tree.Add(0, alone.ID(1).Width(10).Height(10), tree.Vertical(outer.ID(2).Width(20).Height(20)))
	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 10})
	expectRect(t, tree, 2, m.Rect{Width: 20, Height: 20})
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
		"IgnoreChildrenSize": func(given element) { given.IgnoreChildrenSize() },
		"Children":           func(given element) { given.Children() },
		"AlignX":             func(given element) { given.AlignX(ui.AlignStart) },
		"AlignY":             func(given element) { given.AlignY(ui.AlignStart) },
		"ChildrenAlignmentX": func(given element) { given.ChildrenAlignmentX(ui.AlignStart) },
		"ChildrenAlignmentY": func(given element) { given.ChildrenAlignmentY(ui.AlignStart) },
		"Visual": func(given element) {
			given.Visual(pictureVisual{}, pictureParams{})
		},
		"State": func(given element) { given.State(ui.VisualStateFlagHovered, 0) },
		"StateParams": func(given element) {
			given.StateParams(ui.VisualStateFlagHovered, pictureParams{})
		},
		"TextStateParams": func(given element) {
			given.TextStateParams(ui.VisualStateFlagHovered, fieldParams{})
		},
		"Mask":                func(given element) { given.Mask('*') },
		"MaxLength":           func(given element) { given.MaxLength(1) },
		"AllowRunes":          func(given element) { given.AllowRunes(unicode.IsDigit) },
		"Caret":               func(given element) { given.Caret(pictureVisual{}, pictureParams{}) },
		"Multiline":           func(given element) { given.Multiline() },
		"SubmitOnEnter":       func(given element) { given.SubmitOnEnter() },
		"Selection":           func(given element) { given.Selection(pictureVisual{}, pictureParams{}) },
		"IgnoreVisualSize":    func(given element) { given.IgnoreVisualSize() },
		"PreserveAspectRatio": func(given element) { given.PreserveAspectRatio() },
		"AspectRatio":         func(given element) { given.AspectRatio(1) },
		"Fill":                func(given element) { given.Fill() },
		"IgnoreLayout":        func(given element) { given.IgnoreLayout() },
		"Layout":              func(given element) { given.Layout(ui.LayoutNone) },
		"Wrap":                func(given element) { given.Wrap() },
		"IgnoreClip":          func(given element) { given.IgnoreClip() },
		"IgnoreHitTest":       func(given element) { given.IgnoreHitTest() },
		"Draggable":           func(given element) { given.Draggable() },
		"Cursor":              func(given element) { given.Cursor(ui.CursorShapeText) },
		"StayOnScreen":        func(given element) { given.StayOnScreen() },
		"CoverScreen":         func(given element) { given.CoverScreen() },
		"Layer":               func(given element) { given.Layer(1) },
		"Material":            func(given element) { given.Material(material{}) },
		"TextMaterial":        func(given element) { given.TextMaterial(material{}) },
		"WithFloating's anchor": func(given element) {
			ui.WithFloating(given, newTree().NewElement())
		},
		"WithFloating's floating": func(given element) {
			ui.WithFloating(newTree().NewElement(), given)
		},
		"Focusable":       func(given element) { given.Focusable() },
		"FocusUp":         func(given element) { given.FocusUp(1) },
		"FocusDown":       func(given element) { given.FocusDown(1) },
		"FocusLeft":       func(given element) { given.FocusLeft(1) },
		"FocusRight":      func(given element) { given.FocusRight(1) },
		"AdjustableX":     func(given element) { given.AdjustableX() },
		"AdjustableY":     func(given element) { given.AdjustableY() },
		"KeepFocusInside": func(given element) { given.KeepFocusInside() },
		"FocusFirst":      func(given element) { given.FocusFirst() },
		"Columns":         func(given element) { given.Columns(1) },
		"Rows":            func(given element) { given.Rows(1) },
		"ScrollX":         func(given element) { given.ScrollX() },
		"ScrollY":         func(given element) { given.ScrollY() },
		"DragScroll":      func(given element) { given.DragScroll() },
		"ScrollbarX": func(given element) {
			tree := newTree()
			given.ScrollbarX(tree.NewElement(), tree.NewElement())
		},
		"ScrollbarY": func(given element) {
			tree := newTree()
			given.ScrollbarY(tree.NewElement(), tree.NewElement())
		},
		"ScrollbarY's track": func(given element) {
			tree := newTree()
			tree.NewElement().ScrollbarY(given, tree.NewElement())
		},
		"ScrollbarY's thumb": func(given element) {
			tree := newTree()
			tree.NewElement().ScrollbarY(tree.NewElement(), given)
		},
	}
	for _, numberSetters := range []map[string]func(element, float32) element{finiteNumberSetters, maximumSetters} {
		for name, set := range numberSetters {
			setters[name] = func(given element) { set(given, 1) }
		}
	}
	for name, set := range setters {
		t.Run(name, func(t *testing.T) {
			expectPanic(t, "NewElement", func() { set(element{}) })
		})
	}
}

// maximumSetters are the setters of maximums, by name.
var maximumSetters = map[string]func(element, float32) element{
	"MaxWidth":     element.MaxWidth,
	"MaxHeight":    element.MaxHeight,
	"MaxWidthRel":  element.MaxWidthRel,
	"MaxHeightRel": element.MaxHeightRel,
}

// finiteNumberSetters are the other setters that take a number, by name, but for
// AspectRatio, to which an infinite one is no ratio.
var finiteNumberSetters = map[string]func(element, float32) element{
	"Width":            element.Width,
	"Height":           element.Height,
	"WidthRel":         element.WidthRel,
	"HeightRel":        element.HeightRel,
	"MinWidth":         element.MinWidth,
	"MinHeight":        element.MinHeight,
	"MinWidthRel":      element.MinWidthRel,
	"MinHeightRel":     element.MinHeightRel,
	"StretchX":         element.StretchX,
	"StretchY":         element.StretchY,
	"ShrinkX":          element.ShrinkX,
	"ShrinkY":          element.ShrinkY,
	"Padding":          func(given element, value float32) element { return given.Padding(1, 2, 3, value) },
	"PaddingTop":       element.PaddingTop,
	"PaddingRight":     element.PaddingRight,
	"PaddingBottom":    element.PaddingBottom,
	"PaddingLeft":      element.PaddingLeft,
	"PaddingRel":       func(given element, share float32) element { return given.PaddingRel(share) },
	"PaddingTopRel":    element.PaddingTopRel,
	"PaddingRightRel":  element.PaddingRightRel,
	"PaddingBottomRel": element.PaddingBottomRel,
	"PaddingLeftRel":   element.PaddingLeftRel,
	"GapX":             element.GapX,
	"GapY":             element.GapY,
	"GapXRel":          element.GapXRel,
	"GapYRel":          element.GapYRel,
	"Left":             element.Left,
	"Right":            element.Right,
	"Top":              element.Top,
	"Bottom":           element.Bottom,
	"LeftRel":          element.LeftRel,
	"RightRel":         element.RightRel,
	"TopRel":           element.TopRel,
	"BottomRel":        element.BottomRel,
	"PivotLeft":        element.PivotLeft,
	"PivotRight":       element.PivotRight,
	"PivotTop":         element.PivotTop,
	"PivotBottom":      element.PivotBottom,
	"PivotLeftRel":     element.PivotLeftRel,
	"PivotRightRel":    element.PivotRightRel,
	"PivotTopRel":      element.PivotTopRel,
	"PivotBottomRel":   element.PivotBottomRel,
	"CaretWidth":       element.CaretWidth,
}

func TestANumberASetterCannotTakePanics(t *testing.T) {
	notANumber := float32(math.NaN())
	infinity := float32(math.Inf(1))
	given := newTree().NewElement()
	for name, set := range finiteNumberSetters {
		for _, value := range []float32{notANumber, infinity, -infinity} {
			expectPanic(t, name+" was given", func() { set(given, value) })
		}
	}
	for name, set := range maximumSetters {
		for _, value := range []float32{notANumber, -infinity} {
			expectPanic(t, name+" was given", func() { set(given, value) })
		}
	}
	expectPanic(t, "AspectRatio was given", func() { given.AspectRatio(notANumber) })
}

// An infinite maximum takes the one set before it back.
func TestAnInfiniteMaximumIsNone(t *testing.T) {
	infinity := float32(math.Inf(1))
	tree := newTree()
	element := declareBox(tree, 1, 100, 100).MaxWidth(10).MaxHeight(20).MaxWidthRel(0.01).MaxHeightRel(0.02)
	for _, set := range maximumSetters {
		set(element, infinity)
	}
	tree.Add(0, element)
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 100})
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

// heldValue is an ID, a visual or params a Reset must let go of, or a measurer. It
// is large enough to share no block of memory with what stays.
type heldValue struct{ text [16]string }

func (*heldValue) DefaultSize(measurer, *heldValue) m.Vec2 { return m.Vec2{X: 1, Y: 1} }

func (*heldValue) Draw(drawer, ui.DrawnElement[measurer, material], *heldValue) {}

// heldReferences are what a tree was handed with one element.
type heldReferences struct {
	id, visual, params, stateParams weak.Pointer[heldValue]
}

// declareHeld declares more elements than a tree's first chunks of elements and
// of visuals hold, each with an ID, a visual and params of its own, for a state too.
// It is no part of the test that calls it, whose frame would hold the last of them.
//
//go:noinline
func declareHeld(tree *ui.Tree[*heldValue, measurer, drawer, material]) []heldReferences {
	references := make([]heldReferences, 300)
	for index := range references {
		id := &heldValue{}
		visual := &heldValue{}
		params := &heldValue{}
		stateParams := &heldValue{}
		references[index] = heldReferences{weak.Make(id), weak.Make(visual), weak.Make(params), weak.Make(stateParams)}
		tree.Add(0, tree.Visual(visual, params).ID(id).
			State(ui.VisualStateFlagHovered, 0).StateParams(ui.VisualStateFlagHovered, stateParams))
	}
	return references
}

func TestResetLetsGoOfTheIDsVisualsAndParamsOfWhatIsNoLongerDeclared(t *testing.T) {
	tree := ui.NewTree[*heldValue, measurer, drawer, material](0)
	references := declareHeld(tree)
	tree.LayOut(screen, measurer{})

	tree.Reset()
	tree.Add(0, tree.NewElement())
	tree.LayOut(screen, measurer{})
	runtime.GC()

	for index, held := range references {
		if held.id.Value() != nil || held.visual.Value() != nil || held.params.Value() != nil || held.stateParams.Value() != nil {
			t.Errorf("element %d's ID, visual or params are held: %+v", index, held)
		}
	}
	runtime.KeepAlive(tree)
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
