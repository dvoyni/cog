package ui_test

import (
	"maps"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// v1 had no test of what wrapping does, only of its modifier and its snapshot.

func TestAWrappingHorizontalIsSizedAsOneLineForItsParent(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 2, 40, 10),
		declareBox(tree, 3, 40, 20),
		declareBox(tree, 4, 40, 10),
	).ID(1).Wrap().GapX(10).GapY(5))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 140, Height: 20})
	expectRect(t, tree, 4, m.Rect{X: 100, Width: 40, Height: 10})
}

func TestAWrappingHorizontalBreaksAtItsFinalWidthAndGrowsTaller(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(
			declareBox(tree, 2, 40, 10),
			declareBox(tree, 3, 40, 20),
			declareBox(tree, 4, 40, 10),
		).ID(1).Wrap().GapX(10).GapY(5),
		declareBox(tree, 5, 100, 10),
	).ID(6).Width(100))
	tree.LayOut(screen, measurer{})

	// The first line holds two boxes and their gap, 90 of the 100, and the
	// lines lie GapY apart.
	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 35})
	expectRect(t, tree, 2, m.Rect{Width: 40, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 50, Width: 40, Height: 20})
	expectRect(t, tree, 4, m.Rect{Y: 25, Width: 40, Height: 10})
	expectRect(t, tree, 5, m.Rect{Y: 35, Width: 100, Height: 10})
	expectRect(t, tree, 6, m.Rect{Width: 100, Height: 45})
}

// Its lines never get shorter, so in a vertical too short for it what it lies
// beside gives way.
func TestAWrappingHorizontalsMinimumHeightIsItsLines(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(
			declarePicture(tree, 2, 60, 40),
			declarePicture(tree, 3, 60, 40),
		).ID(1).Wrap().GapY(5),
		declarePicture(tree, 4, 100, 70),
	).Width(100).Height(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 85})
	expectRect(t, tree, 3, m.Rect{Y: 45, Width: 60, Height: 40})
	expectRect(t, tree, 4, m.Rect{Y: 85, Width: 100, Height: 15})
}

// So a parent too narrow for it makes it reflow, down to its widest child's
// minimum and not the sum of them.
func TestAWrappingHorizontalCanBeAsNarrowAsItsWidestChild(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(
			declareWithMinimum(tree, 2, 40, 10),
			declareWithMinimum(tree, 3, 50, 10),
			declareWithMinimum(tree, 4, 20, 10),
		).ID(1).Wrap().GapX(5),
	).Width(30))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 50, Height: 30})
	expectRect(t, tree, 3, m.Rect{Y: 10, Width: 50, Height: 10})
}

// A child too wide for a line has one to itself, is shrunk into it and, as a
// text, grows it taller.
func TestAChildWiderThanItsWrappingHorizontalHasALineToItself(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 2, 30, 20),
		declareWrapped(tree, 3, makeWords(30)),
		declareBox(tree, 4, 30, 20),
		declareBox(tree, 5, 200, 20).ShrinkX(0),
	).ID(1).Wrap().Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Width: 30, Height: 20})
	expectRect(t, tree, 3, m.Rect{Y: 20, Width: 100, Height: 60})
	expectRect(t, tree, 4, m.Rect{Y: 80, Width: 30, Height: 20})
	expectRect(t, tree, 5, m.Rect{Y: 100, Width: 200, Height: 20})
	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 120})
}

func TestEachLineOfAWrappingHorizontalSharesItsOwnRoomAlongIt(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 2, 40, 10).StretchX(1),
		declareBox(tree, 3, 40, 10),
		declareBox(tree, 4, 40, 10).StretchX(1),
	).Wrap().Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Width: 60, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 60, Width: 40, Height: 10})
	expectRect(t, tree, 4, m.Rect{Y: 10, Width: 100, Height: 10})
}

