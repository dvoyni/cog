package ui_test

import (
	"math"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// v1's TestProcessPreservesVisualAspectRatioWithOneSpecifiedAxis.
func TestAKeptRatioFillsTheAxisNothingElseSets(t *testing.T) {
	cases := []struct {
		name string
		set  func(element) element
		want m.Rect
	}{
		{"width", func(image element) element { return image.Width(80) }, m.Rect{Width: 80, Height: 40}},
		{"height", func(image element) element { return image.Height(30) }, m.Rect{Width: 60, Height: 30}},
		{"relative width", func(image element) element { return image.WidthRel(0.5) }, m.Rect{Width: 100, Height: 50}},
		{"relative height", func(image element) element { return image.HeightRel(0.5) }, m.Rect{Width: 120, Height: 60}},
		{"both set", func(image element) element { return image.Width(80).Height(30) }, m.Rect{Width: 80, Height: 30}},
		{"neither set", func(image element) element { return image }, m.Rect{Width: 40, Height: 20}},
		{"a maximum width", func(image element) element { return image.MaxWidth(20) }, m.Rect{Width: 20, Height: 10}},
		{"a height rounded up", func(image element) element { return image.Width(25) }, m.Rect{Width: 25, Height: 13}},
		{"a width stretched", func(image element) element { return image.StretchX(1) }, m.Rect{Width: 200, Height: 100}},
		{"a height stretched", func(image element) element { return image.StretchY(1) }, m.Rect{Width: 200, Height: 120}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.set(declareImage(tree, 1, 40, 20)))
			tree.LayOut(m.Rect{Width: 200, Height: 120}, measurer{})

			expectRect(t, tree, 1, test.want)
		})
	}
}

// v1's TestProcessDefiniteCrossAxisStretchPreservesVisualAspectRatio,
// TestProcessIntrinsicCrossAxisStretchKeepsVisualIntrinsicSize,
// TestProcessDefiniteCrossAxisStretchDoesNotPreserveAspectRatioByDefault and
// TestProcessDefiniteStretchRespectsExplicitMainAxis.
func TestStretchAcrossAndAKeptRatio(t *testing.T) {
	cases := []struct {
		name    string
		declare func(tree *tree) element
		want    m.Rect
	}{
		{"a row of a set height", func(tree *tree) element {
			return tree.Horizontal(declareImage(tree, 1, 40, 20)).Width(200).Height(30).ChildrenAlignmentY(ui.AlignStretch)
		}, m.Rect{Width: 60, Height: 30}},
		{"a column of a set width", func(tree *tree) element {
			return tree.Vertical(declareImage(tree, 1, 40, 20)).Width(30).Height(200).ChildrenAlignmentX(ui.AlignStretch)
		}, m.Rect{Width: 30, Height: 15}},
		{"an overlay of a set height, stretched by the child", func(tree *tree) element {
			return tree.Overlay(declareImage(tree, 1, 40, 20).AlignY(ui.AlignStretch)).Height(30)
		}, m.Rect{Width: 60, Height: 30}},
		{"a row sized by its content", func(tree *tree) element {
			return tree.Horizontal(declareImage(tree, 1, 40, 20)).ChildrenAlignmentY(ui.AlignStretch)
		}, m.Rect{Width: 40, Height: 20}},
		{"no ratio kept", func(tree *tree) element {
			return tree.Horizontal(declarePicture(tree, 1, 40, 20)).Width(200).Height(30).ChildrenAlignmentY(ui.AlignStretch)
		}, m.Rect{Width: 40, Height: 30}},
		{"a width set", func(tree *tree) element {
			return tree.Horizontal(declareImage(tree, 1, 40, 20).Width(25)).
				Width(200).Height(30).ChildrenAlignmentY(ui.AlignStretch)
		}, m.Rect{Width: 25, Height: 30}},
		{"a height known two elements down", func(tree *tree) element {
			return tree.Horizontal(
				tree.Vertical(declareImage(tree, 1, 40, 20).HeightRel(0.5)),
			).Height(70).Padding(5, 0).ChildrenAlignmentY(ui.AlignStretch)
		}, m.Rect{Y: 5, Width: 60, Height: 30}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.declare(tree))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, test.want)
		})
	}
}

