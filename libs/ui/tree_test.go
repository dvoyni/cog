package ui_test

import (
	"runtime"
	"strings"
	"testing"
	"weak"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// gameID is the ID type of the game the tests stand for.
type gameID int

// measurer, drawer and material stand in for what a game's visuals measure,
// draw with and are painted by.
type measurer struct {
	// name tells one from another.
	name string
	// callCounts, where set, counts what the stand-in visuals are asked.
	callCounts map[sizeCall]int
}

// count notes that the visual of the params called name was asked for call.
func (measuring measurer) count(name, call string) {
	if measuring.callCounts != nil {
		measuring.callCounts[sizeCall{name, call}]++
	}
}

// sizeCall is one thing a visual was asked for, such as a size, for one element's params.
type sizeCall struct {
	name, call string
}

type drawer struct {
	// notes, where set, takes what the stand-in visuals draw.
	notes *[]drawingNote
}

// drawingNote is what a stand-in visual was asked to draw.
type drawingNote struct {
	element ui.DrawnElement[measurer, material]
	params  any
}

// material is told apart from others by its name, the zero one having none.
type material struct{ name string }

type tree = ui.Tree[gameID, measurer, drawer, material]

type element = ui.Element[gameID, measurer, drawer, material]

// newTree answers a tree of the default size.
func newTree() *tree { return ui.NewTree[gameID, measurer, drawer, material](0) }

// screen is the screen the tests lay their trees out on.
var screen = m.Rect{Width: 800, Height: 600}

// expectRect fails t unless the element with id was laid out at want.
func expectRect(t *testing.T, tree *tree, id gameID, want m.Rect) {
	t.Helper()
	got, ok := tree.Rect(id)
	if !ok {
		t.Errorf("element %d was not laid out", id)
		return
	}
	if got != want {
		t.Errorf("element %d lies at %+v, want %+v", id, got, want)
	}
}

func TestARootOfASetSizeLiesAtTheTopLeftOfTheScreen(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay().ID(1).Width(200).Height(100))
	tree.LayOut(m.Rect{X: 10, Y: 20, Width: 800, Height: 600}, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 10, Y: 20, Width: 200, Height: 100})
}

func TestAHorizontalPlacesItsChildrenFromLeftToRightInsideItsPaddingWithGapXBetween(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Overlay().ID(2).Width(100).Height(20),
		tree.Overlay().ID(3).Width(50).Height(30),
		tree.Overlay().ID(4).Width(25).Height(10),
	).ID(1).Width(300).Height(60).Padding(8).GapX(5).GapY(40))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 300, Height: 60})
	expectRect(t, tree, 2, m.Rect{X: 8, Y: 8, Width: 100, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 113, Y: 8, Width: 50, Height: 30})
	expectRect(t, tree, 4, m.Rect{X: 168, Y: 8, Width: 25, Height: 10})
}

func TestAVerticalPlacesItsChildrenFromTopToBottomInsideItsPaddingWithGapYBetween(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Overlay().ID(2).Width(100).Height(20),
		tree.Overlay().ID(3).Width(50).Height(30),
		tree.Overlay().ID(4).Width(25).Height(10),
	).ID(1).Width(300).Height(200).Padding(8).GapX(40).GapY(5))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 8, Y: 8, Width: 100, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 8, Y: 33, Width: 50, Height: 30})
	expectRect(t, tree, 4, m.Rect{X: 8, Y: 68, Width: 25, Height: 10})
}

func TestAnOverlaysChildrenShareTheTopLeftOfItsContentBox(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.Overlay().ID(2).Width(100).Height(20),
		tree.NewElement().ID(3).Width(50).Height(30),
	).Width(300).Height(200).Padding(8).GapX(5).GapY(5))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 8, Y: 8, Width: 100, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 8, Y: 8, Width: 50, Height: 30})
}

func TestASpacerOfASetSizeHoldsRoomBetweenItsSiblings(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Overlay().Width(100).Height(20),
		tree.Spacer().ID(2).Width(40),
		tree.Overlay().ID(3).Width(50).Height(20),
	))
	tree.LayOut(screen, measurer{})

	// The row has nothing to spare along it, and the spacer fills it across.
	expectRect(t, tree, 2, m.Rect{X: 100, Width: 40, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 140, Width: 50, Height: 20})
}

func TestChildrenAddedLaterFollowThoseAnElementHas(t *testing.T) {
	tree := newTree()
	list := tree.Vertical(tree.Overlay().ID(1).Height(10)).Width(100).Height(100)
	for id := range gameID(3) {
		list.Children(tree.Overlay().ID(2 + id).Height(10))
	}
	tree.Add(0, list)
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Height: 10})
	expectRect(t, tree, 2, m.Rect{Y: 10, Height: 10})
	expectRect(t, tree, 3, m.Rect{Y: 20, Height: 10})
	expectRect(t, tree, 4, m.Rect{Y: 30, Height: 10})
}

func TestEveryRootOfEveryAddIsPlacedOnTheScreen(t *testing.T) {
	tree := newTree()
	tree.Add(0,
		tree.Overlay().ID(1).Width(10).Height(10),
		tree.Overlay().ID(2).Width(20).Height(20),
	)
	tree.Add(1000, tree.Overlay().ID(3).Width(30).Height(30))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 10})
	expectRect(t, tree, 2, m.Rect{Width: 20, Height: 20})
	expectRect(t, tree, 3, m.Rect{Width: 30, Height: 30})
}