func TestEachLineOfAWrappingHorizontalSpreadsItsChildrenAlongIt(t *testing.T) {
	expectExtents(t, []extentCase{
		{ui.AlignStart, []extent{{0, 40}, {40, 40}, {0, 40}}},
		{ui.AlignCenter, []extent{{10, 40}, {50, 40}, {30, 40}}},
		{ui.AlignEnd, []extent{{20, 40}, {60, 40}, {60, 40}}},
		{ui.AlignStretch, []extent{{0, 40}, {40, 40}, {0, 40}}},
		{ui.AlignSpaceBetween, []extent{{0, 40}, {60, 40}, {0, 40}}},
		{ui.AlignSpaceAround, []extent{{5, 40}, {55, 40}, {30, 40}}},
	}, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Horizontal(
			declareBox(tree, 1, 40, 10),
			declareBox(tree, 2, 40, 10),
			declareBox(tree, 3, 40, 10),
		).Wrap().Width(100).ChildrenAlignmentX(alignment))
	}, extentFromRectX)
}

// Along the main axis AlignStretch splits a line's spare room among its own
// children with no size set.
func TestAlignStretchSplitsTheSpareRoomOfEachLine(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareWithMinimum(tree, 1, 40, 10),
		declareWithMinimum(tree, 2, 40, 10),
		declareWithMinimum(tree, 3, 40, 10),
	).Wrap().Width(100).ChildrenAlignmentX(ui.AlignStretch))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 50, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 50, Width: 50, Height: 10})
	expectRect(t, tree, 3, m.Rect{Y: 10, Width: 100, Height: 10})
}

// A line is as tall as the tallest in it, and lines stack from the start,
// whatever height the element has: the same holds with one line alone.
func TestEachLineOfAWrappingHorizontalAlignsItsChildrenAcrossIt(t *testing.T) {
	// The first line holds the first two, 30 tall, and the second the third; the
	// fourth is the horizontal, 90 tall.
	expectExtents(t, []extentCase{
		{ui.AlignStart, []extent{{0, 10}, {0, 30}, {30, 10}, {0, 90}}},
		{ui.AlignCenter, []extent{{10, 10}, {0, 30}, {30, 10}, {0, 90}}},
		{ui.AlignEnd, []extent{{20, 10}, {0, 30}, {30, 10}, {0, 90}}},
		{ui.AlignStretch, []extent{{0, 30}, {0, 30}, {30, 10}, {0, 90}}},
	}, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Horizontal(
			declareWithMinimum(tree, 1, 40, 10),
			declareBox(tree, 2, 40, 30),
			declareWithMinimum(tree, 3, 40, 10),
		).ID(4).Wrap().Width(100).Height(90).ChildrenAlignmentY(alignment))
	}, extentFromRectY)
}

// A share is of the element's content box, as in any parent, and a line cuts
// what is taller than it.
func TestAShareAcrossALineIsOfTheWrappingHorizontalAndIsCutToTheLine(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 1, 60, 40),
		declareWithMinimum(tree, 2, 40, 0).HeightRel(1),
		declareWithMinimum(tree, 3, 40, 0).HeightRel(0.1),
		declareBox(tree, 4, 60, 40),
	).Wrap().Width(100).Height(200))
	tree.LayOut(screen, measurer{})

	// The shares count while the parent is sized, its height being set: 200
	// makes the first line that tall, and 20 leaves the second to its box.
	expectRect(t, tree, 1, m.Rect{Width: 60, Height: 40})
	expectRect(t, tree, 2, m.Rect{X: 60, Width: 40, Height: 200})
	expectRect(t, tree, 3, m.Rect{Y: 200, Width: 40, Height: 20})
	expectRect(t, tree, 4, m.Rect{X: 40, Y: 200, Width: 60, Height: 40})

	tree.Reset()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 1, 60, 40),
		declareWithMinimum(tree, 2, 40, 0).HeightRel(1),
		declareBox(tree, 3, 100, 10),
	).ID(5).Wrap().Width(100))
	tree.LayOut(screen, measurer{})

	// With no height set the share gives the line nothing: it is of the 50 the
	// two lines are, and the first is 40.
	expectRect(t, tree, 2, m.Rect{X: 60, Width: 40, Height: 40})
	expectRect(t, tree, 5, m.Rect{Width: 100, Height: 50})
}

