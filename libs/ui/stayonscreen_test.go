package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// smallScreen is the screen v1's tests of StayOnScreen lay out on.
var smallScreen = m.Rect{Width: 100, Height: 50}

// v1's TestStayOnScreenClampsOverflowBackInsideViewport.
func TestStayOnScreenSlidesAnElementBackInside(t *testing.T) {
	cases := []struct {
		name      string
		left, top float32
		want      m.Rect
	}{
		{"past the left edge", -30, 0, m.Rect{Width: 40, Height: 20}},
		{"past the right edge", 90, 0, m.Rect{X: 60, Width: 40, Height: 20}},
		{"past the top edge", 0, -5, m.Rect{Width: 40, Height: 20}},
		{"past the bottom edge", 0, 95, m.Rect{Y: 30, Width: 40, Height: 20}},
		{"already inside", 10, 10, m.Rect{X: 10, Y: 10, Width: 40, Height: 20}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, tree.NewElement().ID(1).Width(40).Height(20).
				Left(test.left).Top(test.top).StayOnScreen())
			tree.LayOut(smallScreen, measurer{})

			expectRect(t, tree, 1, test.want)
		})
	}
}

// v1's TestStayOnScreenPinsStartEdgeWhenLargerThanViewport.
func TestAnElementLargerThanTheScreenStaysAtItsStart(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.NewElement().ID(1).Left(30).Top(10).Width(160).Height(80).StayOnScreen())
	tree.LayOut(smallScreen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 160, Height: 80})
}

// v1's TestStayOnScreenShiftsDescendantsWithIt.
func TestWhatIsInsideMovesWithAnElementThatStaysOnScreen(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(2).Left(5).Top(5).Width(10).Height(10),
	).ID(1).Left(-30).Width(40).Height(20).StayOnScreen())
	tree.LayOut(smallScreen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 40, Height: 20})
	expectRect(t, tree, 2, m.Rect{X: 5, Y: 5, Width: 10, Height: 10})
}

// v1's TestStayOnScreenImpliesIgnoreLayout: a column neither grows for it nor
// gives it a place under its sibling, where it would be inside the screen and
// never slid.
func TestStayOnScreenTakesAnElementOutOfLayout(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.NewElement().ID(2).Width(20).Height(10),
		tree.NewElement().ID(3).Width(20).Height(10).Top(-40).StayOnScreen(),
	).ID(1))
	tree.LayOut(smallScreen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 20, Height: 10})
	expectRect(t, tree, 2, m.Rect{Width: 20, Height: 10})
	expectRect(t, tree, 3, m.Rect{Width: 20, Height: 10})
}

// It is the screen an element stays on, wherever that starts, and not its
// parent.
func TestAnElementStaysOnTheScreenAndNotInItsParent(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(2).Width(40).Height(10).Left(-15).StayOnScreen(),
		tree.NewElement().ID(3).Width(40).Height(10).Left(500).Top(500).StayOnScreen(),
	).Width(20).Height(20).Left(10).Top(5))
	tree.LayOut(m.Rect{X: 100, Y: 200, Width: 100, Height: 50}, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 100, Y: 205, Width: 40, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 160, Y: 240, Width: 40, Height: 10})
}

// A tooltip is centred under its anchor however wide it is, which near a side
// of the screen puts it off it.
func TestATooltipCentredOffTheScreenIsSlidBackOntoIt(t *testing.T) {
	tree := newTree()
	tooltip := func(id gameID) element {
		return tree.NewElement().ID(id).Width(60).Height(10).
			TopRel(1).AlignX(ui.AlignCenter).StayOnScreen()
	}
	tree.Add(0, ui.WithFloating(tree.NewElement().Width(20).Height(10), tooltip(1)))
	tree.Add(0, ui.WithFloating(tree.NewElement().Width(20).Height(10).Left(40), tooltip(2)))
	tree.Add(0, ui.WithFloating(tree.NewElement().Width(20).Height(10).Left(80).Top(40), tooltip(3)))
	tree.LayOut(smallScreen, measurer{})

	expectRect(t, tree, 1, m.Rect{Y: 10, Width: 60, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 20, Y: 10, Width: 60, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 40, Y: 40, Width: 60, Height: 10})
}