// A child's rectangle shows the left and top padding, and a parent with no set
// size, which is its 1 by 1 child and its padding, the right and bottom with
// them.
func TestPaddingTakesOneToFourValuesOrOneSide(t *testing.T) {
	cases := []struct {
		name         string
		pad          func(element) element
		parent, want m.Rect
	}{
		{"one value", func(given element) element { return given.Padding(3) },
			m.Rect{Width: 7, Height: 7}, m.Rect{X: 3, Y: 3, Width: 1, Height: 1}},
		{"top and bottom, left and right", func(given element) element { return given.Padding(1, 2) },
			m.Rect{Width: 5, Height: 3}, m.Rect{X: 2, Y: 1, Width: 1, Height: 1}},
		{"top, left and right, bottom", func(given element) element { return given.Padding(1, 2, 4) },
			m.Rect{Width: 5, Height: 6}, m.Rect{X: 2, Y: 1, Width: 1, Height: 1}},
		{"top, right, bottom, left", func(given element) element { return given.Padding(1, 2, 4, 8) },
			m.Rect{Width: 11, Height: 6}, m.Rect{X: 8, Y: 1, Width: 1, Height: 1}},
		{"sides", func(given element) element {
			return given.PaddingTop(1).PaddingRight(2).PaddingBottom(4).PaddingLeft(8)
		},
			m.Rect{Width: 11, Height: 6}, m.Rect{X: 8, Y: 1, Width: 1, Height: 1}},
		{"a side over all", func(given element) element { return given.Padding(3).PaddingLeft(5) },
			m.Rect{Width: 9, Height: 7}, m.Rect{X: 5, Y: 3, Width: 1, Height: 1}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.pad(tree.Overlay(tree.Overlay().ID(2).Width(1).Height(1)).ID(1)))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, test.parent)
			expectRect(t, tree, 2, test.want)
		})
	}
}

func TestASetSizeIsTheElementsWhateverItsPadding(t *testing.T) {
	tree := newTree()
	child := tree.Overlay().ID(2).Width(30).Height(30).ShrinkX(0).ShrinkY(0)
	tree.Add(0, tree.Overlay(child).ID(1).Width(10).Height(0).Padding(8))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 10})
	expectRect(t, tree, 2, m.Rect{X: 8, Y: 8, Width: 30, Height: 30})
}

func TestASizeBelowZeroIsZero(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Overlay().ID(1).Width(-10).Height(-1),
		tree.Overlay().ID(2).Padding(-3),
		tree.Overlay().ID(3).Width(5).Height(5),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{})
	expectRect(t, tree, 2, m.Rect{})
	expectRect(t, tree, 3, m.Rect{Width: 5, Height: 5})
}

func TestPaddingBelowZeroIsZeroSideBySide(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(tree.Overlay().ID(2).Width(1).Height(1)).ID(1).Padding(-3, 4, 5, -6))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 5, Height: 6})
	expectRect(t, tree, 2, m.Rect{Width: 1, Height: 1})
}

func TestPaddingOfNoValuesOrMoreThanFourPanics(t *testing.T) {
	tree := newTree()
	expectPanic(t, "one to four", func() { tree.NewElement().Padding() })
	expectPanic(t, "one to four", func() { tree.NewElement().Padding(1, 2, 3, 4, 5) })
}

func TestTheZeroTreeLaysOutAtOnePixelToAUnit(t *testing.T) {
	var zero tree
	expectMeasure(t, &zero, zero.NewElement().Width(10.5).Height(20), screen.Size(), m.Vec2{X: 11, Y: 20})
	zero.Add(0, zero.Horizontal(
		zero.NewElement().ID(1).Width(10.5).Height(20),
		zero.NewElement().ID(2).Width(5).Height(20),
	))
	zero.LayOut(screen, measurer{})

	expectRect(t, &zero, 1, m.Rect{Width: 11, Height: 20})
	expectRect(t, &zero, 2, m.Rect{X: 11, Width: 5, Height: 20})
}

// handHeld hands a measurer to take, and answers a reference to it. It is no part
// of the test that calls it, whose frame would hold the measurer.
//
//go:noinline
func handHeld(take func(*heldValue)) weak.Pointer[heldValue] {
	measurer := &heldValue{}
	take(measurer)
	return weak.Make(measurer)
}

func TestLayOutAndMeasureLetGoOfTheMeasurer(t *testing.T) {
	tree := ui.NewTree[gameID, *heldValue, drawer, material](0)
	tree.Add(0, tree.NewElement())
	cases := map[string]func(*heldValue){
		"LayOut":  func(measurer *heldValue) { tree.LayOut(screen, measurer) },
		"Measure": func(measurer *heldValue) { tree.Measure(tree.NewElement(), screen.Size(), measurer) },
		"Draw": func(measurer *heldValue) {
			tree.Draw(measurer, func(ui.DrawnElement[*heldValue, material]) (drawer, bool) { return drawer{}, true })
		},
	}
	for name, take := range cases {
		reference := handHeld(take)
		runtime.GC()

		if reference.Value() != nil {
			t.Errorf("the tree holds the measurer %s was given", name)
		}
	}
	runtime.KeepAlive(tree)
}

// expectPanic fails t unless call panics with a message holding want.
func expectPanic(t *testing.T, want string, call func()) {
	t.Helper()
	defer func() {
		t.Helper()
		message, _ := recover().(string)
		if !strings.Contains(message, want) {
			t.Errorf("panicked with %q, want a message holding %q", message, want)
		}
	}()
	call()
}