// v1's TestProcessRowReservesWidthForRelativeHeightAspectChild, whose image v1
// made 46 wide: an image takes no height from its siblings here.
func TestAnImageTakesNoHeightFromItsSiblings(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareImage(tree, 2, 40, 20).HeightRel(1),
		declarePicture(tree, 3, 300, 23),
	).ID(1).GapX(8))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 348, Height: 23})
	expectRect(t, tree, 2, m.Rect{Width: 40, Height: 23})
	expectRect(t, tree, 3, m.Rect{X: 48, Width: 300, Height: 23})
}

// v1's TestProcessColumnReservesHeightForRelativeWidthAspectChild: a ratio
// gives a height from a width always.
func TestAColumnIsAsTallAsAnImageOfARelativeWidthTurnsOutToBe(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareImage(tree, 2, 20, 40).WidthRel(1),
		declarePicture(tree, 3, 23, 300),
	).ID(1).GapY(8))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 23, Height: 354})
	expectRect(t, tree, 2, m.Rect{Width: 23, Height: 46})
	expectRect(t, tree, 3, m.Rect{Y: 54, Width: 23, Height: 300})
}

// v1's TestProcessRelativeCrossChildMeasuresAgainstOwnRowHeight.
func TestARowHoldsAnImageOfAShareOfItsOwnHeight(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(declareImage(tree, 2, 40, 20).HeightRel(1)).ID(1).Height(50).Padding(5, 4))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 88, Height: 50})
	expectRect(t, tree, 2, m.Rect{X: 4, Y: 5, Width: 80, Height: 40})
}

// A width follows the height the element will have, and not the one set on it,
// where the room it is in, or a limit, is known to make that another.
func TestAWidthFollowsASetHeightHeldWithinItsRoomAndItsLimits(t *testing.T) {
	tall := func(tree *tree) element { return declareImage(tree, 1, 40, 20).Height(100) }
	cases := []struct {
		name    string
		declare func(tree *tree) element
		want    m.Rect
	}{
		{"shrunk into an overlay", func(tree *tree) element {
			return tree.Overlay(tall(tree)).Height(50)
		}, m.Rect{Width: 100, Height: 50}},
		{"not shrinking", func(tree *tree) element {
			return tree.Overlay(tall(tree).ShrinkY(0)).Height(50)
		}, m.Rect{Width: 200, Height: 100}},
		{"ignoring layout", func(tree *tree) element {
			return tree.Overlay(tall(tree).IgnoreLayout()).Height(50)
		}, m.Rect{Width: 200, Height: 100}},
		// Down a column its siblings decide, so the height set is what is known.
		{"along a column", func(tree *tree) element {
			return tree.Vertical(tall(tree)).Height(50)
		}, m.Rect{Width: 200, Height: 50}},
		{"a maximum", func(tree *tree) element { return tall(tree).MaxHeight(50) }, m.Rect{Width: 100, Height: 50}},
		{"a relative maximum", func(tree *tree) element {
			return tree.Overlay(tall(tree).MaxHeightRel(0.5)).Height(100)
		}, m.Rect{Width: 100, Height: 50}},
		{"a minimum", func(tree *tree) element { return tall(tree).MinHeight(150) }, m.Rect{Width: 300, Height: 150}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.declare(tree))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, test.want)
		})
	}
}

// A height still to come as a share of the parent is none of the ratio's, so the
// column is as tall as its content and the share is of that.
func TestARatioGivesNoHeightToOneThatIsAShare(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.NewElement().ID(2).AspectRatio(2).Width(100).HeightRel(0.5),
		declareBox(tree, 3, 10, 20).ShrinkY(0),
	).ID(1))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 20})
	expectRect(t, tree, 2, m.Rect{Width: 100})
}

