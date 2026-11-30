package ui_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// declareBox declares an element of a set size, which stands in for content of
// that size.
func declareBox(tree *tree, id gameID, width, height float32) element {
	return tree.NewElement().ID(id).Width(width).Height(height)
}

func TestAHorizontalWithNoSetSizeIsItsChildrenSideBySideWithItsGapsAndPadding(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 2, 20, 10),
		declareBox(tree, 3, 30, 40),
		declareBox(tree, 4, 5, 5),
	).ID(1).Padding(1, 2, 3, 4).GapX(6).GapY(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 73, Height: 44})
	expectRect(t, tree, 4, m.Rect{X: 66, Y: 1, Width: 5, Height: 5})
}

func TestAVerticalWithNoSetSizeIsItsChildrenOneUnderAnotherWithItsGapsAndPadding(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareBox(tree, 2, 20, 10),
		declareBox(tree, 3, 30, 40),
		declareBox(tree, 4, 5, 5),
	).ID(1).Padding(1, 2, 3, 4).GapX(100).GapY(6))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 36, Height: 71})
	expectRect(t, tree, 4, m.Rect{X: 4, Y: 63, Width: 5, Height: 5})
}

func TestAnOverlayWithNoSetSizeIsAsLargeAsItsLargestChildOnEachAxis(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		declareBox(tree, 2, 20, 50),
		declareBox(tree, 3, 30, 10),
	).ID(1).Padding(2))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 34, Height: 54})
}

// An axis set keeps its size, and the other comes from the children, through as
// many levels as there are.
func TestSizesComeUpThroughTheTree(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(
			tree.Vertical(declareBox(tree, 4, 10, 10), declareBox(tree, 5, 15, 10)).ID(3),
			declareBox(tree, 6, 40, 8),
		).ID(2),
		tree.Horizontal(declareBox(tree, 8, 10, 10)).ID(7).Height(30),
	).ID(1))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 3, m.Rect{Width: 15, Height: 20})
	expectRect(t, tree, 2, m.Rect{Width: 55, Height: 20})
	expectRect(t, tree, 7, m.Rect{Y: 20, Width: 10, Height: 30})
	expectRect(t, tree, 1, m.Rect{Width: 55, Height: 50})
}

// v1's TestProcessNegativeGapOverlapsChildren.
func TestANegativeGapOverlapsChildrenAndNarrowsTheirParent(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(declareBox(tree, 2, 10, 10), declareBox(tree, 3, 10, 10)).ID(1).GapX(-2))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 18, Height: 10})
	expectRect(t, tree, 2, m.Rect{Width: 10, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 8, Width: 10, Height: 10})
}

// v1's TestProcessAddsPaddingToVisualIntrinsicSize, with a child standing in
// for the visual.
func TestPaddingIsAddedToWhatTheContentGives(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(declareBox(tree, 2, 20, 10)).ID(1).Padding(1, 2, 3, 4))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 26, Height: 14})
	expectRect(t, tree, 2, m.Rect{X: 4, Y: 1, Width: 20, Height: 10})
}

func TestMinimumAndMaximumBoundWhatTheContentGives(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(declareBox(tree, 0, 500, 10)).ID(1).MaxWidth(300),
		tree.Horizontal(declareBox(tree, 0, 50, 10)).ID(2).MinWidth(120).MinHeight(40),
		tree.Horizontal(declareBox(tree, 0, 50, 90)).ID(3).MaxHeight(30),
	).ID(4))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 300, Height: 10})
	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 120, Height: 40})
	expectRect(t, tree, 3, m.Rect{Y: 50, Width: 50, Height: 30})
	// The parent is sized from its children within their limits.
	expectRect(t, tree, 4, m.Rect{Width: 300, Height: 80})
}

