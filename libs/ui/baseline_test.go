package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// declareGlyphs declares an element with id that shows a line of text of a
// size, whose baseline lies ascent below its top.
func declareGlyphs(tree *tree, id gameID, height, ascent float32) element {
	return tree.Visual(glyphVisual{}, glyphParams{width: 10, height: height, ascent: ascent}).ID(id)
}

// v1's TestProcessAlignsRowChildrenOnTheirBaselines.
func TestARowSitsItsChildrenOnOneBaselineThroughTheirColumns(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Vertical(declareGlyphs(tree, 2, 18, 14)).PaddingTop(2),
		tree.Vertical(declareGlyphs(tree, 3, 24, 19)),
	).ID(1).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Y: 5, Width: 10, Height: 18})
	expectRect(t, tree, 3, m.Rect{X: 10, Width: 10, Height: 24})
	expectRect(t, tree, 1, m.Rect{Width: 20, Height: 24})
}

// v1's TestProcessGrowsARowToHoldChildrenOnOneBaseline, whose child without a
// baseline v1 put at the top: it is centred here.
func TestARowGrowsToHoldChildrenOnOneBaselineAndCentresOneWithNone(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareGlyphs(tree, 2, 20, 5),
		declareGlyphs(tree, 3, 20, 15),
		declarePicture(tree, 4, 10, 10),
	).ID(1).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 10, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 10, Width: 10, Height: 20})
	expectRect(t, tree, 4, m.Rect{X: 20, Y: 10, Width: 10, Height: 10})
	expectRect(t, tree, 1, m.Rect{Width: 30, Height: 30})
}

// A row's baseline is the one it sits its children on, and where it sits none,
// its first child's, wherever that child lies across it.
func TestARowsOwnBaselineIsItsSharedOneOrItsFirstChilds(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Horizontal(declareGlyphs(tree, 2, 20, 5), declareGlyphs(tree, 3, 30, 25)).
			ChildrenAlignmentY(ui.AlignBaseline),
		declareGlyphs(tree, 4, 20, 10),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.Add(0, tree.Horizontal(
		tree.Horizontal(declareGlyphs(tree, 5, 20, 5)).Height(40).ChildrenAlignmentY(ui.AlignEnd),
		declareGlyphs(tree, 6, 20, 10),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Y: 20, Width: 10, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 10, Width: 10, Height: 30})
	expectRect(t, tree, 4, m.Rect{X: 20, Y: 15, Width: 10, Height: 20})
	expectRect(t, tree, 5, m.Rect{Y: 20, Width: 10, Height: 20})
	expectRect(t, tree, 6, m.Rect{X: 10, Y: 15, Width: 10, Height: 20})
}

// A row that sits none of its children on a baseline has its first child's alone,
// so one whose first child has none has none, and is centred.
func TestARowWhoseFirstChildHasNoBaselineHasNone(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Horizontal(declareBox(tree, 0, 10, 10), declareGlyphs(tree, 2, 20, 5)).ID(1),
		declareGlyphs(tree, 3, 50, 40),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Y: 15, Width: 20, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 20, Width: 10, Height: 50})
}

// A baseline is told the content box's width and height, and lies below the top
// padding: wrapped text centred in a set height has a lower first line.
func TestABaselineIsOfTheContentBoxBelowThePadding(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareWrapped(tree, 2, makeWords(20)).Width(104).Height(66).Padding(3, 2),
		declareGlyphs(tree, 3, 20, 15),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	// Two lines in a content box 60 tall put the first line's baseline 25
	// below its top, and the padding 3 above that.
	expectRect(t, tree, 2, m.Rect{Width: 104, Height: 66})
	expectRect(t, tree, 3, m.Rect{X: 104, Y: 13, Width: 10, Height: 20})
}

// A child sets itself on the baseline over its row's alignment, and one that
// fills its row across does not sit on one.
func TestAChildsOwnAlignmentAndStretchDecideWhetherItSitsOnTheBaseline(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareGlyphs(tree, 1, 20, 5).AlignY(ui.AlignBaseline),
		declareGlyphs(tree, 2, 20, 15).AlignY(ui.AlignBaseline),
		declareGlyphs(tree, 3, 20, 18),
		declareGlyphs(tree, 4, 20, 1).AlignY(ui.AlignBaseline).StretchY(1),
	).Height(50).ChildrenAlignmentY(ui.AlignEnd))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Y: 10, Width: 10, Height: 20})
	expectRect(t, tree, 2, m.Rect{X: 10, Width: 10, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 20, Y: 30, Width: 10, Height: 20})
	expectRect(t, tree, 4, m.Rect{X: 30, Width: 10, Height: 50})
}

// A row's first child that fills it across lies at its top, whatever the row's
// alignment, and so does the baseline taken from it.
func TestARowsBaselineFollowsWhereItsFirstChildWillLie(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Horizontal(declareGlyphs(tree, 1, 20, 5).StretchY(1)).Height(50).ChildrenAlignmentY(ui.AlignCenter),
		declareGlyphs(tree, 2, 20, 10),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Y: 5, Width: 10, Height: 50})
	expectRect(t, tree, 2, m.Rect{X: 10, Width: 10, Height: 20})
}