// A ratio leaves a height known before the widths as it is, where a minimum width
// is wider than the ratio makes of it.
func TestARatioKeepsTheHeightKnownBeforeTheWidths(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		declareImage(tree, 1, 40, 20).StretchY(1).ShrinkY(0).MinWidth(400),
	).Height(80))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 400, Height: 80})
}

// A visual's ratio is kept inside the padding, as its size is, and the author's
// is of the whole box, as Width and Height are.
func TestTheVisualsRatioIsKeptInsideThePaddingAndTheAuthorsOfTheWholeBox(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareImage(tree, 1, 40, 20).Width(100).Padding(10),
		declareImage(tree, 2, 40, 20).Height(60).Padding(10),
		declareImage(tree, 3, 40, 20).AspectRatio(4).Width(100).Padding(10),
		tree.NewElement().ID(4).AspectRatio(0.5).Height(60).Padding(10),
		tree.NewElement().ID(5).AspectRatio(2).Width(30),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 60})
	expectRect(t, tree, 2, m.Rect{Y: 60, Width: 100, Height: 60})
	expectRect(t, tree, 3, m.Rect{Y: 120, Width: 100, Height: 25})
	expectRect(t, tree, 4, m.Rect{Y: 145, Width: 30, Height: 60})
	expectRect(t, tree, 5, m.Rect{Y: 205, Width: 30, Height: 15})
}

func TestARatioThatIsInfiniteOrNotAboveZeroIsNone(t *testing.T) {
	for _, ratio := range []float32{0, -2, float32(math.Inf(1)), float32(math.Inf(-1))} {
		tree := newTree()
		tree.Add(0, tree.NewElement().ID(1).AspectRatio(2).AspectRatio(ratio).Width(30))
		tree.Add(0, declareImage(tree, 2, 40, 20).AspectRatio(ratio).Width(80))
		tree.Add(0, declareImage(tree, 3, 40, 0).Width(80))
		tree.LayOut(screen, measurer{})

		expectRect(t, tree, 1, m.Rect{Width: 30})
		// The visual's own is kept where the author sets none.
		expectRect(t, tree, 2, m.Rect{Width: 80, Height: 40})
		expectRect(t, tree, 3, m.Rect{Width: 80})
	}
}

func TestAnImageIgnoringItsVisualsSizeKeepsItsRatio(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareImage(tree, 1, 400, 200).IgnoreVisualSize().StretchX(1),
	).Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 50})
}

// An image keeps its aspect in a row whose height or the image's is set. In a
// row sized by its other content it does not follow the row's height.
func TestImagesInARow(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.Horizontal(declareImage(tree, 1, 40, 20), tree.Visual(textVisual{}, textParams{text: "row set"}).ID(11)).
			Height(60).GapX(8).ChildrenAlignmentY(ui.AlignStretch),
		tree.Horizontal(
			declareImage(tree, 2, 40, 20).Height(30), tree.Visual(textVisual{}, textParams{text: "image set"}).ID(12),
		).GapX(8),
		tree.Horizontal(declareImage(tree, 3, 40, 20).ShrinkX(0), declareWrapped(tree, 13, makeWords(40))).
			ID(23).GapX(8).MaxWidth(148).ChildrenAlignmentY(ui.AlignStretch),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 120, Height: 60})
	expectRect(t, tree, 11, m.Rect{X: 128, Width: 70, Height: 60})
	expectRect(t, tree, 2, m.Rect{Y: 60, Width: 60, Height: 30})
	expectRect(t, tree, 23, m.Rect{Y: 90, Width: 148, Height: 80})
	expectRect(t, tree, 3, m.Rect{Y: 90, Width: 40, Height: 80})
	expectRect(t, tree, 13, m.Rect{X: 48, Y: 90, Width: 100, Height: 80})
}