func TestSharesThatFillALineDoNotWrap(t *testing.T) {
	tree := newTree()
	third := float32(1) / 3
	tree.Add(0, tree.Horizontal(
		tree.NewElement().ID(1).WidthRel(third).Height(10),
		tree.NewElement().ID(2).WidthRel(third).Height(10),
		tree.NewElement().ID(3).WidthRel(third).Height(10),
	).Wrap().Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 34, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 34, Width: 33, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 67, Width: 33, Height: 10})
}

func TestSharesThatFillALongLineDoNotWrap(t *testing.T) {
	const childCount = 30
	tree := newTree()
	row := tree.Horizontal().Wrap().Width(24187).ShrinkX(0)
	for index := range gameID(childCount) {
		row.Children(tree.NewElement().ID(index).WidthRel(1.0 / childCount).Height(10))
	}
	tree.Add(0, row)
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, childCount-1, m.Rect{X: 23381, Width: 806, Height: 10})
}

// It breaks by the sum its own width came from, of lengths that are no whole
// pixels too.
func TestAWrappingHorizontalAsLongAsItsChildrenDoesNotWrap(t *testing.T) {
	const childCount = 200
	tree := newTree()
	tree.SetFloatingPointPosition(true)
	row := tree.Horizontal().Wrap().ShrinkX(0)
	for index := range gameID(childCount) {
		row.Children(declareBox(tree, index, 113.0/3, 10))
	}
	tree.Add(0, row)
	tree.LayOut(screen, measurer{})

	if last, _ := tree.Rect(childCount - 1); last.Y != 0 {
		t.Errorf("the last child lies at %+v, want it in the first line", last)
	}
}

// An empty child has its place and its gap, and one that ignores layout is in
// no line.
func TestWhatTakesAPlaceInALineOfAWrappingHorizontal(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 1, 40, 10),
		element{},
		declareBox(tree, 2, 40, 10).IgnoreLayout().Left(7),
		declareBox(tree, 3, 40, 10),
	).ID(4).Wrap().Width(100).GapX(15).GapY(1))
	tree.LayOut(screen, measurer{})

	// 40, a gap, nothing, a gap and 40 are 110.
	expectRect(t, tree, 2, m.Rect{X: 7, Width: 40, Height: 10})
	expectRect(t, tree, 3, m.Rect{Y: 11, Width: 40, Height: 10})
	expectRect(t, tree, 4, m.Rect{Width: 100, Height: 21})
}

func TestEachLineOfAWrappingHorizontalHasItsOwnBaseline(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareGlyphs(tree, 1, 20, 5),
		declareGlyphs(tree, 2, 20, 15),
		declareGlyphs(tree, 3, 20, 18),
		declareGlyphs(tree, 4, 20, 12),
	).ID(5).Wrap().Width(20).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	// Each line grows to hold its two on one baseline: 30, then 26.
	expectRect(t, tree, 1, m.Rect{Y: 10, Width: 10, Height: 20})
	expectRect(t, tree, 2, m.Rect{X: 10, Width: 10, Height: 20})
	expectRect(t, tree, 3, m.Rect{Y: 30, Width: 10, Height: 20})
	expectRect(t, tree, 4, m.Rect{X: 10, Y: 36, Width: 10, Height: 20})
	expectRect(t, tree, 5, m.Rect{Width: 20, Height: 56})
}