func TestOnlyAHorizontalAlignsOnBaselines(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(declareGlyphs(tree, 1, 20, 5), declareGlyphs(tree, 2, 10, 5)).
		Width(30).Height(40).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Y: 10, Width: 10, Height: 20})
	expectRect(t, tree, 2, m.Rect{Y: 15, Width: 10, Height: 10})
}

// What ignores layout is out of the row: it does not grow it, is centred across
// it, and gives neither it nor a column a baseline as a first child.
func TestWhatIgnoresLayoutSitsOnNoBaselineAndGivesNone(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareGlyphs(tree, 1, 20, 5),
		declareGlyphs(tree, 2, 40, 30).IgnoreLayout(),
		declareGlyphs(tree, 3, 20, 15),
	).ID(4).ChildrenAlignmentY(ui.AlignBaseline))
	tree.Add(0, tree.Horizontal(
		tree.Horizontal(declareGlyphs(tree, 5, 20, 18).IgnoreLayout(), declareGlyphs(tree, 6, 20, 5)),
		tree.Vertical(declareGlyphs(tree, 7, 20, 18).IgnoreLayout(), declareGlyphs(tree, 8, 20, 7)),
		declareGlyphs(tree, 9, 20, 10),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 4, m.Rect{Width: 20, Height: 30})
	expectRect(t, tree, 1, m.Rect{Y: 10, Width: 10, Height: 20})
	expectRect(t, tree, 2, m.Rect{Y: -5, Width: 10, Height: 40})
	expectRect(t, tree, 3, m.Rect{X: 10, Width: 10, Height: 20})
	expectRect(t, tree, 6, m.Rect{Y: 5, Width: 10, Height: 20})
	expectRect(t, tree, 8, m.Rect{X: 10, Y: 3, Width: 10, Height: 20})
	expectRect(t, tree, 9, m.Rect{X: 20, Width: 10, Height: 20})
}

// A row squeezed by the column it lies in stops where it still holds what sits
// on its baseline, so what follows is not overlapped.
func TestARowsMinimumHeightHoldsItsChildrenOnTheirBaseline(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(
			declareWrapped(tree, 2, "word"),
			declareWrapped(tree, 3, "word").Padding(30, 0, 0),
			declareWrapped(tree, 4, makeWords(14)).Width(40),
		).ID(1).ChildrenAlignmentY(ui.AlignBaseline),
		declareBox(tree, 5, 10, 50),
	).Height(120))
	tree.LayOut(screen, measurer{})

	// The baseline lies 45 down, and the third text reaches 45 below it.
	expectRect(t, tree, 1, m.Rect{Width: 120, Height: 90})
	expectRect(t, tree, 2, m.Rect{Y: 30, Width: 40, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 40, Width: 40, Height: 50})
	expectRect(t, tree, 4, m.Rect{X: 80, Y: 30, Width: 40, Height: 60})
	expectRect(t, tree, 5, m.Rect{Y: 90, Width: 10, Height: 30})
}

// What sits lower on the baseline has less room to shrink into.
func TestAChildOnABaselineShrinksIntoTheRoomBelowItsTop(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareGlyphs(tree, 1, 40, 35),
		declareGlyphs(tree, 2, 40, 5),
		declareGlyphs(tree, 3, 40, 5).ShrinkY(0),
	).Height(50).ChildrenAlignmentY(ui.AlignBaseline))
	tree.Add(0, tree.Vertical(
		tree.Horizontal(
			declareGlyphs(tree, 4, 40, 35),
			declareGlyphs(tree, 5, 40, 5).MinHeight(10),
		).ID(6).ChildrenAlignmentY(ui.AlignBaseline),
		declareBox(tree, 7, 10, 60).ShrinkY(0),
	).Height(70).Top(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 40})
	expectRect(t, tree, 2, m.Rect{X: 10, Y: 30, Width: 10, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 20, Y: 30, Width: 10, Height: 40})
	// The row needs the baseline, 35 down, and 5 of the second's least below it.
	expectRect(t, tree, 6, m.Rect{Y: 100, Width: 20, Height: 40})
	expectRect(t, tree, 5, m.Rect{X: 10, Y: 130, Width: 10, Height: 10})
	expectRect(t, tree, 7, m.Rect{Y: 140, Width: 10, Height: 60})
}

// A child whose height is a share of its row does not sit on the row's baseline,
// as one StretchY makes fill it does not: it neither moves the others nor grows
// the row, and is centred.
func TestAChildOfARelativeHeightDoesNotSitOnItsRowsBaseline(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareGlyphs(tree, 1, 20, 5),
		declareGlyphs(tree, 2, 20, 15).HeightRel(0.5),
	).Height(100).ChildrenAlignmentY(ui.AlignBaseline))
	tree.Add(0, tree.Horizontal(
		declareGlyphs(tree, 3, 20, 15),
		declareGlyphs(tree, 4, 20, 5).HeightRel(1),
	).ID(5).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 20})
	expectRect(t, tree, 2, m.Rect{X: 10, Y: 25, Width: 10, Height: 50})
	expectRect(t, tree, 5, m.Rect{Width: 20, Height: 20})
	expectRect(t, tree, 3, m.Rect{Width: 10, Height: 20})
	expectRect(t, tree, 4, m.Rect{X: 10, Width: 10, Height: 20})
}