// What a row is short of comes from the largest first, so the text before which
// an icon stands wraps and the icon keeps its size.
func TestAnIconKeepsItsSizeInACappedListOfLongTexts(t *testing.T) {
	tree := newTree()
	declareRow := func(text gameID, characters int) element {
		return tree.Horizontal(declareImage(tree, text+1, 32, 32), declareWrapped(tree, text, makeWords(characters))).
			GapX(8).ChildrenAlignmentY(ui.AlignCenter)
	}
	tree.Add(0, tree.Vertical(declareRow(10, 5), declareRow(20, 50)).ID(1).MaxWidth(300).ChildrenAlignmentX(ui.AlignStretch))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 300, Height: 72})
	expectRect(t, tree, 21, m.Rect{Y: 36, Width: 32, Height: 32})
	expectRect(t, tree, 20, m.Rect{X: 40, Y: 32, Width: 260, Height: 40})
}

// A ratio gives a width from a height only where the height is known before any
// width is: a height shrunk afterwards leaves the width.
func TestAHeightShrunkAfterTheWidthsLeavesTheWidth(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(declareImage(tree, 1, 40, 40)).Height(10))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 40, Height: 10})
}

// A height two opposite edges give is known before any width, in the parent's
// whole box for what ignores layout, so a kept ratio takes its width from it.
func TestAHeightGivenByTwoEdgesGivesAKeptRatioItsWidth(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(declareImage(tree, 1, 40, 20).Top(5).Bottom(5)).Height(40))
	tree.Add(0, tree.Horizontal(declareImage(tree, 2, 40, 20).TopRel(0.25).Bottom(0).IgnoreLayout()).
		Height(40).Padding(10, 0))
	tree.Add(0, declareImage(tree, 3, 40, 20).Top(100).Bottom(470))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Y: 5, Width: 60, Height: 30})
	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 60, Height: 30})
	expectRect(t, tree, 3, m.Rect{Y: 100, Width: 60, Height: 30})
}

// One edge or a pivot places without stretching, and what ignores layout is not
// stretched, so neither gives a ratio a height to take a width from.
func TestAHeightThatIsNotStretchedGivesAKeptRatioNoWidth(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(declareImage(tree, 1, 40, 20).Top(5).StretchY(1)).Height(40))
	tree.Add(0, tree.Overlay(declareImage(tree, 2, 40, 20).StretchY(1).IgnoreLayout()).Height(40))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Y: 5, Width: 40, Height: 20})
	expectRect(t, tree, 2, m.Rect{Width: 40, Height: 20})
}

// A length two opposite edges give is set: the ratio fills the other axis from
// it, and leaves it alone.
func TestALengthGivenByTwoEdgesCountsAsSet(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(declareImage(tree, 1, 40, 20).Left(0).Right(0)).ID(2).Width(100))
	tree.Add(0, tree.Overlay(declareImage(tree, 3, 40, 20).Height(30).Left(5).Right(5)).ID(4))
	tree.Add(0, tree.Overlay(declareImage(tree, 5, 40, 20).Width(80).Top(5).Bottom(5)).ID(6))
	tree.Add(0, tree.Overlay(declareImage(tree, 7, 40, 20).Fill()).Width(100).Height(10))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 50})
	expectRect(t, tree, 2, m.Rect{Width: 100, Height: 50})
	expectRect(t, tree, 4, m.Rect{Width: 50, Height: 30})
	expectRect(t, tree, 3, m.Rect{X: 5, Width: 40, Height: 30})
	expectRect(t, tree, 6, m.Rect{Width: 80, Height: 30})
	expectRect(t, tree, 5, m.Rect{Y: 5, Width: 80, Height: 20})
	expectRect(t, tree, 7, m.Rect{Width: 100, Height: 10})
}