// Its baseline, as its parent sees it, is its first line's: the one that line's
// children share, or its first child's where it lies in that line.
func TestAWrappingHorizontalsBaselineIsItsFirstLines(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Horizontal(declareGlyphs(tree, 1, 20, 5), declareGlyphs(tree, 2, 20, 18)).
			Wrap().Width(10),
		declareGlyphs(tree, 3, 20, 15),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.Add(0, tree.Horizontal(
		tree.Horizontal(declareGlyphs(tree, 4, 20, 5), declareBox(tree, 0, 10, 30), declareGlyphs(tree, 0, 20, 18)).
			Wrap().Width(20).Height(80).ChildrenAlignmentY(ui.AlignEnd),
		declareGlyphs(tree, 5, 20, 18),
	).ChildrenAlignmentY(ui.AlignBaseline).Top(100))
	tree.Add(0, tree.Horizontal(
		tree.Horizontal(declareGlyphs(tree, 0, 20, 5), declareGlyphs(tree, 6, 20, 15), declareGlyphs(tree, 0, 20, 19)).
			Wrap().Width(20).ChildrenAlignmentY(ui.AlignBaseline),
		declareGlyphs(tree, 7, 20, 18),
	).ChildrenAlignmentY(ui.AlignBaseline).Top(200))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Y: 10, Width: 10, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 10, Width: 10, Height: 20})
	// The first child lies at the end of a line 30 tall, not of the row's 80,
	// so its baseline is 15 down.
	expectRect(t, tree, 4, m.Rect{Y: 113, Width: 10, Height: 20})
	expectRect(t, tree, 5, m.Rect{X: 20, Y: 100, Width: 10, Height: 20})
	// The first line shares a baseline 15 down, whatever the second's is, so it
	// lies 3 below a neighbour's, 18 down.
	expectRect(t, tree, 6, m.Rect{X: 10, Y: 203, Width: 10, Height: 20})
	expectRect(t, tree, 7, m.Rect{X: 20, Y: 200, Width: 10, Height: 20})
}

// A child's own height is known before the widths. A share that did not count
// while the element was sized is not, since its line may cut it.
func TestARatioInAWrappingHorizontalTakesNoWidthFromAShareItsLineMayCut(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.Horizontal(
			declareBox(tree, 1, 10, 30),
			declareImage(tree, 2, 20, 20).HeightRel(1),
			declareImage(tree, 3, 20, 20).Height(10),
		).Wrap().Top(0).Bottom(0),
	).Width(100).Height(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 10, Width: 20, Height: 30})
	expectRect(t, tree, 3, m.Rect{X: 30, Width: 10, Height: 10})
}

// No line's height is known before the widths, so a ratio takes no width from
// stretching across one, as it would across a horizontal of a set height.
func TestAWrappingHorizontalStretchesNothingToAHeightKnownBeforeWidths(t *testing.T) {
	tree := newTree()
	for row, wraps := range []bool{false, true} {
		horizontal := tree.Horizontal(declareImage(tree, gameID(row+1), 20, 20)).
			Height(100).ChildrenAlignmentY(ui.AlignStretch)
		if wraps {
			horizontal.Wrap()
		}
		tree.Add(0, horizontal.Top(float32(row)*100))
	}
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 100})
	expectRect(t, tree, 2, m.Rect{Y: 100, Width: 20, Height: 20})
}

func TestMeasureCountsTheLinesOfAWrappingHorizontal(t *testing.T) {
	tree := newTree()
	row := tree.Horizontal(
		declareBox(tree, 1, 40, 10),
		declareBox(tree, 2, 40, 10),
		declareBox(tree, 3, 40, 10),
	).ID(4).Wrap()

	expectMeasure(t, tree, row, m.Vec2{X: 90, Y: 600}, m.Vec2{X: 90, Y: 20})

	// What it broke into on one screen is not carried to the next.
	tree.Add(0, row)
	tree.LayOut(m.Rect{Width: 50, Height: 600}, measurer{})
	expectRect(t, tree, 4, m.Rect{Width: 50, Height: 30})

	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 4, m.Rect{Width: 120, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 80, Width: 40, Height: 10})
}

