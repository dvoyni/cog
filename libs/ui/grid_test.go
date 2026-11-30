package ui_test

import (
	"math"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// declareBoxes declares count boxes of a size, with the IDs from 1 up.
func declareBoxes(tree *tree, count int, width, height float32) []element {
	boxes := make([]element, count)
	for index := range boxes {
		boxes[index] = declareBox(tree, gameID(index+1), width, height)
	}
	return boxes
}

func TestColumnsFillAGridRowByRow(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(declareBoxes(tree, 5, 10, 10)...).ID(9).Columns(2).GapX(1).GapY(2))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 11, Width: 10, Height: 10})
	expectRect(t, tree, 3, m.Rect{Y: 12, Width: 10, Height: 10})
	expectRect(t, tree, 5, m.Rect{Y: 24, Width: 10, Height: 10})
	expectRect(t, tree, 9, m.Rect{Width: 21, Height: 34})
}

func TestRowsFillAGridColumnByColumn(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(declareBoxes(tree, 5, 10, 10)...).ID(9).Rows(2).GapX(1).GapY(2))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Y: 12, Width: 10, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 11, Width: 10, Height: 10})
	expectRect(t, tree, 5, m.Rect{X: 22, Width: 10, Height: 10})
	expectRect(t, tree, 9, m.Rect{Width: 32, Height: 22})
}

// v1's TestProcessGridSizesEachTrackFromItsLargestElement.
func TestAGridSizesEachColumnAndRowFromTheLargestInIt(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		declarePicture(tree, 1, 10, 5),
		declarePicture(tree, 2, 20, 7),
		declarePicture(tree, 3, 30, 11),
		declarePicture(tree, 4, 15, 13),
	).ID(9).Columns(2).Rows(2).GapX(2).GapY(2).
		ChildrenAlignmentX(ui.AlignStretch).ChildrenAlignmentY(ui.AlignStretch))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 9, m.Rect{Width: 52, Height: 22})
	expectRect(t, tree, 1, m.Rect{Width: 30, Height: 7})
	expectRect(t, tree, 2, m.Rect{X: 32, Width: 20, Height: 7})
	expectRect(t, tree, 3, m.Rect{Y: 9, Width: 30, Height: 13})
	expectRect(t, tree, 4, m.Rect{X: 32, Y: 9, Width: 20, Height: 13})
}

// v1's TestProcessGridExpandsTracksToDefiniteSize. v1 gave each column and row
// as much of the room to spare as any other; here it goes by what each holds,
// so the columns of 30 and 20 become 59 and 39 and the rows of 7 and 13 become
// 20 and 38. Positions are whole.
func TestAWideGridAddsToEachColumnAndRowByWhatItHolds(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		declarePicture(tree, 1, 10, 5),
		declarePicture(tree, 2, 20, 7),
		declarePicture(tree, 3, 30, 11),
		declarePicture(tree, 4, 15, 13),
	).Columns(2).Rows(2).GapX(2).GapY(2).Width(100).Height(60).
		ChildrenAlignmentX(ui.AlignCenter).ChildrenAlignmentY(ui.AlignCenter))
	tree.LayOut(m.Rect{Width: 100, Height: 60}, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 24, Y: 7, Width: 10, Height: 5})
	expectRect(t, tree, 2, m.Rect{X: 70, Y: 6, Width: 20, Height: 7})
	expectRect(t, tree, 3, m.Rect{X: 14, Y: 35, Width: 30, Height: 11})
	expectRect(t, tree, 4, m.Rect{X: 73, Y: 34, Width: 15, Height: 13})
}

// v1's TestContainerConstructorsSelectLayout, its grid.
func TestMeasureAnswersAGridsColumnsAndRows(t *testing.T) {
	tree := newTree()
	grid := tree.Grid(
		tree.NewElement().Width(10).Height(20),
		tree.NewElement().Width(30).Height(5),
	).Columns(2)

	expectMeasure(t, tree, grid, m.Vec2{X: 100, Y: 100}, m.Vec2{X: 40, Y: 20})
}

// declareShrinkableBox declares an element with id that is size large and can
// shrink to minimum.
func declareShrinkableBox(tree *tree, id gameID, size, minimum m.Vec2) element {
	return tree.Visual(nineSliceVisual{}, nineSliceParams{size: size, minimum: minimum}).ID(id)
}