func TestMinimumAndMaximumBoundASetSizeAndTheMinimumBeatsTheMaximum(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 1, 100, 100).MinWidth(150).MaxHeight(60),
		declareBox(tree, 2, 10, 10).MinWidth(40).MaxWidth(30).MinHeight(50).MaxHeight(20),
		declareBox(tree, 3, 10, 10).MaxWidth(-1).MinHeight(-5),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 150, Height: 60})
	expectRect(t, tree, 2, m.Rect{X: 150, Width: 40, Height: 50})
	expectRect(t, tree, 3, m.Rect{X: 190, Height: 10})
}

// A visual's minimum of 80 gives way to a maximum of 50: along a row, across a
// column too narrow for it, and in the minimum each gives its parent.
func TestAMaximumBeatsTheMinimumTheVisualGives(t *testing.T) {
	tree := newTree()
	declareCapped := func(id gameID) element {
		return tree.Visual(nineSliceVisual{}, nineSliceParams{
			size: m.Vec2{X: 90, Y: 10}, minimum: m.Vec2{X: 80, Y: 10},
		}).ID(id).MaxWidth(50)
	}
	tree.Add(0, tree.Vertical(
		tree.Horizontal(declareCapped(1)),
		tree.Vertical(declareCapped(2)).Width(30),
		tree.Horizontal(
			tree.Horizontal(declareCapped(4)).ID(3),
			tree.Vertical(declareCapped(6)).ID(5),
		).Width(20),
		tree.Horizontal(declareCapped(7)).Width(200),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 50, Height: 10})
	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 50, Height: 10})
	expectRect(t, tree, 3, m.Rect{Y: 20, Width: 50, Height: 10})
	expectRect(t, tree, 4, m.Rect{Y: 20, Width: 50, Height: 10})
	expectRect(t, tree, 5, m.Rect{X: 50, Y: 20, Width: 50, Height: 10})
	expectRect(t, tree, 6, m.Rect{X: 50, Y: 20, Width: 50, Height: 10})
	expectRect(t, tree, 7, m.Rect{Y: 30, Width: 50, Height: 10})
}

// rowCase is a horizontal of a width, the children declared in it and the
// widths they are to get.
type rowCase struct {
	name     string
	width    float32
	children func(tree *tree) []element
	want     []float32
}

// expectRowWidths lays out each case's row, set up further by set, and fails t
// unless its children get the widths wanted.
func expectRowWidths(t *testing.T, cases []rowCase, set ...func(row element)) {
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			children := test.children(tree)
			for index, child := range children {
				child.ID(gameID(index))
			}
			row := tree.Horizontal(children...).Width(test.width)
			for _, setRow := range set {
				setRow(row)
			}
			tree.Add(0, row)
			tree.LayOut(screen, measurer{})

			widths := make([]float32, len(children))
			for index := range widths {
				rect, found := tree.Rect(gameID(index))
				if !found {
					t.Fatalf("child %d was not laid out", index)
				}
				widths[index] = rect.Width
			}
			if !slices.Equal(widths, test.want) {
				t.Errorf("the widths are %v, want %v", widths, test.want)
			}
		})
	}
}

// declareSized declares a child of a set width.
func declareSized(tree *tree, width float32) element { return tree.NewElement().Width(width) }

