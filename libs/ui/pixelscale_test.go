package ui_test

import (
	"math"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// newTreeAt answers a tree whose screen has pixelsPerUnit framebuffer pixels to
// a unit.
func newTreeAt(pixelsPerUnit float32) *tree {
	tree := newTree()
	tree.SetPixelsPerUnit(pixelsPerUnit)
	return tree
}

// At 150% a length of 7 is 10.5 pixels, so 11: for a size, a limit, padding, a
// gap, an edge and a pivot alike.
func TestWhatTheAuthorSetsIsRoundedUpToWholePixels(t *testing.T) {
	const seven = 11 / 1.5
	tree := newTreeAt(1.5)
	tree.Add(0, tree.Horizontal(
		tree.NewElement().ID(2).Width(7).Height(7),
		tree.NewElement().ID(3).MinWidth(7).MinHeight(7),
		tree.NewElement().ID(4).Width(100).MaxWidth(7).Height(7),
	).ID(1).Padding(7).GapX(7))
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(5).Width(20).Height(20).Left(7).PivotLeft(2).Top(7),
	).Width(100).Height(100).Top(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: seven, Y: seven, Width: seven, Height: seven})
	expectRect(t, tree, 3, m.Rect{X: 33 / 1.5, Y: seven, Width: seven, Height: seven})
	expectRect(t, tree, 4, m.Rect{X: 55 / 1.5, Y: seven, Width: seven, Height: seven})
	expectRect(t, tree, 1, m.Rect{Width: 77 / 1.5, Height: 33 / 1.5})
	// 11 pixels in, and the pivot's 3 back out, from 150 down.
	expectRect(t, tree, 5, m.Rect{X: 8 / 1.5, Y: 161 / 1.5, Width: 20, Height: 20})
}

// A share rounds up, as what the author sets does.
func TestAShareIsRoundedUpToAWholePixel(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(1).WidthRel(0.333).HeightRel(0.333),
	).Width(100).Height(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 50 / 1.5, Height: 50 / 1.5})
}

// The row's 101 units are 151.5 pixels, so 152, which its three children split
// into 51, 51 and 50.
func TestAGivenRoomSplitsIntoWholePixelsThatAddUpToIt(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Add(0, tree.Horizontal(
		tree.NewElement().ID(2).StretchX(1),
		tree.NewElement().ID(3).StretchX(1),
		tree.NewElement().ID(4).StretchX(1),
	).ID(1).Width(101).Height(10).ChildrenAlignmentY(ui.AlignStretch))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 152 / 1.5, Height: 10})
	expectRect(t, tree, 2, m.Rect{Width: 34, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 34, Width: 34, Height: 10})
	expectRect(t, tree, 4, m.Rect{X: 68, Width: 50 / 1.5, Height: 10})
}

// A pixel is half a unit here, so what is centred lies on half units and no
// finer: 15 of the 30 pixels spare, and then 7 of 15.
func TestACentringOffsetRoundsDownToAWholePixel(t *testing.T) {
	tree := newTreeAt(2)
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(1).Width(10).Height(10),
	).Width(25).Height(17.5).ChildrenAlignmentX(ui.AlignCenter).ChildrenAlignmentY(ui.AlignCenter))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 7.5, Y: 3.5, Width: 10, Height: 10})
}

// v1's TestProcessSnapsRectEdgesToDevicePixels. v1 rounded each edge to the
// nearest pixel after layout, giving edges at 44 and 106; here 41 is 61.5
// pixels, so 62, and the centring offset rounds down, giving 44 and 106 from the
// other end.
func TestACentredRootAndItsChildLieOnWholePixels(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(2).Top(10).Width(10).Height(20),
	).ID(1).LeftRel(0.5).TopRel(0.5).PivotLeftRel(0.5).PivotTopRel(0.5).Width(41).Height(41))
	tree.LayOut(m.Rect{Width: 100, Height: 100}, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 44 / 1.5, Y: 44 / 1.5, Width: 62 / 1.5, Height: 62 / 1.5})
	expectRect(t, tree, 2, m.Rect{X: 44 / 1.5, Y: 59 / 1.5, Width: 10, Height: 20})
}

// v1 snapped 29.5 to 30 at one pixel to a unit. Here the offset rounds down.
func TestAPlaceBetweenTwoPixelsRoundsDown(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.NewElement().ID(1).LeftRel(0.5).PivotLeftRel(0.5).Width(41).Height(10))
	tree.LayOut(m.Rect{Width: 100, Height: 100}, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 29, Width: 41, Height: 10})
}