// Relative padding counts while the widths are found where the height it is a
// share of is known by then, as the exact padding does.
func TestARatioTakesItsWidthInsideRelativePaddingOfAKnownHeight(t *testing.T) {
	cases := []struct {
		name    string
		declare func(tree *tree) element
		want    m.Rect
	}{
		{"stretched in a row of a set height", func(tree *tree) element {
			return tree.Horizontal(declareImage(tree, 1, 10, 10).StretchY(1)).Height(100).PaddingRel(0.1, 0)
		}, m.Rect{Y: 10, Width: 80, Height: 80}},
		{"a share of a row of a set height", func(tree *tree) element {
			return tree.Horizontal(declareImage(tree, 1, 10, 10).HeightRel(1)).Height(100).PaddingRel(0.1, 0)
		}, m.Rect{Y: 10, Width: 80, Height: 80}},
		{"in a row itself stretched", func(tree *tree) element {
			return tree.Horizontal(
				tree.Horizontal(declareImage(tree, 1, 10, 10).StretchY(1)).PaddingRel(0.1, 0),
			).Height(100).ChildrenAlignmentY(ui.AlignStretch)
		}, m.Rect{Y: 10, Width: 80, Height: 80}},
		{"the image's own, its height set", func(tree *tree) element {
			return declareImage(tree, 1, 10, 10).Height(100).PaddingTopRel(0.1).PaddingBottomRel(0.1)
		}, m.Rect{Width: 80, Height: 100}},
		{"the image's own, stretched", func(tree *tree) element {
			return tree.Horizontal(declareImage(tree, 1, 10, 10).StretchY(1).PaddingTopRel(0.2)).Height(100)
		}, m.Rect{Width: 80, Height: 100}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.declare(tree))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, test.want)
		})
	}
}

// A height a relative limit holds is whole before a width is taken from it.
func TestARatioTakesItsWidthFromAHeightRoundedUp(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(1).AspectRatio(3).Height(10).MinHeightRel(1.0/3),
	).Height(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 102, Height: 34})
}

// A width taken from a height is no more than the maximum height gives it, so the
// picture keeps its shape.
func TestAMaximumHeightCapsTheWidthARatioGives(t *testing.T) {
	cases := []struct {
		name string
		set  func(image element) element
		want m.Rect
	}{
		{"a maximum height", func(image element) element { return image.MaxHeight(50) }, m.Rect{Width: 100, Height: 50}},
		{"one it does not reach", func(image element) element { return image.MaxHeight(150) },
			m.Rect{Width: 200, Height: 100}},
		{"inside its padding", func(image element) element { return image.MaxHeight(50).Padding(5, 10) },
			m.Rect{Width: 100, Height: 50}},
		{"of the author's ratio", func(image element) element { return image.AspectRatio(1).MaxHeight(50) },
			m.Rect{Width: 50, Height: 50}},
		{"a minimum height beats it", func(image element) element { return image.MinHeight(80).MaxHeight(50) },
			m.Rect{Width: 160, Height: 80}},
		{"a minimum width beats it", func(image element) element { return image.MinWidth(150).MaxHeight(50) },
			m.Rect{Width: 150, Height: 50}},
		{"a smaller maximum width", func(image element) element { return image.MaxWidth(40).MaxHeight(50) },
			m.Rect{Width: 40, Height: 20}},
		{"a set width wins", func(image element) element { return image.Width(200).MaxHeight(50) },
			m.Rect{Width: 200, Height: 50}},
		{"a set height", func(image element) element { return image.Height(80).MaxHeight(50) },
			m.Rect{Width: 100, Height: 50}},
		{"a relative maximum height", func(image element) element { return image.MaxHeightRel(0.1) },
			m.Rect{Width: 120, Height: 60}},
		{"the tighter of two maximums", func(image element) element { return image.MaxHeight(50).MaxHeightRel(0.1) },
			m.Rect{Width: 100, Height: 50}},
		{"a relative minimum height beats it", func(image element) element {
			return image.MinHeightRel(0.15).MaxHeightRel(0.1)
		}, m.Rect{Width: 180, Height: 90}},
		{"a relative one of the author's ratio", func(image element) element {
			return image.AspectRatio(1).MaxHeightRel(0.1)
		}, m.Rect{Width: 60, Height: 60}},
		{"a set width wins over a relative one", func(image element) element {
			return image.Width(200).MaxHeightRel(0.1)
		}, m.Rect{Width: 200, Height: 60}},
		{"inside relative padding", func(image element) element { return image.MaxHeight(50).PaddingRel(0.1, 0.1) },
			m.Rect{Width: 100, Height: 50}},
		{"a relative maximum width", func(image element) element { return image.MaxWidthRel(0.1) },
			m.Rect{Width: 80, Height: 40}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.set(declareImage(tree, 1, 200, 100)))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, test.want)
		})
	}
}

