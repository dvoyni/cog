package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

func TestARelativeSizeIsAShareOfTheParentsContentBoxAndOfTheScreenForARoot(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.NewElement().ID(1).WidthRel(0.5).Height(10),
		tree.Overlay(tree.NewElement().ID(2).WidthRel(1).HeightRel(0.5)).Width(100).Height(40).Padding(5, 10),
	).Width(300).Height(100).Padding(0, 20))
	tree.Add(0, tree.NewElement().ID(3).WidthRel(0.25).HeightRel(0.5))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 20, Width: 130, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 30, Y: 15, Width: 80, Height: 15})
	expectRect(t, tree, 3, m.Rect{Width: 200, Height: 300})
}

func TestSharesAlongALineAreRoundedTogether(t *testing.T) {
	third := func(tree *tree) element { return tree.NewElement().WidthRel(1.0 / 3) }
	expectRowWidths(t, []rowCase{
		{"three thirds of 100", 100, func(tree *tree) []element {
			return []element{third(tree), third(tree), third(tree)}
		}, []float32{34, 33, 33}},
		// Their content's minimum does not hold them at three rounded up
		// shares: a share beats it, as any size the author sets does.
		{"with content wider than a third", 100, func(tree *tree) []element {
			content := func() element { return tree.NewElement().MinWidth(50) }
			return []element{third(tree).Children(content()), third(tree).Children(content()), third(tree).Children(content())}
		}, []float32{34, 33, 33}},
		{"one share alone is rounded up", 101, func(tree *tree) []element {
			return []element{tree.NewElement().WidthRel(0.5)}
		}, []float32{51}},
		{"shares past the room are shrunk, the largest first", 100, func(tree *tree) []element {
			return []element{tree.NewElement().WidthRel(1), declareSized(tree, 40)}
		}, []float32{60, 40}},
		{"a share below zero is zero", 100, func(tree *tree) []element {
			return []element{tree.NewElement().Width(30).WidthRel(-1), declareSized(tree, 40)}
		}, []float32{0, 40}},
		{"a share stretches past itself", 100, func(tree *tree) []element {
			return []element{tree.NewElement().WidthRel(0.1).StretchX(1), declareSized(tree, 40)}
		}, []float32{60, 40}},
	})
}

// A limit that is a share keeps its fraction along a line, as a size does.
func TestRelativeLimitsAlongALineAreRoundedTogether(t *testing.T) {
	const third = 1.0 / 3
	repeat := func(declare func() element) []element { return []element{declare(), declare(), declare()} }
	expectRowWidths(t, []rowCase{
		{"minimums", 100, func(tree *tree) []element {
			return repeat(func() element { return tree.NewElement().MinWidthRel(third) })
		}, []float32{34, 33, 33}},
		{"minimums with shrink off", 100, func(tree *tree) []element {
			return repeat(func() element { return tree.NewElement().MinWidthRel(third).ShrinkX(0) })
		}, []float32{34, 33, 33}},
		{"minimums larger sizes are shrunk to", 100, func(tree *tree) []element {
			return repeat(func() element { return declareSized(tree, 60).MinWidthRel(third) })
		}, []float32{34, 33, 33}},
		{"minimums the content is above", 103, func(tree *tree) []element {
			return []element{
				declareContent(tree, 0, 35, 10).MinWidthRel(third).ShrinkX(0),
				tree.NewElement().MinWidthRel(third).ShrinkX(0),
				tree.NewElement().StretchX(1),
			}
		}, []float32{35, 34, 34}},
		// Across a parent of a set width a share is whole, as its minimum is then.
		{"a minimum between two edges", 60, func(tree *tree) []element {
			child := tree.NewElement().Fill().MinWidthRel(third)
			return []element{tree.Overlay(child).Width(100), declareSized(tree, 100)}
		}, []float32{34, 26}},
		{"maximums with shrink off", 100, func(tree *tree) []element {
			return repeat(func() element { return declareSized(tree, 60).MaxWidthRel(third).ShrinkX(0) })
		}, []float32{34, 33, 33}},
	})

	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.NewElement().ID(1).MinHeightRel(third).ShrinkY(0),
		tree.NewElement().ID(2).MinHeightRel(third).ShrinkY(0),
		tree.NewElement().ID(3).MinHeightRel(third).ShrinkY(0),
	).Width(10).Height(100).ChildrenAlignmentX(ui.AlignStretch))
	tree.Add(0, tree.Horizontal(
		tree.NewElement().ID(4).MinWidthRel(third).Height(10),
		tree.NewElement().ID(5).MinWidthRel(third).Height(10),
		tree.NewElement().ID(6).MinWidthRel(third).Height(10),
	).Wrap().Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 34})
	expectRect(t, tree, 3, m.Rect{Y: 67, Width: 10, Height: 33})
	expectRect(t, tree, 6, m.Rect{X: 67, Width: 33, Height: 10})
}