func TestAWrappingVerticalOfASetHeightBreaksIntoColumns(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Vertical(
			declareBox(tree, 2, 10, 40),
			declareBox(tree, 3, 30, 40),
			declareBox(tree, 4, 20, 40),
		).ID(1).Wrap().Height(100).GapY(10).GapX(5),
		declareBox(tree, 5, 10, 10),
	).ID(6))
	tree.LayOut(screen, measurer{})

	// Two columns, 30 and 20 wide, GapX apart.
	expectRect(t, tree, 1, m.Rect{Width: 55, Height: 100})
	expectRect(t, tree, 2, m.Rect{Width: 10, Height: 40})
	expectRect(t, tree, 3, m.Rect{Y: 50, Width: 30, Height: 40})
	expectRect(t, tree, 4, m.Rect{X: 35, Width: 20, Height: 40})
	expectRect(t, tree, 5, m.Rect{X: 55, Width: 10, Height: 10})
	expectRect(t, tree, 6, m.Rect{Width: 65, Height: 100})
}

// A height set is one that is a number before layout: the element's own, or a
// share of one. Any other vertical stays in one column, and lays out as one
// that does not wrap.
func TestAVerticalWrapsOnlyAtAHeightSetOnIt(t *testing.T) {
	cases := []struct {
		name  string
		set   func(vertical element)
		wraps bool
	}{
		{"a height", func(vertical element) { vertical.Height(100) }, true},
		{"a share of a set height", func(vertical element) { vertical.HeightRel(1) }, true},
		{"a height within a maximum", func(vertical element) { vertical.Height(300).MaxHeight(100) }, true},
		{"a maximum alone", func(vertical element) { vertical.MaxHeight(100) }, false},
		{"two edges", func(vertical element) { vertical.Top(0).Bottom(0) }, false},
		{"stretching", func(vertical element) { vertical.StretchY(1) }, false},
		{"a minimum", func(vertical element) { vertical.MinHeight(100) }, false},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			vertical := tree.Vertical(
				declareBox(tree, 1, 10, 60),
				declareWithMinimum(tree, 2, 10, 10).Height(60),
				declareWithMinimum(tree, 3, 10, 10),
			).Wrap().Width(50).ChildrenAlignmentX(ui.AlignStretch)
			test.set(vertical)
			tree.Add(0, tree.Overlay(vertical).Height(100))
			tree.LayOut(screen, measurer{})

			second, _ := tree.Rect(2)
			third, _ := tree.Rect(3)
			if wrapped := second.X > 0; wrapped != test.wraps {
				t.Errorf("the second child lies at %+v: wrapped %v, want %v", second, wrapped, test.wraps)
			}
			// A column is as wide as what is in it, and one column the whole
			// width of a vertical that does not wrap.
			wantWidth := float32(50)
			if test.wraps {
				wantWidth = 10
			}
			if third.Width != wantWidth {
				t.Errorf("the stretched child is %v wide, want %v", third.Width, wantWidth)
			}
		})
	}
}

func TestEachColumnOfAWrappingVerticalStretchesAndAlignsItsOwnChildren(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareBox(tree, 1, 30, 40),
		declareWithMinimum(tree, 2, 10, 10).Height(40).StretchY(1),
		declareBox(tree, 3, 20, 40),
		declareWithMinimum(tree, 4, 10, 10).Height(40),
	).ID(5).Wrap().Height(100).ChildrenAlignmentX(ui.AlignStretch).ChildrenAlignmentY(ui.AlignEnd))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 30, Height: 40})
	expectRect(t, tree, 2, m.Rect{Y: 40, Width: 30, Height: 60})
	expectRect(t, tree, 3, m.Rect{X: 30, Y: 20, Width: 20, Height: 40})
	expectRect(t, tree, 4, m.Rect{X: 30, Y: 60, Width: 20, Height: 40})
	expectRect(t, tree, 5, m.Rect{Width: 50, Height: 100})
}