// declareThreeColumns declares a row of three columns that hold 100, 100 and 50,
// can shrink to 20, 60 and 50 and fill their cells.
func declareThreeColumns(tree *tree) element {
	return tree.Grid(
		declareShrinkableBox(tree, 1, m.Vec2{X: 100, Y: 10}, m.Vec2{X: 20}),
		declareShrinkableBox(tree, 2, m.Vec2{X: 100, Y: 10}, m.Vec2{X: 60}),
		declareShrinkableBox(tree, 3, m.Vec2{X: 50, Y: 10}, m.Vec2{X: 50}),
	).ID(9).Columns(3).GapX(5).ChildrenAlignmentX(ui.AlignStretch)
}

func TestAGridsColumnsGiveByRoomAboveMinimumAndTakeByWhatTheyHold(t *testing.T) {
	cases := []struct {
		name  string
		width float32
		want  [3]float32
	}{
		// 60 short, of columns with 80, 40 and no room above their minimums.
		{"narrow", 200, [3]float32{60, 80, 50}},
		{"narrower than the minimums", 100, [3]float32{20, 60, 50}},
		{"as wide as what they hold", 260, [3]float32{100, 100, 50}},
		// 250 to spare, of columns that hold 100, 100 and 50.
		{"wide", 510, [3]float32{200, 200, 100}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, declareThreeColumns(tree).Width(test.width))
			tree.LayOut(screen, measurer{})

			first := test.want[0]
			second := test.want[1]
			third := test.want[2]
			expectRect(t, tree, 9, m.Rect{Width: test.width, Height: 10})
			expectRect(t, tree, 1, m.Rect{Width: first, Height: 10})
			expectRect(t, tree, 2, m.Rect{X: first + 5, Width: second, Height: 10})
			expectRect(t, tree, 3, m.Rect{X: first + second + 10, Width: third, Height: 10})
		})
	}
}

func TestAGridsRowsFollowTheRuleOfItsColumns(t *testing.T) {
	cases := []struct {
		name   string
		height float32
		want   [3]float32
	}{
		{"short", 190, [3]float32{60, 80, 50}},
		{"tall", 500, [3]float32{200, 200, 100}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, tree.Grid(
				declareShrinkableBox(tree, 1, m.Vec2{X: 10, Y: 100}, m.Vec2{Y: 20}),
				declareShrinkableBox(tree, 2, m.Vec2{X: 10, Y: 100}, m.Vec2{Y: 60}),
				declareShrinkableBox(tree, 3, m.Vec2{X: 10, Y: 50}, m.Vec2{Y: 50}),
			).Rows(3).Height(test.height).ChildrenAlignmentY(ui.AlignStretch))
			tree.LayOut(screen, measurer{})

			first := test.want[0]
			second := test.want[1]
			third := test.want[2]
			expectRect(t, tree, 1, m.Rect{Width: 10, Height: first})
			expectRect(t, tree, 2, m.Rect{Y: first, Width: 10, Height: second})
			expectRect(t, tree, 3, m.Rect{Y: first + second, Width: 10, Height: third})
		})
	}
}

// Columns that hold nothing have no width to add by, so they split the room in
// equal shares, rounded together.
func TestAGridsEmptyColumnsSplitItsWidth(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		tree.NewElement().ID(1).Height(10),
		tree.NewElement().ID(2).Height(10),
		tree.NewElement().ID(3).Height(10),
	).Columns(3).Width(100).ChildrenAlignmentX(ui.AlignStretch))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 34, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 34, Width: 33, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 67, Width: 33, Height: 10})
}

func TestAGridsMinimumIsItsColumnsMinimumsWithTheGaps(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(declareThreeColumns(tree)).Width(10))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 9, m.Rect{Width: 140, Height: 10})
}

func TestAChildsSharesAreOfItsCell(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		declareBox(tree, 1, 100, 40),
		declareBox(tree, 2, 60, 20),
		tree.NewElement().ID(3).WidthRel(0.5).HeightRel(0.5),
		tree.NewElement().ID(4).Width(30).WidthRel(0.25).Height(10),
		tree.NewElement().ID(5).MinWidthRel(0.5).MinHeightRel(2),
		declareBox(tree, 6, 60, 40).MaxWidthRel(0.5).MaxHeightRel(0.25),
	).ID(9).Columns(2))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 9, m.Rect{Width: 160, Height: 90})
	expectRect(t, tree, 3, m.Rect{Y: 40, Width: 50, Height: 5})
	expectRect(t, tree, 4, m.Rect{X: 100, Y: 40, Width: 15, Height: 10})
	// The third row is 40 tall, from what its second child is set to.
	expectRect(t, tree, 5, m.Rect{Y: 50, Width: 50, Height: 80})
	expectRect(t, tree, 6, m.Rect{X: 100, Y: 50, Width: 30, Height: 10})
}