// A child that shares no room with a sibling along an axis has its share rounded
// up there.
func TestAShareAcrossIsRoundedUp(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(tree.NewElement().ID(1).WidthRel(1.0/3).Height(10)).Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 34, Height: 10})
}

func TestARelativeAndAnExactLimitBothApplyTheTighterWinning(t *testing.T) {
	// Each child is in a horizontal 200 wide.
	expectRowWidths(t, []rowCase{
		{"the relative maximum is tighter", 200, func(tree *tree) []element {
			return []element{declareSized(tree, 150).MaxWidth(120).MaxWidthRel(0.5)}
		}, []float32{100}},
		{"the exact maximum is tighter", 200, func(tree *tree) []element {
			return []element{declareSized(tree, 150).MaxWidth(80).MaxWidthRel(0.5)}
		}, []float32{80}},
		{"the relative minimum is tighter", 200, func(tree *tree) []element {
			return []element{declareSized(tree, 10).MinWidth(20).MinWidthRel(0.25)}
		}, []float32{50}},
		{"the exact minimum is tighter", 200, func(tree *tree) []element {
			return []element{declareSized(tree, 10).MinWidth(60).MinWidthRel(0.25)}
		}, []float32{60}},
		{"a minimum beats a maximum", 200, func(tree *tree) []element {
			return []element{declareSized(tree, 150).MinWidthRel(0.5).MaxWidthRel(0.25)}
		}, []float32{100}},
		{"a relative maximum stops stretching", 200, func(tree *tree) []element {
			return []element{declareSized(tree, 10).StretchX(1).MaxWidthRel(0.25), declareSized(tree, 10).StretchX(1)}
		}, []float32{50, 150}},
		{"a relative minimum stops shrinking", 200, func(tree *tree) []element {
			return []element{declareSized(tree, 300).MinWidthRel(0.75), declareSized(tree, 300)}
		}, []float32{150, 50}},
		// The author's minimum, a relative one too, beats the content's.
		{"a relative minimum below the content's lets it shrink", 200, func(tree *tree) []element {
			return []element{
				tree.NewElement().MinWidthRel(0.1).Children(tree.NewElement().MinWidth(300)),
				declareSized(tree, 180),
			}
		}, []float32{100, 100}},
	})
}

func TestRelativeLimitsBoundAnElementAcrossAndARootOnTheScreen(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.NewElement().ID(1).Width(500).MaxWidthRel(0.5).Height(10),
		tree.NewElement().ID(2).Width(10).MinWidthRel(0.5).Height(10),
		tree.NewElement().ID(3).StretchX(1).MaxWidthRel(0.75).Height(10),
	).Width(200))
	tree.Add(0, tree.Horizontal(
		tree.NewElement().ID(4).Width(10).Height(500).MaxHeightRel(0.5),
		tree.NewElement().ID(5).Width(10).Height(5).MinHeightRel(0.25),
	).Height(80))
	tree.Add(0, tree.NewElement().ID(6).Width(900).Height(900).MaxWidthRel(0.5).MaxHeightRel(0.5))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 10})
	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 100, Height: 10})
	expectRect(t, tree, 3, m.Rect{Y: 20, Width: 150, Height: 10})
	expectRect(t, tree, 4, m.Rect{Width: 10, Height: 40})
	expectRect(t, tree, 5, m.Rect{X: 10, Width: 10, Height: 20})
	expectRect(t, tree, 6, m.Rect{Width: 400, Height: 300})
}

// A cap that is a share of a content-sized parent does not hold the child while
// the parent is sized from it.
func TestARelativeLimitDoesNotCountWhereTheParentIsSizedFromItsChildren(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.NewElement().ID(1).Width(300).Height(10).MaxWidthRel(0.5),
	).ID(2))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Width: 300, Height: 10})
	expectRect(t, tree, 1, m.Rect{Width: 150, Height: 10})
}

// Where the parent's size is a number its setters give, a child's share of it
// counts while the parent is sized: here towards the least the parent can be
// shrunk to.
func TestAShareOfASetSizeCountsWhileTheParentIsSized(t *testing.T) {
	cases := []struct {
		name string
		set  func(element) element
		want float32
	}{
		{"an exact width", func(parent element) element { return parent.Width(300) }, 150},
		{"a share of a set width", func(parent element) element { return parent.WidthRel(3) }, 150},
		{"none, so the share waits", func(parent element) element { return parent }, 100},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			child := tree.NewElement().Width(200).Height(10).MinWidthRel(0.5)
			tree.Add(0, tree.Horizontal(test.set(tree.Horizontal(child).ID(1))).Width(100))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, m.Rect{Width: test.want, Height: 10})
		})
	}
}