func TestAShortfallComesFromTheLargestFirstUntilItMatchesTheNext(t *testing.T) {
	expectRowWidths(t, []rowCase{
		{"the largest alone", 360, func(tree *tree) []element {
			return []element{declareSized(tree, 100), declareSized(tree, 300)}
		}, []float32{100, 260}},
		{"past the next, then both", 400, func(tree *tree) []element {
			return []element{declareSized(tree, 500), declareSized(tree, 300)}
		}, []float32{200, 200}},
		{"a small one keeps its size", 292, func(tree *tree) []element {
			return []element{declareSized(tree, 32), declareSized(tree, 500)}
		}, []float32{32, 260}},
		{"three sizes", 120, func(tree *tree) []element {
			return []element{declareSized(tree, 100), declareSized(tree, 200), declareSized(tree, 30)}
		}, []float32{45, 45, 30}},
		{"none below its minimum", 400, func(tree *tree) []element {
			return []element{declareSized(tree, 300).MinWidth(250), declareSized(tree, 300)}
		}, []float32{250, 150}},
		{"nor past what can be taken", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 300).MinWidth(90), declareSized(tree, 300).MinWidth(80)}
		}, []float32{90, 80}},
		{"a weight of zero keeps a child out", 400, func(tree *tree) []element {
			return []element{declareSized(tree, 300).ShrinkX(0), declareSized(tree, 200)}
		}, []float32{300, 100}},
		{"a weight below zero is zero", 400, func(tree *tree) []element {
			return []element{declareSized(tree, 300).ShrinkX(-1), declareSized(tree, 200)}
		}, []float32{300, 100}},
		{"weights split what is taken from equal ones", 300, func(tree *tree) []element {
			return []element{declareSized(tree, 200), declareSized(tree, 200).ShrinkX(3)}
		}, []float32{175, 125}},
		{"weights do not reorder unequal ones", 360, func(tree *tree) []element {
			return []element{declareSized(tree, 100).ShrinkX(10), declareSized(tree, 300)}
		}, []float32{100, 260}},
		{"one kept out is not the next to match", 340, func(tree *tree) []element {
			return []element{declareSized(tree, 200), declareSized(tree, 200).ShrinkX(3), declareSized(tree, 100).ShrinkX(0)}
		}, []float32{160, 80, 100}},
		{"what a weighted one cannot give past the next, the other equal does", 350, func(tree *tree) []element {
			return []element{declareSized(tree, 200), declareSized(tree, 200).ShrinkX(3), declareSized(tree, 100)}
		}, []float32{150, 100, 100}},
	})
}

func TestGapsAreTakenOutOfTheRoomBeforeItIsShared(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareBox(tree, 1, 10, 32),
		declareBox(tree, 2, 10, 500),
	).Height(300).GapY(8))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 32})
	expectRect(t, tree, 2, m.Rect{Y: 40, Width: 10, Height: 260})
}

func TestAcrossTheMainAxisAShrinkingElementIsKeptWithinItsParent(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareBox(tree, 1, 500, 10),
		declareBox(tree, 2, 500, 10).ShrinkX(0),
		declareBox(tree, 3, 500, 10).MinWidth(400),
		declareBox(tree, 4, 200, 10),
	).Width(300))
	tree.Add(0, tree.Horizontal(declareBox(tree, 5, 10, 500)).Height(300))
	tree.Add(0, tree.Overlay(declareBox(tree, 6, 500, 500)).Width(300).Height(200))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 300, Height: 10})
	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 500, Height: 10})
	expectRect(t, tree, 3, m.Rect{Y: 20, Width: 400, Height: 10})
	expectRect(t, tree, 4, m.Rect{Y: 30, Width: 200, Height: 10})
	expectRect(t, tree, 5, m.Rect{Width: 10, Height: 300})
	expectRect(t, tree, 6, m.Rect{Width: 300, Height: 200})
}

func TestARootIsKeptWithinTheScreen(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareBox(tree, 1, 1000, 1000))
	tree.Add(0, declareBox(tree, 2, 1000, 1000).ShrinkX(0).ShrinkY(0))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 800, Height: 600})
	expectRect(t, tree, 2, m.Rect{Width: 1000, Height: 1000})
}

// A parent is not shrunk below what its children's minimums give it, unless its
// author set a size.
func TestAParentsMinimumIsWhatItsChildrensMinimumsGive(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(
			declareBox(tree, 0, 100, 10).MinWidth(80),
			declareBox(tree, 0, 100, 10).MinWidth(60),
		).ID(1).GapX(5),
		tree.Vertical(declareBox(tree, 0, 200, 10).MinWidth(120)).ID(2).Padding(0, 4),
		tree.Horizontal(declareBox(tree, 0, 200, 10).MinWidth(120)).ID(3).Width(50),
		tree.Horizontal(declareBox(tree, 4, 200, 10)).ID(5),
	).Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 145, Height: 10})
	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 128, Height: 10})
	expectRect(t, tree, 3, m.Rect{Y: 20, Width: 50, Height: 10})
	expectRect(t, tree, 5, m.Rect{Y: 30, Width: 100, Height: 10})
	expectRect(t, tree, 4, m.Rect{Y: 30, Width: 100, Height: 10})
}

