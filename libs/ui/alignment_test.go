package ui_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// alignmentNames name the alignments in the tests' own words.
var alignmentNames = map[ui.Alignment]string{
	ui.AlignStart:        "AlignStart",
	ui.AlignCenter:       "AlignCenter",
	ui.AlignEnd:          "AlignEnd",
	ui.AlignStretch:      "AlignStretch",
	ui.AlignSpaceBetween: "AlignSpaceBetween",
	ui.AlignSpaceAround:  "AlignSpaceAround",
	ui.AlignBaseline:     "AlignBaseline",
}

// extent is where an element lies along one axis.
type extent struct{ position, length float32 }

func extentFromRectX(rect m.Rect) extent { return extent{rect.X, rect.Width} }

func extentFromRectY(rect m.Rect) extent { return extent{rect.Y, rect.Height} }

// extentCase is what an alignment is to give the elements along the axis it is
// set on.
type extentCase struct {
	alignment ui.Alignment
	want      []extent
}

// expectExtents declares, for each case, what declare adds to a tree, lays it out
// and fails t unless the elements with the IDs from 1 up lie as wanted along
// the axis that read takes from a rectangle.
func expectExtents(
	t *testing.T,
	cases []extentCase,
	declare func(tree *tree, alignment ui.Alignment),
	read func(rect m.Rect) extent,
) {
	t.Helper()
	for _, test := range cases {
		t.Run(alignmentNames[test.alignment], func(t *testing.T) {
			tree := newTree()
			declare(tree, test.alignment)
			tree.LayOut(screen, measurer{})

			extents := make([]extent, len(test.want))
			for index := range extents {
				rect, found := tree.Rect(gameID(index + 1))
				if !found {
					t.Fatalf("element %d was not laid out", index+1)
				}
				extents[index] = read(rect)
			}
			if !slices.Equal(extents, test.want) {
				t.Errorf("the positions and lengths are %v, want %v", extents, test.want)
			}
		})
	}
}

// declareWithMinimum declares an element with id that has no size set and is as
// large as the minimum given.
func declareWithMinimum(tree *tree, id gameID, width, height float32) element {
	return tree.NewElement().ID(id).MinWidth(width).MinHeight(height)
}

// mainAxisCases are the main-axis column of the alignment table, for three
// children 10 long in a room of 100.
var mainAxisCases = []extentCase{
	{ui.AlignStart, []extent{{0, 10}, {10, 10}, {20, 10}}},
	{ui.AlignCenter, []extent{{35, 10}, {45, 10}, {55, 10}}},
	{ui.AlignEnd, []extent{{70, 10}, {80, 10}, {90, 10}}},
	{ui.AlignStretch, []extent{{0, 34}, {34, 33}, {67, 33}}},
	{ui.AlignSpaceBetween, []extent{{0, 10}, {45, 10}, {90, 10}}},
	{ui.AlignSpaceAround, []extent{{11, 10}, {45, 10}, {78, 10}}},
	{ui.AlignBaseline, []extent{{35, 10}, {45, 10}, {55, 10}}},
}

func TestAHorizontalAlignsItsChildrenAlongX(t *testing.T) {
	expectExtents(t, mainAxisCases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Horizontal(
			declareWithMinimum(tree, 1, 10, 10),
			declareWithMinimum(tree, 2, 10, 10),
			declareWithMinimum(tree, 3, 10, 10),
		).Width(100).ChildrenAlignmentX(alignment))
	}, extentFromRectX)
}

func TestAVerticalAlignsItsChildrenAlongY(t *testing.T) {
	expectExtents(t, mainAxisCases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Vertical(
			declareWithMinimum(tree, 1, 10, 10),
			declareWithMinimum(tree, 2, 10, 10),
			declareWithMinimum(tree, 3, 10, 10),
		).Height(100).ChildrenAlignmentY(alignment))
	}, extentFromRectY)
}