// Padding is a share of the element's whole box along each axis. The child
// stretches into the content box, so its rectangle is that box.
func TestRelativePaddingTakesOneToFourSharesOfTheWholeBox(t *testing.T) {
	cases := []struct {
		name string
		pad  func(element) element
		want m.Rect
	}{
		{"one value", func(given element) element { return given.PaddingRel(0.1) },
			m.Rect{X: 20, Y: 10, Width: 160, Height: 80}},
		{"top and bottom, left and right", func(given element) element { return given.PaddingRel(0.1, 0.2) },
			m.Rect{X: 40, Y: 10, Width: 120, Height: 80}},
		{"top, left and right, bottom", func(given element) element { return given.PaddingRel(0.1, 0.2, 0.3) },
			m.Rect{X: 40, Y: 10, Width: 120, Height: 60}},
		{"top, right, bottom, left", func(given element) element { return given.PaddingRel(0.1, 0.2, 0.3, 0.4) },
			m.Rect{X: 80, Y: 10, Width: 80, Height: 60}},
		{"sides", func(given element) element {
			return given.PaddingTopRel(0.1).PaddingRightRel(0.2).PaddingBottomRel(0.3).PaddingLeftRel(0.4)
		}, m.Rect{X: 80, Y: 10, Width: 80, Height: 60}},
		{"a relative side replaces the exact one", func(given element) element {
			return given.Padding(7).PaddingLeftRel(0.5).PaddingTopRel(0)
		}, m.Rect{X: 100, Width: 93, Height: 93}},
		{"below zero is zero", func(given element) element { return given.Padding(7).PaddingRel(-1) },
			m.Rect{Width: 200, Height: 100}},
		{"rounded up", func(given element) element { return given.PaddingLeftRel(0.001) },
			m.Rect{X: 1, Width: 199, Height: 100}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			child := tree.NewElement().ID(1).StretchX(1).StretchY(1)
			tree.Add(0, test.pad(tree.Overlay(child).Width(200).Height(100)))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, test.want)
		})
	}
}

// The parent is sized with the exact padding, which the relative one then
// replaces, and what no longer fits its content box shrinks.
func TestExactPaddingCountsWhileTheParentIsSizedAndRelativePaddingReplacesIt(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(tree.NewElement().ID(2).Width(100).Height(50)).
		ID(1).Padding(8).PaddingRel(0.1))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 116, Height: 66})
	expectRect(t, tree, 2, m.Rect{X: 12, Y: 7, Width: 92, Height: 50})
}

// Where a size is set the padding that is a share of it is known, and counts
// towards the least the element can be shrunk to.
func TestRelativePaddingOfASetSizeCountsTowardsTheMinimum(t *testing.T) {
	padded := func(tree *tree) element { return tree.Overlay(declareWithMinimum(tree, 9, 50, 10)) }
	expectRowWidths(t, []rowCase{
		{"a set width", 100, func(tree *tree) []element {
			return []element{padded(tree).Width(100).PaddingRel(0, 0.2), declareSized(tree, 100)}
		}, []float32{90, 10}},
		{"none, so the exact padding counts", 100, func(tree *tree) []element {
			return []element{padded(tree).PaddingRel(0, 0.2), declareSized(tree, 100)}
		}, []float32{50, 50}},
	})

	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Overlay(declareWithMinimum(tree, 9, 10, 50)).ID(1).Height(100).PaddingRel(0.2, 0),
		declareBox(tree, 2, 10, 100),
	).Height(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 90})
	expectRect(t, tree, 2, m.Rect{Y: 90, Width: 10, Height: 10})
}

// A relative gap is a share of the content box along the gap's axis.
func TestARelativeGapIsAShareOfTheContentBox(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 1, 10, 10),
		declareBox(tree, 2, 10, 10),
	).Width(120).Padding(0, 10).GapXRel(0.1).GapYRel(9))
	tree.Add(0, tree.Vertical(
		declareBox(tree, 3, 10, 10),
		declareBox(tree, 4, 10, 10),
	).Height(50).GapYRel(-0.1).GapXRel(9))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 30, Width: 10, Height: 10})
	expectRect(t, tree, 4, m.Rect{Y: 5, Width: 10, Height: 10})
}