func TestSpareRoomGoesToWhatStretches(t *testing.T) {
	expectRowWidths(t, []rowCase{
		// v1's TestProcessDistributesHorizontalStretch.
		{"split by weight", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 10).StretchX(1), declareSized(tree, 10).StretchX(3)}
		}, []float32{30, 70}},
		{"off unless asked for", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 10), declareSized(tree, 10).StretchX(1), declareSized(tree, 10).StretchX(0)}
		}, []float32{10, 80, 10}},
		{"a weight below zero is zero", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 10).StretchX(-1), declareSized(tree, 10).StretchX(1)}
		}, []float32{10, 90}},
		{"a maximum stops one and the rest takes what is left", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 10).StretchX(1).MaxWidth(20), declareSized(tree, 10).StretchX(1)}
		}, []float32{20, 80}},
		{"room none can take stays empty", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 10).StretchX(1).MaxWidth(20), declareSized(tree, 10).StretchX(1).MaxWidth(30)}
		}, []float32{20, 30}},
		{"nothing stretches where there is no room to spare", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 60).StretchX(1), declareSized(tree, 60).StretchX(1)}
		}, []float32{50, 50}},
	})
}

func TestAVerticalStretchesItsChildrenDownTheRoomItsGapsLeave(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareBox(tree, 1, 10, 10).StretchY(1),
		declareBox(tree, 2, 10, 10).StretchY(1),
	).Height(100).GapY(10))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 45})
	expectRect(t, tree, 2, m.Rect{Y: 55, Width: 10, Height: 45})
}

// Across the main axis a weight is on or off, and a stretched element fills its
// parent's content box, leaving a size its author set. The cases of a row are
// v1's TestProcessDefiniteStretchRespectsExplicitMainAxis,
// TestProcessDefiniteCrossAxisStretchDoesNotPreserveAspectRatioByDefault and
// TestProcessIntrinsicCrossAxisStretchKeepsVisualIntrinsicSize, with
// StretchY where v1 aligned to stretch and a minimum for a visual's size.
func TestAcrossTheMainAxisAStretchingElementFillsItsParent(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.NewElement().ID(1).Width(40).StretchY(0.5),
		tree.NewElement().ID(2).Width(40).Height(10).StretchY(1),
		tree.NewElement().ID(3).Width(40).StretchY(1).MaxHeight(25),
		tree.NewElement().ID(4).Width(40),
	).Width(200).Height(40).Padding(5, 0))
	tree.Add(0, tree.Horizontal(
		tree.NewElement().ID(5).Width(40).MinHeight(20).StretchY(1),
	).ID(6))
	tree.Add(0, tree.Vertical(
		tree.NewElement().ID(7).Height(10).StretchX(9),
		tree.Overlay(declareBox(tree, 0, 500, 10)).ID(8).StretchX(1).ShrinkX(0),
	).Width(300))
	tree.Add(0, tree.Overlay(tree.NewElement().ID(9).StretchX(1).StretchY(1)).Width(70).Height(60))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Y: 5, Width: 40, Height: 30})
	expectRect(t, tree, 2, m.Rect{X: 40, Y: 5, Width: 40, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 80, Y: 5, Width: 40, Height: 25})
	expectRect(t, tree, 4, m.Rect{X: 120, Y: 5, Width: 40})
	expectRect(t, tree, 6, m.Rect{Width: 40, Height: 20})
	expectRect(t, tree, 5, m.Rect{Width: 40, Height: 20})
	expectRect(t, tree, 7, m.Rect{Width: 300, Height: 10})
	// Stretching never makes an element smaller.
	expectRect(t, tree, 8, m.Rect{Y: 10, Width: 500, Height: 10})
	expectRect(t, tree, 9, m.Rect{Width: 70, Height: 60})
}