// A relative maximum caps what a ratio gives where the length it is a share of is
// known, and where it is not, it only cuts the length it is set on.
func TestARelativeMaximumCapsWhatARatioGivesWhereItIsKnown(t *testing.T) {
	cases := []struct {
		name    string
		declare func(tree *tree) element
		want    m.Rect
	}{
		{"in a set height", func(tree *tree) element {
			return tree.Overlay(declareImage(tree, 1, 200, 100).MaxHeightRel(0.5)).Height(100)
		}, m.Rect{Width: 100, Height: 50}},
		{"along a column of a set height", func(tree *tree) element {
			return tree.Vertical(declareImage(tree, 1, 200, 100).MaxHeightRel(0.5)).Height(100)
		}, m.Rect{Width: 100, Height: 50}},
		{"in a share of a set height, inside its padding", func(tree *tree) element {
			return tree.Overlay(
				tree.Overlay(declareImage(tree, 1, 200, 100).MaxHeightRel(0.5)).HeightRel(0.5).Padding(20, 0),
			).Height(200)
		}, m.Rect{Y: 20, Width: 60, Height: 30}},
		{"in a height a row is stretched to", func(tree *tree) element {
			return tree.Horizontal(
				tree.Horizontal(declareImage(tree, 1, 200, 100).MaxHeightRel(0.5)),
			).Height(100).ChildrenAlignmentY(ui.AlignStretch)
		}, m.Rect{Width: 100, Height: 50}},
		{"of the whole box, out of the layout", func(tree *tree) element {
			return tree.Horizontal(declareImage(tree, 1, 200, 100).MaxHeightRel(0.5).IgnoreLayout()).
				Height(100).Padding(10)
		}, m.Rect{Width: 100, Height: 50}},
		{"in a height its content gives", func(tree *tree) element {
			return tree.Horizontal(declareImage(tree, 1, 200, 100).MaxHeightRel(0.5))
		}, m.Rect{Width: 200, Height: 50}},
		{"in one it gives around relative padding", func(tree *tree) element {
			return tree.Horizontal(declareImage(tree, 1, 200, 100).MaxHeightRel(0.5).PaddingRel(0.1, 0))
		}, m.Rect{Width: 200, Height: 63}},
		{"in a cell", func(tree *tree) element {
			return tree.Grid(declareImage(tree, 1, 200, 100).MaxHeightRel(0.5)).Height(100)
		}, m.Rect{Width: 200, Height: 50}},
		{"a width in a set width", func(tree *tree) element {
			return tree.Overlay(declareImage(tree, 1, 200, 100).MaxWidthRel(0.5)).Width(100)
		}, m.Rect{Width: 50, Height: 25}},
		{"a width along a row of a set width", func(tree *tree) element {
			return tree.Horizontal(declareImage(tree, 1, 200, 100).MaxWidthRel(0.5)).Width(100)
		}, m.Rect{Width: 50, Height: 25}},
		{"a width taken from a known height", func(tree *tree) element {
			return tree.Horizontal(declareImage(tree, 1, 40, 20).StretchY(1).MaxWidthRel(0.5)).Width(100).Height(100)
		}, m.Rect{Width: 50, Height: 100}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.declare(tree))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, test.want)
		})
	}
}