// crossAxisCases are the cross-axis column of the alignment table, in a room of
// 41: one child 10 long with no size set, one with a size of 20 set, and one
// that no maximum lets past 25.
var crossAxisCases = []extentCase{
	{ui.AlignStart, []extent{{0, 10}, {0, 20}, {0, 10}}},
	{ui.AlignCenter, []extent{{15, 10}, {10, 20}, {15, 10}}},
	{ui.AlignEnd, []extent{{31, 10}, {21, 20}, {31, 10}}},
	{ui.AlignStretch, []extent{{0, 41}, {0, 20}, {0, 25}}},
	{ui.AlignSpaceBetween, []extent{{0, 41}, {0, 20}, {0, 25}}},
	{ui.AlignSpaceAround, []extent{{15, 10}, {10, 20}, {15, 10}}},
	// No child has a baseline, and one with none is centred.
	{ui.AlignBaseline, []extent{{15, 10}, {10, 20}, {15, 10}}},
}

// declareChildrenToAlign declares the three children of crossAxisCases, alike along
// both axes, to lie across a horizontal or a vertical, or in an overlay.
func declareChildrenToAlign(tree *tree) []element {
	return []element{
		declareWithMinimum(tree, 1, 10, 10),
		declareWithMinimum(tree, 2, 10, 10).Width(20).Height(20),
		declareWithMinimum(tree, 3, 10, 10).MaxWidth(25).MaxHeight(25),
	}
}

func TestAHorizontalAlignsEachChildAcrossItAlongY(t *testing.T) {
	expectExtents(t, crossAxisCases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Horizontal(declareChildrenToAlign(tree)...).Height(41).ChildrenAlignmentY(alignment))
	}, extentFromRectY)
}

func TestAVerticalAlignsEachChildAcrossItAlongX(t *testing.T) {
	expectExtents(t, crossAxisCases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Vertical(declareChildrenToAlign(tree)...).Width(41).ChildrenAlignmentX(alignment))
	}, extentFromRectX)
}

// An overlay has no main axis, so both its axes follow the cross-axis column.
func TestAnOverlayAlignsEachChildAlongXAsAcross(t *testing.T) {
	expectExtents(t, crossAxisCases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Overlay(declareChildrenToAlign(tree)...).Width(41).ChildrenAlignmentX(alignment))
	}, extentFromRectX)
}

func TestAnOverlayAlignsEachChildAlongYAsAcross(t *testing.T) {
	expectExtents(t, crossAxisCases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Overlay(declareChildrenToAlign(tree)...).Height(41).ChildrenAlignmentY(alignment))
	}, extentFromRectY)
}

// A child's own alignment overrides its parent's across the main axis, and
// along it is ignored.
func TestAChildsAlignmentOverridesItsParentsAcrossTheMainAxisOnly(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 1, 10, 10),
		declareBox(tree, 2, 10, 10).AlignY(ui.AlignStart).AlignX(ui.AlignEnd),
		declareBox(tree, 3, 10, 10).AlignY(ui.AlignEnd),
		declareWithMinimum(tree, 4, 10, 10).AlignY(ui.AlignStretch),
	).Width(100).Height(50).ChildrenAlignmentY(ui.AlignCenter))
	tree.Add(0, tree.Vertical(
		declareBox(tree, 5, 10, 10).AlignX(ui.AlignSpaceAround).AlignY(ui.AlignEnd),
	).Width(100).Height(100))
	tree.Add(0, tree.Overlay(
		declareBox(tree, 6, 10, 10).AlignX(ui.AlignEnd),
		declareBox(tree, 7, 10, 10).AlignY(ui.AlignEnd),
	).Width(100).Height(100).ChildrenAlignmentX(ui.AlignCenter).ChildrenAlignmentY(ui.AlignCenter))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Y: 20, Width: 10, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 10, Width: 10, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 20, Y: 40, Width: 10, Height: 10})
	expectRect(t, tree, 4, m.Rect{X: 30, Width: 10, Height: 50})
	expectRect(t, tree, 5, m.Rect{X: 45, Width: 10, Height: 10})
	expectRect(t, tree, 6, m.Rect{X: 90, Y: 45, Width: 10, Height: 10})
	expectRect(t, tree, 7, m.Rect{X: 45, Y: 90, Width: 10, Height: 10})
}