// The columns are broken by the heights its children would have with nothing
// wrapped, padding and gaps as they will be.
func TestAWrappingVerticalBreaksByHeightsWithNothingWrapped(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(declareBox(tree, 0, 10, 15), declareBox(tree, 0, 10, 25)).ID(1),
		tree.Vertical(declareBox(tree, 0, 10, 10), declareBox(tree, 0, 10, 10)).ID(2).GapY(5),
		declareImage(tree, 3, 40, 20).Width(20),
		tree.NewElement().ID(4).Width(20).HeightRel(0.5),
		tree.Horizontal(declareWrapped(tree, 0, "word word")).ID(5),
	).Wrap().Height(100).PaddingRel(0.1, 0).GapYRel(0.0625))
	tree.LayOut(screen, measurer{})

	// A content box 80 tall with gaps of 5: 25, 25 and 10 fill 70; then 40,
	// and a line of text 20 tall after it makes 65.
	expectRect(t, tree, 1, m.Rect{Y: 10, Width: 20, Height: 25})
	expectRect(t, tree, 2, m.Rect{Y: 40, Width: 10, Height: 25})
	expectRect(t, tree, 3, m.Rect{Y: 70, Width: 20, Height: 10})
	expectRect(t, tree, 4, m.Rect{X: 20, Y: 10, Width: 20, Height: 40})
	expectRect(t, tree, 5, m.Rect{X: 20, Y: 55, Width: 90, Height: 20})
}

// The columns are not broken again: a text that narrows and grows taller can
// run past the bottom.
func TestAWrappingVerticalsColumnsAreNotBrokenAgain(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareWrapped(tree, 1, makeWords(20)),
		declareWrapped(tree, 2, makeWords(20)),
	).ID(3).Wrap().Height(50).Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 40})
	expectRect(t, tree, 2, m.Rect{Y: 40, Width: 100, Height: 40})
	expectRect(t, tree, 3, m.Rect{Width: 100, Height: 50})
}

func TestAWrappingVerticalBreaksAtAShareOfWhatRelativePaddingLeaves(t *testing.T) {
	tree := newTree()
	column := tree.Vertical(declareBoxes(tree, 4, 20, 50)...).Wrap().HeightRel(1)
	tree.Add(0, tree.Overlay(column).Height(200).PaddingRel(0.25, 0))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Y: 100, Width: 20, Height: 50})
	expectRect(t, tree, 3, m.Rect{X: 20, Y: 50, Width: 20, Height: 50})
	expectRect(t, tree, 4, m.Rect{X: 20, Y: 100, Width: 20, Height: 50})
}

// Columns too wide together lose width by their room above their minimums, and
// are made whole together.
func TestAWrappingVerticalTooNarrowNarrowsItsColumns(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareWithMinimum(tree, 1, 10, 0).Width(40).Height(60),
		declareWithMinimum(tree, 2, 20, 0).Width(80).Height(60),
		declareWithMinimum(tree, 3, 30, 0).Width(30).Height(60),
	).ID(4).Wrap().Height(100).Width(101).GapX(5))
	tree.LayOut(screen, measurer{})

	// Columns of 40, 80 and 30 are to fit 91 beside their gaps: the third has
	// no room above its minimum, and the others give by theirs, 30 and 60.
	expectRect(t, tree, 4, m.Rect{Width: 101, Height: 100})
	expectRect(t, tree, 1, m.Rect{Width: 20, Height: 60})
	expectRect(t, tree, 2, m.Rect{X: 25, Width: 41, Height: 60})
	expectRect(t, tree, 3, m.Rect{X: 71, Width: 30, Height: 60})
}

// A wrapping vertical can be as short as its tallest column allows, and its
// columns then shrink their children.
func TestAWrappingVerticalShrinksTheChildrenOfEachColumnToItsFinalHeight(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Vertical(
			declareWithMinimum(tree, 1, 10, 5).Height(50),
			declareWithMinimum(tree, 2, 10, 5).Height(50),
			declareWithMinimum(tree, 3, 10, 30).Height(100),
		).ID(4).Wrap().Height(100),
	).Height(40))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 4, m.Rect{Width: 20, Height: 40})
	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 20})
	expectRect(t, tree, 2, m.Rect{Y: 20, Width: 10, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 10, Width: 10, Height: 40})
}