// A cell is not the grid, so a share does not count while the grid is sized,
// whatever is set on the grid.
func TestAShareOfACellDoesNotCountWhileTheGridIsSized(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		declareBox(tree, 1, 40, 10).WidthRel(0.5),
		declareBox(tree, 2, 40, 10),
	).Columns(2).Width(200))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 50, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 100, Width: 40, Height: 10})
}

func TestAGridsRelativeGapIsAShareOfItsContentBox(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(declareBoxes(tree, 4, 10, 10)...).Columns(2).
		Width(110).Height(60).Padding(5).GapXRel(0.1).GapYRel(0.2))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 4, m.Rect{X: 60, Y: 35, Width: 10, Height: 10})
}

// v1's TestProcessInfersSquareGridAndDropsFixedOverflow, its overflow.
func TestAChildPastBothColumnsAndRowsIsNotLaidOut(t *testing.T) {
	tree := newTree()
	callCounts := map[sizeCall]int{}
	tree.Add(0, tree.Grid(
		declareBox(tree, 1, 10, 10),
		declareBox(tree, 2, 10, 10).Right(0).IgnoreLayout(),
		declareBox(tree, 3, 10, 10),
		tree.Vertical(declareBox(tree, 5, 500, 500)).ID(4),
		tree.Visual(textVisual{}, textParams{name: "past", text: "past"}).ID(6),
		declareBox(tree, 7, 5, 5).Bottom(0).IgnoreLayout(),
	).ID(9).Columns(1).Rows(2))
	tree.LayOut(screen, measurer{callCounts: callCounts})

	expectRect(t, tree, 9, m.Rect{Width: 10, Height: 20})
	expectRect(t, tree, 3, m.Rect{Y: 10, Width: 10, Height: 10})
	expectRect(t, tree, 7, m.Rect{Y: 15, Width: 5, Height: 5})
	for _, id := range []gameID{4, 5, 6} {
		expectNoRect(t, tree, id, "with no cell, or inside one")
	}
	if len(callCounts) != 0 {
		t.Errorf("the visual with no cell was asked %v, want nothing", callCounts)
	}
}

// The columns and rows set on a grid are there, with their gaps, however few
// children it has.
func TestAGridHasTheColumnsAndRowsSetOnItWhateverItHolds(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Grid(declareBox(tree, 1, 10, 10)).ID(2).Columns(2).Rows(3).GapX(1).GapY(2),
		tree.Grid().ID(3).Columns(3).GapX(5).GapY(7),
		tree.Grid().ID(4).Rows(3).GapX(5).GapY(7),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Width: 11, Height: 14})
	expectRect(t, tree, 3, m.Rect{Y: 14, Width: 10})
	expectRect(t, tree, 4, m.Rect{Y: 14, Height: 14})
}

func TestACountOfColumnsOrRowsBelowOneIsOne(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(declareBoxes(tree, 2, 10, 10)...).ID(9).Columns(0).Rows(-3))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 9, m.Rect{Width: 10, Height: 10})
	expectNoRect(t, tree, 2, "past a grid's one cell")
}

func TestACountOfColumnsOrRowsPastTenThousandPanics(t *testing.T) {
	tree := newTree()
	expectPanic(t, "Columns cannot be 10001", func() { tree.Grid().Columns(10001) })
	expectPanic(t, "Rows cannot be", func() { tree.Grid().Columns(3).Rows(math.MaxInt) })

	tree.Add(0, tree.Grid(declareBoxes(tree, 2, 10, 10)...).ID(9).Columns(10000).Rows(10000))
	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 9, m.Rect{Width: 20, Height: 10})
}

// Measure places nothing, so what is set after it counts.
func TestAChildTakenOutOfAGridsLayoutAfterMeasureNeedsNoCell(t *testing.T) {
	tree := newTree()
	second := declareBox(tree, 2, 10, 10)
	grid := tree.Grid(declareBox(tree, 1, 10, 10), second).Columns(1).Rows(1)
	tree.Measure(grid, m.Vec2{X: 100, Y: 100}, measurer{})
	second.IgnoreLayout()
	tree.Add(0, grid)
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Width: 10, Height: 10})
}

func TestTheZeroElementTakesACell(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		declareBox(tree, 1, 10, 10),
		element{},
		declareBox(tree, 2, 10, 10),
		declareBox(tree, 3, 20, 10),
	).Columns(2))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 10, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 10, Y: 10, Width: 20, Height: 10})
}