func TestARootThatStretchesFillsTheScreen(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.NewElement().ID(1).StretchX(1).StretchY(1))
	tree.Add(0, tree.NewElement().ID(2).Width(10).StretchX(1).StretchY(1))
	tree.LayOut(m.Rect{X: 10, Y: 20, Width: 800, Height: 600}, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 10, Y: 20, Width: 800, Height: 600})
	expectRect(t, tree, 2, m.Rect{X: 10, Y: 20, Width: 10, Height: 600})
}

func TestASpacerStretchesOnBothAxes(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 1, 100, 20),
		tree.Spacer().ID(2),
		declareBox(tree, 3, 50, 20),
	).Width(300).Height(20))
	tree.Add(0, tree.Vertical(
		declareBox(tree, 4, 10, 10),
		tree.Spacer().ID(5).Width(4),
	).ID(6).Height(50))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 100, Width: 150, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 250, Width: 50, Height: 20})
	expectRect(t, tree, 6, m.Rect{Width: 10, Height: 50})
	expectRect(t, tree, 5, m.Rect{Y: 10, Width: 4, Height: 40})
}

// Each size is rounded down, and the units left go to those that lost most,
// the earlier first.
func TestTheSizesAlongALineAreRoundedTogether(t *testing.T) {
	expectRowWidths(t, []rowCase{
		{"three thirds of 100 by stretch", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 0).StretchX(1), declareSized(tree, 0).StretchX(1), declareSized(tree, 0).StretchX(1)}
		}, []float32{34, 33, 33}},
		{"three thirds of 100 by shrink", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 50), declareSized(tree, 50), declareSized(tree, 50)}
		}, []float32{34, 33, 33}},
		{"the unit left goes to the one that lost most", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 0).StretchX(1), declareSized(tree, 0).StretchX(2), declareSized(tree, 0).StretchX(4)}
		}, []float32{14, 29, 57}},
		{"two units left go to the two that lost most", 10, func(tree *tree) []element {
			return []element{declareSized(tree, 0).StretchX(1), declareSized(tree, 0).StretchX(4), declareSized(tree, 0).StretchX(2)}
		}, []float32{1, 6, 3}},
		{"two units left among equals", 12, func(tree *tree) []element {
			return []element{
				declareSized(tree, 0).StretchX(1), declareSized(tree, 0).StretchX(1), declareSized(tree, 0).StretchX(1),
				declareSized(tree, 0).StretchX(1), declareSized(tree, 0).StretchX(1),
			}
		}, []float32{3, 3, 2, 2, 2}},
		// Arithmetic leaves the thirds a hair apart, the last the largest.
		{"one unit left among thirds of different sizes", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 0).StretchX(1), declareSized(tree, 10).StretchX(1), declareSized(tree, 20).StretchX(1)}
		}, []float32{24, 33, 43}},
		{"two units left among thirds of different sizes", 8, func(tree *tree) []element {
			return []element{declareSized(tree, 0).StretchX(1), declareSized(tree, 1).StretchX(1), declareSized(tree, 5).StretchX(1)}
		}, []float32{1, 2, 5}},
		{"one that does not stretch keeps its size among those that do", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 1), declareSized(tree, 0).StretchX(1), declareSized(tree, 0).StretchX(1)}
		}, []float32{1, 50, 49}},
	})
}