// Breaking columns asks a visual nothing it is not asked anyway: neither its
// height at a width nor its baseline is asked before the widths are final.
func TestBreakingColumnsAsksAVisualNothingMore(t *testing.T) {
	tree := newTree()
	declareNamedText := func(name string) element {
		return tree.Visual(textVisual{}, textParams{name: name, text: makeWords(30), wraps: true})
	}
	tree.Add(0, tree.Vertical(
		tree.Horizontal(declareNamedText("first"), declareNamedText("second")).
			ChildrenAlignmentY(ui.AlignBaseline),
		declareNamedText("alone"),
	).Wrap().Height(100))
	callCounts := map[sizeCall]int{}
	tree.LayOut(screen, measurer{callCounts: callCounts})

	want := map[sizeCall]int{{"first", "Baseline"}: 1, {"second", "Baseline"}: 1}
	for _, name := range []string{"first", "second", "alone"} {
		for _, call := range []string{"DefaultSize", "MinimumSize", "HeightForWidth"} {
			want[sizeCall{name, call}] = 1
		}
	}
	if !maps.Equal(callCounts, want) {
		t.Errorf("the calls were %v, want %v", callCounts, want)
	}
}

// A baseline is asked at the final width: the text is shrunk to two lines, which
// centred in its height of 66 put its first baseline 28 down, not 38.
func TestABaselineInAColumnIsAskedAtTheFinalWidth(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(
			declareWrapped(tree, 1, makeWords(20)).Height(66),
			declareGlyphs(tree, 2, 20, 15),
		).Width(110).ChildrenAlignmentY(ui.AlignBaseline),
	).Wrap().Height(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 66})
	expectRect(t, tree, 2, m.Rect{X: 100, Y: 13, Width: 10, Height: 20})
}

// A wrapping horizontal counts as one line while a column is broken, and its
// own lines afterwards leave the columns as they are.
func TestAWrappingHorizontalInAColumnCountsAsOneLine(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(
			declareWithMinimum(tree, 1, 40, 20),
			declareWithMinimum(tree, 2, 40, 20),
		).ID(3).Wrap(),
		declareWithMinimum(tree, 4, 10, 30),
	).Wrap().Height(50).Width(40))

	for range 2 {
		tree.LayOut(screen, measurer{})

		expectRect(t, tree, 3, m.Rect{Width: 40, Height: 40})
		expectRect(t, tree, 2, m.Rect{Y: 20, Width: 40, Height: 20})
		expectRect(t, tree, 4, m.Rect{Y: 40, Width: 10, Height: 30})
	}
}

// What an element broke into on one layout is not carried to the next, where it
// may wrap otherwise or not at all.
func TestAWrappingVerticalIsBrokenAnewByEachLayout(t *testing.T) {
	tree := newTree()
	vertical := tree.Vertical(
		declareBox(tree, 1, 10, 60),
		declareBox(tree, 2, 20, 60),
	).ID(3).Wrap().HeightRel(1)

	expectMeasure(t, tree, vertical, m.Vec2{X: 800, Y: 100}, m.Vec2{X: 30, Y: 100})

	tree.Add(0, tree.Overlay(vertical))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 3, m.Rect{Width: 20, Height: 120})
	expectRect(t, tree, 2, m.Rect{Y: 60, Width: 20, Height: 60})
}