// A length a ratio finds holds the relative padding that is a share of it, so the
// content box keeps the ratio, the padding rounded up as it is.
func TestALengthARatioFindsHoldsItsRelativePadding(t *testing.T) {
	cases := []struct {
		name string
		set  func(image element) element
		want m.Rect
	}{
		// 125, whose padding of 13 and 13 would leave 99.
		{"a height", func(image element) element { return image.Width(100).PaddingTopRel(0.1).PaddingBottomRel(0.1) },
			m.Rect{Width: 100, Height: 126}},
		{"a width", func(image element) element { return image.Height(100).PaddingLeftRel(0.1).PaddingRightRel(0.1) },
			m.Rect{Width: 126, Height: 100}},
		{"a height from a width stretched", func(image element) element {
			return image.StretchX(1).PaddingTopRel(0.2)
		}, m.Rect{Width: 800, Height: 1000}},
		{"beside an exact side", func(image element) element {
			return image.Width(100).PaddingTopRel(0.75).PaddingBottom(60)
		}, m.Rect{Width: 100, Height: 640}},
		{"in place of the exact one", func(image element) element {
			return image.Width(100).Padding(10, 0).PaddingTopRel(0.5).PaddingBottomRel(0)
		}, m.Rect{Width: 100, Height: 200}},
		{"on every side", func(image element) element { return image.Width(100).PaddingRel(0.25) },
			m.Rect{Width: 100, Height: 100}},
		{"below zero is zero", func(image element) element {
			return image.Width(100).PaddingTopRel(-1).PaddingBottomRel(0.75)
		}, m.Rect{Width: 100, Height: 400}},
		{"of most of it", func(image element) element { return image.Width(100).PaddingRel(0.45, 0) },
			m.Rect{Width: 100, Height: 1000}},
		// No height holds shares of all of it and the picture.
		{"of all of it", func(image element) element { return image.Width(100).PaddingRel(0.5, 0) },
			m.Rect{Width: 100, Height: 100}},
		{"of more than it", func(image element) element { return image.Width(100).Padding(7, 0).PaddingRel(2, 0) },
			m.Rect{Width: 100, Height: 114}},
		{"a width of more than it", func(image element) element { return image.Height(100).PaddingRel(0, 2) },
			m.Rect{Width: 100, Height: 100}},
		{"around no content", func(image element) element { return image.Width(0).PaddingRel(0.1, 0) }, m.Rect{}},
		// The author's ratio is of the whole box.
		{"of the author's ratio", func(image element) element {
			return image.AspectRatio(2).Width(100).PaddingRel(0.1, 0)
		}, m.Rect{Width: 100, Height: 50}},
		{"of all of the author's ratio", func(image element) element {
			return image.AspectRatio(2).Width(100).PaddingRel(0.6, 0)
		}, m.Rect{Width: 100, Height: 50}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.set(declareImage(tree, 1, 10, 10).ShrinkX(0).ShrinkY(0)))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, test.want)
		})
	}
}

// With floating point positions nothing rounds, and the padding is the shares'.
func TestALengthARatioFindsHoldsItsRelativePaddingUnrounded(t *testing.T) {
	tree := newTree()
	tree.SetFloatingPointPosition(true)
	tree.Add(0, declareImage(tree, 1, 10, 10).Width(100).PaddingRel(0.1, 0))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 125})
}

// A length a ratio finds is known, so the relative padding and gap that are shares
// of it count towards the least the element can be.
func TestARelativePaddingAndGapOfALengthARatioFindsCountTowardsTheMinimum(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareWithMinimum(tree, 0, 10, 40),
		declareWithMinimum(tree, 0, 10, 40),
	).ID(1).AspectRatio(1).Width(100).GapYRel(0.3))
	tree.Add(0, tree.Overlay(declareWithMinimum(tree, 0, 10, 90)).
		ID(2).AspectRatio(1).Width(100).PaddingRel(0.1, 0))
	// The gap is a share of what the maximum leaves of it.
	tree.Add(0, tree.Vertical(
		tree.Vertical(declareWithMinimum(tree, 0, 10, 20), declareWithMinimum(tree, 0, 10, 20)).
			ID(3).AspectRatio(1).Width(100).MaxHeight(60).GapYRel(0.1),
		declareBox(tree, 4, 10, 60),
	).Height(50))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 110})
	expectRect(t, tree, 2, m.Rect{Width: 100, Height: 110})
	expectRect(t, tree, 3, m.Rect{Width: 100, Height: 46})
	expectRect(t, tree, 4, m.Rect{Y: 46, Width: 10, Height: 4})
}