// A grid has no main axis, so both its axes follow the cross-axis column, each
// child in its cell.
func TestAGridAlignsEachChildAlongXAsAcross(t *testing.T) {
	expectExtents(t, crossAxisCases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Grid(declareChildrenToAlign(tree)...).Columns(1).Width(41).ChildrenAlignmentX(alignment))
	}, extentFromRectX)
}

func TestAGridAlignsEachChildAlongYAsAcross(t *testing.T) {
	expectExtents(t, crossAxisCases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Grid(declareChildrenToAlign(tree)...).Rows(1).Height(41).ChildrenAlignmentY(alignment))
	}, extentFromRectY)
}

// The one column is 100 wide, and each row as tall as its child is set or 10.
func TestAChildSetsItsOwnPlaceAndSizeInItsCell(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		declareBox(tree, 1, 100, 100),
		declareBox(tree, 2, 10, 10).AlignX(ui.AlignEnd),
		declareBox(tree, 3, 10, 10).StretchX(1),
		tree.NewElement().ID(4).Height(10).StretchX(1),
		declareBox(tree, 5, 300, 10),
		declareBox(tree, 6, 300, 10).ShrinkX(0),
		declareBox(tree, 7, 10, 10).Left(50).TopRel(0.5).PivotLeft(3),
	).Columns(1).Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 90, Y: 100, Width: 10, Height: 10})
	// A size set is stretched from along a line alone, so it stays here.
	expectRect(t, tree, 3, m.Rect{Y: 110, Width: 10, Height: 10})
	expectRect(t, tree, 4, m.Rect{Y: 120, Width: 100, Height: 10})
	expectRect(t, tree, 5, m.Rect{Y: 130, Width: 100, Height: 10})
	expectRect(t, tree, 6, m.Rect{Y: 140, Width: 300, Height: 10})
	// Edges and pivots do nothing on a grid's child.
	expectRect(t, tree, 7, m.Rect{Y: 150, Width: 10, Height: 10})
}

func TestAWrappedTextGrowsItsRowAtTheWidthItsColumnGot(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		declareWrapped(tree, 1, makeWords(20)),
		declareBox(tree, 2, 40, 10),
		declareBox(tree, 3, 10, 10),
	).ID(9).Columns(2).Width(120))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 104, Height: 40})
	expectRect(t, tree, 2, m.Rect{X: 104, Width: 16, Height: 10})
	expectRect(t, tree, 3, m.Rect{Y: 40, Width: 10, Height: 10})
	expectRect(t, tree, 9, m.Rect{Width: 120, Height: 50})
}

// A cell's height is not known before widths, so a ratio gives no width from
// one a child is stretched to or takes a share of.
func TestAChildTakesNoWidthFromTheHeightOfItsCell(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(
		declareImage(tree, 1, 40, 20).StretchY(1),
		declareImage(tree, 2, 40, 20).HeightRel(1),
	).Rows(1).Height(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 40, Height: 100})
	expectRect(t, tree, 2, m.Rect{X: 40, Width: 40, Height: 100})
}

// A spacer holds no width, so all the room goes to the column that holds some.
func TestAColumnWithNoWidthOfItsOwnGetsNoneWhileAnotherHoldsSome(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(tree.Spacer().ID(1), declareBox(tree, 2, 10, 10)).
		Columns(2).Width(100).ChildrenAlignmentX(ui.AlignEnd))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 90, Width: 10, Height: 10})
}

func TestAGridHasNoBaseline(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Grid(declareGlyphs(tree, 1, 20, 15)).ID(2).Columns(1),
		declareGlyphs(tree, 3, 40, 30),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 10, Height: 20})
}

// Columns of texts thousands of pixels long each give by a share of them, and
// still add up to the grid's width.
func TestColumnsNarrowedFromFarWiderAddUpToTheGridsWidth(t *testing.T) {
	for _, columnCount := range []gameID{3, 4} {
		for characters := 700; characters <= 1400; characters += 7 {
			tree := newTree()
			grid := tree.Grid().Columns(int(columnCount)).Width(200).GapX(8)
			for column := range columnCount {
				grid.Children(declareWrapped(tree, column, makeWords(characters)).AlignX(ui.AlignStretch))
			}
			tree.Add(0, grid)
			tree.LayOut(screen, measurer{})

			last, _ := tree.Rect(columnCount - 1)
			if last.Max().X != 200 {
				t.Errorf("%d columns of %d characters end at %v, want 200", columnCount, characters, last.Max().X)
			}
			expectNoClip(t, tree, columnCount-1)
		}
	}
}