// v1's TestProcessLeavesRectsUnsnappedWithoutPixelScale, and the rest of what
// whole pixels round.
func TestFloatingPointPositionTurnsWholePixelsOff(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.SetFloatingPointPosition(true)
	tree.Add(0, tree.NewElement().ID(1).LeftRel(0.5).PivotLeftRel(0.5).Width(41).Height(10.25))
	tree.Add(0, tree.Horizontal(
		tree.NewElement().ID(2).StretchX(1),
		tree.NewElement().ID(3).StretchX(1),
		tree.NewElement().ID(4).WidthRel(0.25),
	).Width(100).Height(7).Padding(0.5).Top(20).ChildrenAlignmentY(ui.AlignStretch))
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(5).Width(10).Height(10),
	).Width(25).Height(17).Top(40).ChildrenAlignmentX(ui.AlignCenter).ChildrenAlignmentY(ui.AlignCenter))
	tree.LayOut(m.Rect{Width: 100.5, Height: 100}, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 29.75, Width: 41, Height: 10.25})
	expectRect(t, tree, 2, m.Rect{X: 0.5, Y: 20.5, Width: 37.125, Height: 6})
	expectRect(t, tree, 3, m.Rect{X: 37.625, Y: 20.5, Width: 37.125, Height: 6})
	expectRect(t, tree, 4, m.Rect{X: 74.75, Y: 20.5, Width: 24.75, Height: 6})
	expectRect(t, tree, 5, m.Rect{X: 7.5, Y: 43.5, Width: 10, Height: 10})
}

// Pixels count from the screen's top left, wherever that lies.
func TestPixelsCountFromTheScreensTopLeft(t *testing.T) {
	tree := newTreeAt(2)
	tree.Add(0, tree.NewElement().ID(1).Left(3.2).Width(10).Height(10))
	tree.LayOut(m.Rect{X: 0.25, Y: 0.75, Width: 100, Height: 100}, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 3.75, Y: 0.75, Width: 10, Height: 10})
}

// A screen of part of a pixel more than whole ones is laid out as the whole
// ones, so that what it gives splits into whole pixels. One that arithmetic left
// a hair short of a whole pixel keeps it.
func TestAScreensSizeIsItsWholePixels(t *testing.T) {
	cases := []struct {
		name                       string
		pixelsPerUnit, width, want float32
	}{
		{"half a pixel more", 1, 100.5, 100},
		{"half a pixel more at 150%", 1.5, 101, 151 / 1.5},
		{"a hair short", 1.5, 853.333, 1280 / 1.5},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTreeAt(test.pixelsPerUnit)
			tree.Add(0, tree.NewElement().ID(1).StretchX(1).Height(10))
			tree.LayOut(m.Rect{Width: test.width, Height: 100}, measurer{})

			expectRect(t, tree, 1, m.Rect{Width: test.want, Height: 10})
		})
	}
}

func TestAnElementStaysOnTheScreensWholePixels(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Add(0, tree.NewElement().ID(1).Left(200).Width(7).Height(10).StayOnScreen())
	tree.LayOut(m.Rect{Width: 101, Height: 100}, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 140 / 1.5, Width: 11 / 1.5, Height: 10})
}

// Three thirds of a row fill it to its end, and sums of shares of pixels that
// are not whole can come out a hair past it.
func TestWhatFitsToTheLastPixelHasNoClip(t *testing.T) {
	for _, floating := range []bool{false, true} {
		tree := newTreeAt(1.1)
		tree.SetFloatingPointPosition(floating)
		tree.Add(0, tree.Overlay(
			tree.Horizontal(
				tree.NewElement().ID(1).StretchX(1).StretchY(1),
				tree.NewElement().ID(2).StretchX(1).StretchY(1),
				tree.NewElement().ID(3).StretchX(1).StretchY(1),
			).Width(100).Height(10.3).Left(0.7),
		).Width(200).Height(20))
		tree.LayOut(screen, measurer{})

		for id := range gameID(3) {
			expectNoClip(t, tree, 1+id)
		}
	}
}

func TestTheScreensPixelsHoldAfterAResetAndZeroOfThemIsOne(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Reset()
	tree.Add(0, tree.NewElement().ID(1).Width(7).Height(7))
	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 1, m.Rect{Width: 11 / 1.5, Height: 11 / 1.5})

	tree.SetPixelsPerUnit(0)
	// What was laid out stays where it was until it is laid out again.
	expectRect(t, tree, 1, m.Rect{Width: 11 / 1.5, Height: 11 / 1.5})
	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 1, m.Rect{Width: 7, Height: 7})
}

func TestPixelsPerUnitThatAreNoNumberAboveZeroPanic(t *testing.T) {
	tree := newTree()
	expectPanic(t, "-1 pixels", func() { tree.SetPixelsPerUnit(-1) })
	expectPanic(t, "NaN pixels", func() { tree.SetPixelsPerUnit(float32(math.NaN())) })
	expectPanic(t, "+Inf pixels", func() { tree.SetPixelsPerUnit(float32(math.Inf(1))) })
}