// The parent is sized with the exact gap, and the share leaves the line less
// room.
func TestExactGapCountsWhileTheParentIsSizedAndARelativeGapReplacesIt(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 2, 50, 10),
		declareBox(tree, 3, 50, 10),
	).ID(1).GapX(10).GapXRel(0.2))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 110, Height: 10})
	expectRect(t, tree, 2, m.Rect{Width: 44, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 66, Width: 44, Height: 10})
}

// Where the content box is known before the element is sized, a gap that is a share
// of it is known too, and counts towards the least the element can be shrunk to.
func TestARelativeGapOfAKnownContentBoxCountsTowardsTheMinimum(t *testing.T) {
	declarePair := func(tree *tree) []element {
		return []element{declareWithMinimum(tree, 0, 30, 10), declareWithMinimum(tree, 0, 30, 10)}
	}
	expectRowWidths(t, []rowCase{
		{"a row of a set width", 100, func(tree *tree) []element {
			return []element{tree.Horizontal(declarePair(tree)...).Width(100).GapXRel(0.2), declareSized(tree, 100)}
		}, []float32{80, 20}},
		{"inside its padding", 100, func(tree *tree) []element {
			return []element{
				tree.Horizontal(declarePair(tree)...).Width(100).Padding(0, 5).GapXRel(0.1), declareSized(tree, 100),
			}
		}, []float32{79, 21}},
		{"a grid", 100, func(tree *tree) []element {
			return []element{tree.Grid(declarePair(tree)...).Columns(2).Width(100).GapXRel(0.2), declareSized(tree, 100)}
		}, []float32{80, 20}},
		{"columns", 100, func(tree *tree) []element {
			return []element{
				tree.Vertical(declarePair(tree)...).Wrap().Width(100).Height(10).GapXRel(0.2), declareSized(tree, 100),
			}
		}, []float32{80, 20}},
		{"no set width, so the exact gap counts", 100, func(tree *tree) []element {
			return []element{tree.Horizontal(declarePair(tree)...).GapX(4).GapXRel(0.2), declareSized(tree, 200)}
		}, []float32{64, 36}},
	})
}

func TestAWrappingHorizontalOfASetHeightHasItsRelativeGapsInItsMinimum(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(
			declareBox(tree, 2, 40, 20), declareBox(tree, 3, 40, 20), declareBox(tree, 4, 40, 20),
		).ID(1).Wrap().Width(90).Height(100).GapYRel(0.1),
		declareBox(tree, 5, 10, 100),
	).Height(80))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 90, Height: 50})
	expectRect(t, tree, 5, m.Rect{Y: 50, Width: 10, Height: 30})
	expectRect(t, tree, 4, m.Rect{Y: 25, Width: 40, Height: 20})
}

func TestRelativePaddingOfNoValuesOrMoreThanFourPanics(t *testing.T) {
	tree := newTree()
	expectPanic(t, "PaddingRel takes one to four", func() { tree.NewElement().PaddingRel() })
	expectPanic(t, "PaddingRel takes one to four", func() { tree.NewElement().PaddingRel(1, 2, 3, 4, 5) })
}

// v1's TestProcessEdgeFillMatchesDimensionFillInIntrinsicParent, its filler
// sized by shares of the parent. v1 sized the parent as though such a child
// were not there, at 20 by 10; its content counts here.
func TestAChildOfARelativeSizeCountsItsContentForItsParent(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.NewElement().ID(1).Children(
		declareContent(tree, 2, 100, 50).WidthRel(1).HeightRel(1),
		tree.NewElement().Width(20).Height(10),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 50})
	expectRect(t, tree, 2, m.Rect{Width: 100, Height: 50})
}

// v1's TestMeasureResolvesResponsiveRootSize, laid out on the screen it was
// measured against.
func TestARootOfARelativeWidthWithinExactLimits(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(tree.NewElement().Width(50).Height(30)).
		ID(1).WidthRel(0.5).MinWidth(200).MaxWidth(400).Padding(10))
	tree.LayOut(m.Rect{Width: 600, Height: 400}, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 300, Height: 50})
}

// The parent is sized from its child's exact width, which the relative one then
// replaces; the parent is not sized again.
func TestExactAndRelativeSizesAreKeptApart(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.NewElement().ID(1).Width(200).WidthRel(0.5).Height(10),
		tree.Overlay(tree.NewElement().Width(80).Height(10)).ID(2).WidthRel(0.25),
	).ID(3))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 3, m.Rect{Width: 200, Height: 20})
	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 10})
	// A relative size counts its content while the parent is sized.
	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 50, Height: 10})
}