// A root is placed on the screen the way an overlay places a child.
func TestARootIsAlignedOnTheScreen(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareBox(tree, 1, 100, 100).AlignX(ui.AlignCenter).AlignY(ui.AlignEnd))
	tree.Add(0, declareWithMinimum(tree, 2, 10, 10).AlignX(ui.AlignStretch).AlignY(ui.AlignSpaceAround))
	tree.LayOut(m.Rect{X: 10, Y: 20, Width: 800, Height: 600}, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 360, Y: 520, Width: 100, Height: 100})
	expectRect(t, tree, 2, m.Rect{X: 10, Y: 315, Width: 800, Height: 10})
}

// The room is what the padding leaves, and a gap is between children whatever
// the alignment spreads there besides.
func TestAlignmentSharesTheRoomPaddingAndGapsLeave(t *testing.T) {
	cases := []extentCase{
		{ui.AlignStart, []extent{{5, 10}, {20, 10}, {35, 10}}},
		{ui.AlignCenter, []extent{{35, 10}, {50, 10}, {65, 10}}},
		{ui.AlignEnd, []extent{{65, 10}, {80, 10}, {95, 10}}},
		{ui.AlignStretch, []extent{{5, 30}, {40, 30}, {75, 30}}},
		{ui.AlignSpaceBetween, []extent{{5, 10}, {50, 10}, {95, 10}}},
		{ui.AlignSpaceAround, []extent{{15, 10}, {50, 10}, {85, 10}}},
	}
	expectExtents(t, cases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Horizontal(
			declareWithMinimum(tree, 1, 10, 10),
			declareWithMinimum(tree, 2, 10, 10),
			declareWithMinimum(tree, 3, 10, 10),
		).Width(110).Padding(0, 5).GapX(5).ChildrenAlignmentX(alignment))
	}, extentFromRectX)
}

// Between one child there is nothing to put room, and around it is on both
// sides.
func TestSpacingAroundAndBetweenOneChild(t *testing.T) {
	cases := []extentCase{
		{ui.AlignSpaceBetween, []extent{{0, 10}}},
		{ui.AlignSpaceAround, []extent{{45, 10}}},
	}
	expectExtents(t, cases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Horizontal(declareBox(tree, 1, 10, 10)).Width(100).ChildrenAlignmentX(alignment))
	}, extentFromRectX)
}

// Alignment places what has room to spare: an element in its parent's layout and
// larger than its room lies at the start of it.
func TestWhatHasNoRoomToSpareLiesAtTheStart(t *testing.T) {
	var cases []extentCase
	for alignment := range alignmentNames {
		cases = append(cases, extentCase{alignment, []extent{{0, 80}, {80, 80}, {0, 80}}})
	}
	expectExtents(t, cases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Horizontal(
			declareBox(tree, 1, 80, 10).ShrinkX(0),
			declareBox(tree, 2, 80, 10).ShrinkX(0),
		).Width(100).ChildrenAlignmentX(alignment))
		tree.Add(0, tree.Vertical(
			declareBox(tree, 3, 80, 10).ShrinkX(0),
		).Width(50).ChildrenAlignmentX(alignment))
	}, extentFromRectX)
}

// A centring offset rounds down.
func TestACentringOffsetRoundsDown(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(declareBox(tree, 1, 10, 10)).
		Width(15).Height(13).ChildrenAlignmentX(ui.AlignCenter).ChildrenAlignmentY(ui.AlignCenter))
	tree.Add(0, tree.Horizontal(declareBox(tree, 2, 10, 10)).Width(15).ChildrenAlignmentX(ui.AlignCenter))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 2, Y: 1, Width: 10, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 2, Width: 10, Height: 10})
}