// Rooms of tens of thousands of pixels, as a long list has, are split as small
// ones are: float32 cannot sum their fractions to within a pixel.
func TestWhatSharesALongLineAddsUpToIt(t *testing.T) {
	cases := []struct {
		name         string
		length       float32
		childCount   int
		declareLine  func(tree *tree) element
		declareChild func(tree *tree, index int) element
	}{
		{"stretching", 18685, 13, func(tree *tree) element { return tree.Horizontal() },
			func(tree *tree, index int) element { return tree.NewElement().StretchX(float32(1 + index%3)) }},
		{"stretching by weights of no whole number", 4331, 14, func(tree *tree) element { return tree.Horizontal() },
			func(tree *tree, index int) element { return tree.NewElement().StretchX(0.3 + float32(index%7)) }},
		{"a wrapping vertical's columns", 200, 3, func(tree *tree) element {
			return tree.Vertical().Wrap().Height(10).GapX(8)
		}, func(tree *tree, index int) element {
			return tree.Overlay(tree.NewElement().Width(float32(8190 + index*70))).StretchX(1).Height(10)
		}},
		{"shrinking", 16720, 30, func(tree *tree) element { return tree.Horizontal() },
			func(tree *tree, index int) element { return tree.NewElement().Width(float32(1000 + index*7%100)) }},
		{"a grid's columns", 16720, 30, func(tree *tree) element { return tree.Grid().Rows(1) },
			func(tree *tree, index int) element {
				return tree.Overlay(tree.NewElement().Width(float32(1 + index%7))).StretchX(1)
			}},
		{"space between", 29820, 30, func(tree *tree) element {
			return tree.Horizontal().ChildrenAlignmentX(ui.AlignSpaceBetween)
		}, func(tree *tree, _ int) element { return tree.NewElement().Width(1) }},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			line := test.declareLine(tree).Width(test.length).ShrinkX(0)
			for index := range test.childCount {
				line.Children(test.declareChild(tree, index).ID(gameID(index)))
			}
			tree.Add(0, line)
			tree.LayOut(screen, measurer{})

			last, _ := tree.Rect(gameID(test.childCount - 1))
			if last.Max().X != test.length {
				t.Errorf("the last child ends at %v, want %v", last.Max().X, test.length)
			}
		})
	}
}

func TestWhatTheAuthorSetsIsRoundedUp(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 1, 10.2, 10.5),
		declareBox(tree, 2, 10.00001, 10).MaxHeight(8.5),
		declareBox(tree, 3, 10, 10).MinWidth(11.25),
	).ID(4).GapX(2.5).Padding(1.5, 0, 0, 0.1))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 1, Y: 2, Width: 11, Height: 11})
	expectRect(t, tree, 2, m.Rect{X: 15, Y: 2, Width: 10, Height: 9})
	expectRect(t, tree, 3, m.Rect{X: 28, Y: 2, Width: 12, Height: 10})
	expectRect(t, tree, 4, m.Rect{Width: 40, Height: 13})
}

// An element that ignores its children's size is sized as one that has none:
// it gives its parent neither a size nor a minimum from them, and they are
// still laid out within it.
func TestIgnoreChildrenSizeKeepsTheChildrenFromSizingAnElement(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(declareBox(tree, 1, 500, 40).MinWidth(400)).ID(2).Padding(3).IgnoreChildrenSize(),
		declareBox(tree, 3, 100, 10),
	).ID(4))
	tree.Add(0, tree.Vertical(
		tree.Vertical(declareBox(tree, 5, 500, 40)).ID(6).IgnoreChildrenSize().StretchX(1).Height(20),
		declareBox(tree, 7, 100, 10),
	).ID(8))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 4, m.Rect{Width: 100, Height: 16})
	expectRect(t, tree, 2, m.Rect{Width: 6, Height: 6})
	expectRect(t, tree, 1, m.Rect{X: 3, Y: 3, Width: 400})
	expectRect(t, tree, 8, m.Rect{Width: 100, Height: 30})
	expectRect(t, tree, 6, m.Rect{Width: 100, Height: 20})
	expectRect(t, tree, 5, m.Rect{Width: 100, Height: 20})
}