// Wrap does nothing for an element that is neither a horizontal nor a vertical.
func TestAnOverlayAndAGridDoNotWrap(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		declareBox(tree, 1, 40, 10),
		declareBox(tree, 2, 40, 10),
		tree.NewElement().ID(7).StretchX(1).StretchY(1),
	).ID(3).Wrap().Width(50).Height(50))
	tree.Add(0, tree.Grid(
		declareBox(tree, 4, 40, 10),
		declareBox(tree, 5, 40, 10),
		declareBox(tree, 6, 40, 10),
	).Columns(2).Wrap().Width(100).Height(20).Top(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Width: 40, Height: 10})
	expectRect(t, tree, 3, m.Rect{Width: 50, Height: 50})
	expectRect(t, tree, 7, m.Rect{Width: 50, Height: 50})
	expectRect(t, tree, 5, m.Rect{X: 50, Y: 100, Width: 40, Height: 10})
	expectRect(t, tree, 6, m.Rect{Y: 110, Width: 40, Height: 10})
}

func TestAWrappingHorizontalInACellBreaksAtTheCellsWidth(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		tree.Horizontal(
			declareWithMinimum(tree, 1, 40, 10),
			declareWithMinimum(tree, 2, 40, 10),
			declareWithMinimum(tree, 3, 40, 10),
		).ID(4).Wrap(),
		declareBox(tree, 5, 10, 10),
	).Columns(1).Width(90))
	tree.LayOut(screen, measurer{})

	// The column narrows from the row's one line of 120, and the grid's row
	// grows to hold its two.
	expectRect(t, tree, 4, m.Rect{Width: 90, Height: 20})
	expectRect(t, tree, 3, m.Rect{Y: 10, Width: 40, Height: 10})
	expectRect(t, tree, 5, m.Rect{Y: 20, Width: 10, Height: 10})
}

// A cell's height is not a set one, so a share of it wraps nothing, even in a
// grid of a set height.
func TestAShareOfACellWrapsNoVertical(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		tree.Vertical(declareBox(tree, 1, 10, 60), declareBox(tree, 2, 10, 60)).Wrap().HeightRel(1),
	).Columns(1).Width(30).Height(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Y: 50, Width: 10, Height: 50})
}

// A grid goes into a line as any child does, and into a column by the height of
// its rows with their gaps.
func TestAGridInAWrappingElement(t *testing.T) {
	declareGrid := func(tree *tree, id gameID) element {
		return tree.Grid(declareBox(tree, 0, 20, 20), declareBox(tree, 0, 20, 20)).ID(id).Columns(1).GapY(5)
	}
	tree := newTree()
	tree.Add(0, tree.Vertical(declareGrid(tree, 1), declareBox(tree, 2, 10, 20)).Wrap().Height(60))
	tree.Add(0, tree.Horizontal(declareGrid(tree, 3), declareBox(tree, 4, 40, 10)).Wrap().Width(50).Top(100))
	tree.LayOut(screen, measurer{})

	// The grid is 45 tall, and 20 more do not fit its column of 60.
	expectRect(t, tree, 1, m.Rect{Width: 20, Height: 45})
	expectRect(t, tree, 2, m.Rect{X: 20, Width: 10, Height: 20})
	expectRect(t, tree, 3, m.Rect{Y: 100, Width: 20, Height: 45})
	expectRect(t, tree, 4, m.Rect{Y: 145, Width: 40, Height: 10})
}

// A line is no element and cuts nothing: what sticks out of its column and fits
// the vertical has no clip, and what a line too many puts outside the element
// does.
func TestALineClipsNothingAndItsElementDoes(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareBox(tree, 1, 40, 30).ShrinkX(0),
		declareWithMinimum(tree, 2, 0, 0).Width(80).Height(30),
	).Wrap().Height(40).Width(100))
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 3, 40, 10),
		declareBox(tree, 4, 40, 10),
	).Wrap().Width(40).Height(10).Top(100))
	tree.LayOut(screen, measurer{})

	// The columns of 40 and 80 narrow into 33 and 67.
	expectRect(t, tree, 1, m.Rect{Width: 40, Height: 30})
	expectRect(t, tree, 2, m.Rect{X: 33, Width: 67, Height: 30})
	expectNoClip(t, tree, 1)
	expectNoClip(t, tree, 3)
	expectClip(t, tree, 4, m.Rect{Y: 100, Width: 40, Height: 10})
}