// Along the main axis AlignStretch gives each child with no size set there a
// stretch weight of 1, unless it has a weight of its own.
func TestStretchAlignmentAlongTheMainAxis(t *testing.T) {
	expectRowWidths(t, []rowCase{
		{"a size set is kept", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 20), declareSized(tree, 0).WidthRel(0.1), tree.NewElement()}
		}, []float32{20, 10, 70}},
		{"a weight of its own stays", 100, func(tree *tree) []element {
			return []element{tree.NewElement().StretchX(3), tree.NewElement()}
		}, []float32{75, 25}},
		{"the spare room is split equally, whatever the children are", 100, func(tree *tree) []element {
			return []element{tree.NewElement().MinWidth(10), tree.NewElement().MinWidth(30)}
		}, []float32{40, 60}},
		{"a maximum stops one", 100, func(tree *tree) []element {
			return []element{tree.NewElement().MaxWidth(10), tree.NewElement()}
		}, []float32{10, 90}},
	}, func(row element) { row.ChildrenAlignmentX(ui.AlignStretch) })
}

// declareContent declares an element with id that has no size set and holds
// content of a size, standing in for a visual of that size.
func declareContent(tree *tree, id gameID, width, height float32) element {
	return tree.NewElement().ID(id).Children(tree.NewElement().Width(width).Height(height))
}

// v1's TestProcessDistributesHorizontalStretch, whose children v1 also centred
// across the row.
func TestStretchedChildrenOfARowAreCentredAcrossIt(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareContent(tree, 1, 10, 10).StretchX(1),
		declareContent(tree, 2, 10, 10).StretchX(3),
	).Width(100).Height(20).ChildrenAlignmentY(ui.AlignCenter))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Y: 5, Width: 30, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 30, Y: 5, Width: 70, Height: 10})
}

// v1's TestProcessAppliesPaddingGapAndCrossAxisStretch, whose children take
// their widths of 30 from their images' ratio and the row's height.
func TestPaddingARelativeGapAndStretchAcrossTheRow(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareImage(tree, 1, 10, 10),
		declareImage(tree, 2, 10, 10),
	).Width(100).Height(40).Padding(5, 10).GapXRel(0.1).ChildrenAlignmentY(ui.AlignStretch))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 10, Y: 5, Width: 30, Height: 30})
	expectRect(t, tree, 2, m.Rect{X: 48, Y: 5, Width: 30, Height: 30})
}

// v1's TestProcessIntrinsicCrossAxisStretchKeepsVisualIntrinsicSize,
// TestProcessDefiniteCrossAxisStretchDoesNotPreserveAspectRatioByDefault and
// TestProcessDefiniteStretchRespectsExplicitMainAxis.
func TestStretchAcrossARowFillsWhatTheRowHas(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(declareContent(tree, 1, 40, 20)).ChildrenAlignmentY(ui.AlignStretch))
	tree.Add(0, tree.Horizontal(declareContent(tree, 2, 40, 20)).
		Width(200).Height(30).ChildrenAlignmentY(ui.AlignStretch))
	tree.Add(0, tree.Horizontal(declareContent(tree, 3, 40, 20).Width(25)).
		Width(200).Height(30).ChildrenAlignmentY(ui.AlignStretch))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 40, Height: 20})
	expectRect(t, tree, 2, m.Rect{Width: 40, Height: 30})
	expectRect(t, tree, 3, m.Rect{Width: 25, Height: 30})
}

func TestAnUnknownAlignmentPanics(t *testing.T) {
	tree := newTree()
	unknown := ui.AlignBaseline + 1
	expectPanic(t, "alignment 7", func() { tree.NewElement().AlignX(unknown) })
	expectPanic(t, "alignment 7", func() { tree.NewElement().AlignY(unknown) })
	expectPanic(t, "alignment 7", func() { tree.NewElement().ChildrenAlignmentX(unknown) })
	expectPanic(t, "alignment 7", func() { tree.NewElement().ChildrenAlignmentY(unknown) })
}
