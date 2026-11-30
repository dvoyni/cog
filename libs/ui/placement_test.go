package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

func TestAnEdgeDecidesItsAxisAndAlignmentPlacesAnAxisWithNone(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		declareBox(tree, 1, 10, 10).Left(5),
		declareBox(tree, 2, 10, 10).Right(5),
		declareBox(tree, 3, 10, 10).Top(5).AlignY(ui.AlignEnd),
		declareBox(tree, 4, 10, 10).Bottom(5).AlignX(ui.AlignEnd),
	).Width(100).Height(60).ChildrenAlignmentX(ui.AlignCenter).ChildrenAlignmentY(ui.AlignCenter))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 5, Y: 25, Width: 10, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 85, Y: 25, Width: 10, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 45, Y: 5, Width: 10, Height: 10})
	expectRect(t, tree, 4, m.Rect{X: 90, Y: 45, Width: 10, Height: 10})
}

// The first is the design's label of 300 in an overlay 200 wide: it is shrunk
// to the overlay, as it would be with no edge, and no further for the edge.
func TestOneEdgeOnlyPlacesAndNeverNarrows(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		declareContent(tree, 1, 300, 10).Left(20),
		declareContent(tree, 2, 150, 10).Left(100),
		declareContent(tree, 3, 30, 10).Left(10).StretchX(1),
		declareContent(tree, 4, 30, 10).Right(10),
		tree.Spacer().ID(5).Top(5),
	).Width(200).Height(50).ChildrenAlignmentX(ui.AlignStretch).ChildrenAlignmentY(ui.AlignStretch))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 20, Width: 200, Height: 50})
	expectRect(t, tree, 2, m.Rect{X: 100, Width: 150, Height: 50})
	expectRect(t, tree, 3, m.Rect{X: 10, Width: 30, Height: 50})
	expectRect(t, tree, 4, m.Rect{X: 160, Width: 30, Height: 50})
	expectRect(t, tree, 5, m.Rect{Y: 5, Width: 200})
}

func TestTwoOppositeEdgesGiveTheSizeUnlessOneIsSet(t *testing.T) {
	cases := []struct {
		name  string
		set   func(tree *tree, child element)
		width float32
	}{
		{"between them", func(*tree, element) {}, 160},
		{"nothing stretched past them", func(_ *tree, child element) { child.StretchX(1) }, 160},
		{"a width set", func(_ *tree, child element) { child.Width(50) }, 50},
		{"a share set", func(_ *tree, child element) { child.WidthRel(0.5) }, 100},
		{"a maximum", func(_ *tree, child element) { child.MaxWidth(100) }, 100},
		{"a minimum", func(_ *tree, child element) { child.MinWidth(180) }, 180},
		{"the minimum its content gives", func(tree *tree, child element) {
			child.Children(declareWithMinimum(tree, 2, 170, 10))
		}, 170},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			child := tree.NewElement().ID(1).Height(10).Left(10).Right(30)
			test.set(tree, child)
			tree.Add(0, tree.Overlay(child).Width(200).Height(10))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, m.Rect{X: 10, Width: test.width, Height: 10})
		})
	}
}

// v1's TestProcessSupportsNegativeEdgesAndLayer, its layer being in
// TestALayerCountsFromTheRootsLayerAndIsInherited. Shrinking, on as for every
// element, does not cut what two edges give.
func TestNegativeEdgesReachPastTheParent(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.NewElement().Width(100).Height(80).Children(
		tree.NewElement().ID(1).Left(-10).Right(-20).Top(-5).Bottom(-15),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: -10, Y: -5, Width: 130, Height: 100})
}

// An edge is a share of the parent's content box, rounded up, and the share
// takes the place of the exact edge set beside it.
func TestARelativeEdgeIsAShareOfTheParentsContentBox(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(1).Left(3).LeftRel(0.1).RightRel(0.25).TopRel(0.333).Bottom(0.5),
	).Width(210).Height(110).Padding(5))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 25, Y: 39, Width: 130, Height: 65})
}

// v1's TestLayoutNoneFillUsesContentUnlessChildIgnoresLayout.
func TestFillCoversTheContentBoxAndTheWholeParentWhenItIgnoresLayout(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.NewElement().Width(100).Height(40).Padding(5, 10).Children(
		tree.NewElement().ID(1).Fill(),
		tree.NewElement().ID(2).Fill().IgnoreLayout(),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 10, Y: 5, Width: 80, Height: 30})
	expectRect(t, tree, 2, m.Rect{Width: 100, Height: 40})
}

// v1's TestOverlayButtonKeepsBackgroundAndBorderOutsideLabelPadding, with a
// vertical for the button and a child that fills the label for its text.
func TestFillingLayersOfAButtonCoverItWhateverTheirPadding(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.NewElement().ID(1).Fill().IgnoreLayout(),
		tree.NewElement().ID(2).Fill().IgnoreLayout(),
		tree.NewElement().ID(3).Fill().IgnoreLayout().Padding(8, 16).Children(
			tree.NewElement().ID(4).Fill(),
		),
	).Width(100).Height(40))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 40})
	expectRect(t, tree, 2, m.Rect{Width: 100, Height: 40})
	expectRect(t, tree, 3, m.Rect{Width: 100, Height: 40})
	expectRect(t, tree, 4, m.Rect{X: 16, Y: 8, Width: 68, Height: 24})
}

// A root is placed on the screen the way an overlay places a child.
func TestARootIsPlacedByItsEdgesOnTheScreen(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareBox(tree, 1, 100, 50).Right(10).Bottom(20))
	tree.Add(0, tree.NewElement().ID(2).Fill())
	tree.Add(0, tree.NewElement().ID(3).Left(10).Right(30).TopRel(0.5).BottomRel(0))
	tree.LayOut(m.Rect{X: 10, Y: 20, Width: 800, Height: 600}, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 700, Y: 550, Width: 100, Height: 50})
	expectRect(t, tree, 2, m.Rect{X: 10, Y: 20, Width: 800, Height: 600})
	expectRect(t, tree, 3, m.Rect{X: 20, Y: 320, Width: 760, Height: 300})
}

// v1's TestProcessMeasuresAbsoluteChildrenFromPixelAnchors.
func TestAParentIsSizedFromItsChildsExactEdges(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.NewElement().ID(1).Children(
		declareContent(tree, 2, 20, 10).Left(5).Right(7).Top(3).Bottom(4),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 32, Height: 17})
	expectRect(t, tree, 2, m.Rect{X: 5, Y: 3, Width: 20, Height: 10})
}

// v1's TestOverlayMeasuresToChildPinnedWithPixelEdgesOnly: a parent is sized
// around a child pinned by exact edges, and takes nothing from one two relative
// edges size.
func TestExactEdgesSizeAParentAndTwoOppositeRelativeOnesDoNot(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		tree.Overlay(declareContent(tree, 1, 40, 20).Left(0).Right(0).Top(0).Bottom(0)).ID(2),
		tree.Overlay(declareContent(tree, 3, 40, 20).Fill()).ID(4),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 40, Height: 20})
	expectRect(t, tree, 2, m.Rect{Width: 40, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 40})
	expectRect(t, tree, 4, m.Rect{X: 40})
}

// v1's TestProcessEdgeFillMatchesDimensionFillInIntrinsicParent: a filling
// child still gives its parent nothing, but a relative size now counts its
// content, where v1 gave the parent the other child's size alone.
func TestAFillingChildGivesNothingAndARelativeSizeCountsItsContent(t *testing.T) {
	cases := []struct {
		name string
		fill func(background element)
		want m.Rect
	}{
		{"two relative edges", func(background element) { background.Fill() }, m.Rect{Width: 20, Height: 10}},
		{"a relative size", func(background element) {
			background.LeftRel(0).WidthRel(1).TopRel(0).HeightRel(1)
		}, m.Rect{Width: 100, Height: 50}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			background := declareContent(tree, 2, 100, 50)
			test.fill(background)
			tree.Add(0, tree.NewElement().ID(1).Children(background, tree.NewElement().Width(20).Height(10)))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, test.want)
			expectRect(t, tree, 2, test.want)
		})
	}
}

func TestTwoOppositeRelativeEdgesGiveAParentOnlyAnAuthorsMinimum(t *testing.T) {
	cases := []struct {
		name  string
		set   func(child element)
		width float32
	}{
		{"nothing", func(element) {}, 0},
		{"a minimum", func(child element) { child.MinWidth(30) }, 30},
		{"a minimum above a maximum", func(child element) { child.MinWidth(30).MaxWidth(10) }, 30},
		{"a share minimum, which waits", func(child element) { child.MinWidthRel(0.5) }, 0},
		{"not the exact edges beside them", func(child element) { child.Left(7).Right(8) }, 0},
		{"its size, where one is set", func(child element) { child.Width(60) }, 60},
		{"its content, under a relative size", func(child element) { child.WidthRel(1) }, 100},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			child := declareContent(tree, 2, 100, 10).LeftRel(0).RightRel(0)
			test.set(child)
			tree.Add(0, tree.Overlay(child).ID(1))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, m.Rect{Width: test.width, Height: 10})
		})
	}
}

// The exact edge counts while the parent is sized, as nothing does for a
// relative one, and the share then places the element.
func TestARelativeEdgeWaitsForTheParentToBeSized(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(declareBox(tree, 2, 20, 10).Left(10).LeftRel(0.5)).ID(1))
	tree.Add(0, tree.Overlay(declareBox(tree, 4, 60, 40).TopRel(1)).ID(3))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 30, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 15, Width: 20, Height: 10})
	expectRect(t, tree, 3, m.Rect{Width: 60, Height: 40})
	expectRect(t, tree, 4, m.Rect{Y: 40, Width: 60, Height: 40})
}

// A negative edge places its element past the side and takes nothing from the
// parent's size, as in v1.
func TestANegativeEdgeAddsNothingToTheParentsSize(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(declareBox(tree, 2, 20, 10).Left(-5).Top(-3)).ID(1))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 20, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: -5, Y: -3, Width: 20, Height: 10})
}

// Without the edge in the minimum of the element holding it, the two would
// shrink as equals, to 40 and 20.
func TestAParentsMinimumCountsItsChildsExactEdges(t *testing.T) {
	expectRowWidths(t, []rowCase{
		{"the edge and the child's minimum", 60, func(tree *tree) []element {
			return []element{
				tree.Overlay(tree.NewElement().MinWidth(40).Left(10)),
				declareSized(tree, 100),
			}
		}, []float32{50, 10}},
	})
}

// A horizontal or vertical places its children itself: their edges neither move
// nor size them, nor count in its size.
func TestEdgesDoNothingOnAChildOfAHorizontalOrVertical(t *testing.T) {
	cases := []struct {
		name   string
		layout func(tree *tree, children ...element) element
		second m.Rect
	}{
		{"horizontal", (*tree).Horizontal, m.Rect{X: 10}},
		{"vertical", (*tree).Vertical, m.Rect{Y: 10}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.layout(tree,
				declareBox(tree, 2, 10, 10).Left(50).Top(50).Right(3).Bottom(3).PivotLeft(5).PivotTop(5),
				tree.NewElement().ID(3).Fill(),
			).ID(1))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, m.Rect{Width: 10, Height: 10})
			expectRect(t, tree, 2, m.Rect{Width: 10, Height: 10})
			expectRect(t, tree, 3, test.second)
		})
	}
}

// v1's TestProcessResolvesPivotsAndClipsChildren, without the clip.
func TestAPivotShiftsAnElementFromWhereItsEdgePlacesIt(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.NewElement().ID(1).Width(100).Height(80).Left(20).Top(30).PivotLeft(10).PivotTop(5).Children(
		declareContent(tree, 2, 20, 10).Left(90),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 10, Y: 25, Width: 100, Height: 80})
	expectRect(t, tree, 2, m.Rect{X: 100, Y: 25, Width: 20, Height: 10})
}

// pivotCase is what a child's setters are to give it along the X axis.
type pivotCase struct {
	name string
	set  func(child element)
	want extent
}

// expectPlacedAlongX lays out, for each case, a child holding content 20 wide in
// an overlay 100 wide that centres its children, and fails t unless the child
// lies as wanted along the X axis.
func expectPlacedAlongX(t *testing.T, cases []pivotCase) {
	t.Helper()
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			child := declareContent(tree, 1, 20, 10)
			test.set(child)
			tree.Add(0, tree.Overlay(child).Width(100).ChildrenAlignmentX(ui.AlignCenter))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, m.Rect{X: test.want.position, Width: test.want.length, Height: 10})
		})
	}
}

func TestPivotsAlongAnAxis(t *testing.T) {
	expectPlacedAlongX(t, []pivotCase{
		{"at the start with no edge, not aligned", func(child element) { child.PivotLeft(5) }, extent{-5, 20}},
		{"a share of its own length", func(child element) { child.PivotLeftRel(0.5) }, extent{-10, 20}},
		{"at the start with no edge, not stretched", func(child element) {
			child.PivotLeft(5).StretchX(1)
		}, extent{-5, 20}},
		{"at the end with no edge", func(child element) { child.PivotRight(5) }, extent{40, 20}},
		{"beside the left edge", func(child element) { child.Left(30).PivotLeft(5) }, extent{25, 20}},
		{"the other one beside the left edge", func(child element) { child.Left(30).PivotRight(5) }, extent{30, 20}},
		{"beside the right edge", func(child element) { child.Right(30).PivotRight(5) }, extent{55, 20}},
		{"the other one beside the right edge", func(child element) { child.Right(30).PivotLeft(5) }, extent{50, 20}},
		{"below zero", func(child element) { child.Left(30).PivotLeft(-5).PivotRightRel(-1) }, extent{30, 20}},
		{"a share replacing the exact one", func(child element) {
			child.Left(30).PivotLeft(2).PivotLeftRel(0.5)
		}, extent{20, 20}},
		{"two edges, each at its pivot", func(child element) {
			child.Left(0).Right(0).PivotLeft(10).PivotRight(20)
		}, extent{-10, 130}},
		{"two edges and relative pivots", func(child element) {
			child.Left(0).Right(0).PivotLeftRel(0.25).PivotRightRel(0.25)
		}, extent{-50, 200}},
		{"two edges and a relative pivot below zero", func(child element) {
			child.Left(0).Right(0).PivotLeftRel(-0.5)
		}, extent{0, 100}},
		{"two edges, relative pivots taking the whole length", func(child element) {
			child.Left(0).Right(0).PivotLeftRel(0.5).PivotRightRel(0.5)
		}, extent{0, 0}},
		{"two edges and a width", func(child element) {
			child.Left(10).Right(10).Width(20).PivotLeft(4)
		}, extent{6, 20}},
	})
}

// A place a share of the element's own length gives rounds down, as a centring
// offset does, from either edge; a length two edges and such a share give rounds
// up.
func TestPlacesFromRelativePivotsAreWhole(t *testing.T) {
	expectPlacedAlongX(t, []pivotCase{
		{"centred by the left edge", func(child element) {
			child.Width(41).LeftRel(0.5).PivotLeftRel(0.5)
		}, extent{29, 41}},
		{"centred by the right edge", func(child element) {
			child.Width(41).RightRel(0.5).PivotRightRel(0.5)
		}, extent{29, 41}},
		{"centred by alignment", func(child element) { child.Width(41).AlignX(ui.AlignCenter) }, extent{29, 41}},
		{"with no edge", func(child element) { child.Width(41).PivotLeftRel(0.5) }, extent{-21, 41}},
		{"between two edges", func(child element) {
			child.Left(0).Right(0).PivotLeftRel(0.3)
		}, extent{-43, 143}},
	})
}

func TestPivotsTakeNoPartInTheParentsSize(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		declareBox(tree, 2, 20, 10).Left(5).PivotLeft(50).PivotTop(3).PivotBottom(7),
	).ID(1))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 25, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: -45, Y: -3, Width: 20, Height: 10})
}

// It takes no place and no gap, and gives its parent no size.
func TestAnElementThatIgnoresLayoutTakesNoPlaceAmongItsSiblings(t *testing.T) {
	cases := []struct {
		name   string
		layout func(tree *tree, children ...element) element
		second m.Rect
		parent m.Rect
	}{
		{"horizontal", (*tree).Horizontal, m.Rect{X: 15, Width: 10, Height: 10}, m.Rect{Width: 25, Height: 10}},
		{"vertical", (*tree).Vertical, m.Rect{Y: 15, Width: 10, Height: 10}, m.Rect{Width: 10, Height: 25}},
		{"overlay", (*tree).Overlay, m.Rect{Width: 10, Height: 10}, m.Rect{Width: 10, Height: 10}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.layout(tree,
				declareBox(tree, 2, 10, 10),
				declareBox(tree, 3, 30, 30).Left(7).IgnoreLayout(),
				declareBox(tree, 4, 10, 10),
			).ID(1).GapX(5).GapY(5))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, test.parent)
			expectRect(t, tree, 3, m.Rect{X: 7, Width: 30, Height: 30})
			expectRect(t, tree, 4, test.second)
		})
	}
}

func TestALineSharesNeitherRoomNorShortfallWithWhatIgnoresLayout(t *testing.T) {
	expectRowWidths(t, []rowCase{
		{"its weight takes no spare room", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 10).StretchX(1), declareSized(tree, 10).StretchX(1).IgnoreLayout()}
		}, []float32{100, 10}},
		{"it gives up nothing", 100, func(tree *tree) []element {
			return []element{declareSized(tree, 80), declareSized(tree, 80).IgnoreLayout(), declareSized(tree, 20)}
		}, []float32{80, 80, 20}},
		{"its minimum is no part of its parent's", 60, func(tree *tree) []element {
			return []element{
				tree.Overlay(tree.NewElement().MinWidth(50).IgnoreLayout()),
				declareSized(tree, 100),
			}
		}, []float32{0, 60}},
	})
	expectRowWidths(t, []rowCase{
		{"a stretching alignment gives it nothing", 100, func(tree *tree) []element {
			return []element{tree.NewElement(), tree.NewElement().IgnoreLayout()}
		}, []float32{100, 0}},
	}, func(row element) { row.ChildrenAlignmentX(ui.AlignStretch) })
}

// everyContainer is the constructors that lay their children out in different
// ways, in the order of their layouts.
var everyContainer = [...]struct {
	name    string
	layout  ui.Layout
	declare func(tree *tree, children ...element) element
}{
	{"overlay", ui.LayoutNone, (*tree).Overlay},
	{"horizontal", ui.LayoutHorizontal, (*tree).Horizontal},
	{"vertical", ui.LayoutVertical, (*tree).Vertical},
	{"grid", ui.LayoutGrid, (*tree).Grid},
}

func TestAnElementThatIgnoresLayoutIsNeitherStretchedNorShrunk(t *testing.T) {
	for _, test := range everyContainer {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.declare(tree,
				declareBox(tree, 1, 300, 80).IgnoreLayout(),
				declareContent(tree, 2, 20, 10).StretchX(1).StretchY(1).IgnoreLayout(),
				tree.Spacer().ID(3).IgnoreLayout(),
			).Width(100).Height(50).ChildrenAlignmentX(ui.AlignStretch).ChildrenAlignmentY(ui.AlignStretch))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, m.Rect{Width: 300, Height: 80})
			expectRect(t, tree, 2, m.Rect{Width: 20, Height: 10})
			expectRect(t, tree, 3, m.Rect{})
		})
	}
}

func TestARootThatIgnoresLayoutIsNeitherStretchedNorShrunkIntoTheScreen(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareBox(tree, 1, 900, 700).IgnoreLayout())
	tree.Add(0, tree.Spacer().ID(2).IgnoreLayout())
	tree.Add(0, tree.NewElement().ID(3).Fill().IgnoreLayout())
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 900, Height: 700})
	expectRect(t, tree, 2, m.Rect{})
	expectRect(t, tree, 3, screen)
}

// v1's TestIgnoreLayoutChildResolvesAgainstPaddedParentRect, with a second child
// at the far corner.
func TestAnElementThatIgnoresLayoutIsPlacedInItsParentsWholeBox(t *testing.T) {
	for _, test := range everyContainer {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.declare(tree,
				tree.NewElement().Width(40).Height(20),
				declareBox(tree, 1, 10, 10).Left(0).Top(0).IgnoreLayout(),
				declareBox(tree, 2, 10, 10).Right(0).Bottom(0).IgnoreLayout(),
			).Padding(8).Left(0).Top(0))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, m.Rect{Width: 10, Height: 10})
			expectRect(t, tree, 2, m.Rect{X: 46, Y: 26, Width: 10, Height: 10})
		})
	}
}

// A horizontal that ignores layout has no main axis for it: the child's own
// alignment applies on both axes, and the parent's reads as across one.
func TestAnElementThatIgnoresLayoutIsAlignedOnAnAxisWithNoEdge(t *testing.T) {
	cases := []extentCase{
		{ui.AlignStart, []extent{{0, 10}, {90, 10}}},
		{ui.AlignCenter, []extent{{45, 10}, {90, 10}}},
		{ui.AlignEnd, []extent{{90, 10}, {90, 10}}},
		{ui.AlignStretch, []extent{{0, 10}, {90, 10}}},
		{ui.AlignSpaceBetween, []extent{{0, 10}, {90, 10}}},
		{ui.AlignSpaceAround, []extent{{45, 10}, {90, 10}}},
		{ui.AlignBaseline, []extent{{45, 10}, {90, 10}}},
	}
	expectExtents(t, cases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Horizontal(
			declareBox(tree, 1, 10, 10).IgnoreLayout(),
			declareBox(tree, 2, 10, 10).IgnoreLayout().AlignX(ui.AlignEnd),
		).Width(100).Padding(10).ChildrenAlignmentX(alignment))
	}, extentFromRectX)
}

// What ignores layout is centred or put at the end even where it is larger than
// its parent, beside a child in the layout that lies at the start there.
func TestAnElementThatIgnoresLayoutIsAlignedEvenWhenLargerThanItsParent(t *testing.T) {
	cases := []extentCase{
		{ui.AlignStart, []extent{{0, 201}, {0, 201}}},
		{ui.AlignCenter, []extent{{-51, 201}, {0, 201}}},
		{ui.AlignEnd, []extent{{-101, 201}, {0, 201}}},
		{ui.AlignStretch, []extent{{0, 201}, {0, 201}}},
		{ui.AlignSpaceBetween, []extent{{0, 201}, {0, 201}}},
		{ui.AlignSpaceAround, []extent{{-51, 201}, {0, 201}}},
		{ui.AlignBaseline, []extent{{-51, 201}, {0, 201}}},
	}
	expectExtents(t, cases, func(tree *tree, alignment ui.Alignment) {
		tree.Add(0, tree.Overlay(
			declareBox(tree, 1, 201, 10).IgnoreLayout(),
			declareBox(tree, 2, 201, 10).ShrinkX(0),
		).Width(100).ChildrenAlignmentX(alignment))
	}, extentFromRectX)
}

// A tooltip with no edge across takes its anchor's alignment, so one wider than
// a button that centres its children is centred under it.
func TestATooltipWiderThanItsAnchorIsCentredUnderIt(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareBox(tree, 1, 40, 20),
		declareBox(tree, 2, 100, 10).IgnoreLayout().TopRel(1),
		declareBox(tree, 3, 10, 50).IgnoreLayout().AlignY(ui.AlignEnd),
	).Width(60).ChildrenAlignmentX(ui.AlignCenter).Left(100))
	tree.Add(0, declareBox(tree, 4, 900, 700).IgnoreLayout().AlignX(ui.AlignCenter).AlignY(ui.AlignEnd))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 80, Y: 20, Width: 100, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 125, Y: -30, Width: 10, Height: 50})
	expectRect(t, tree, 4, m.Rect{X: -50, Y: -100, Width: 900, Height: 700})
}

// Shares are of the parent's whole box, padding and all, and count while the
// element is sized where the parent's size is a number set on it: a maximum of
// half of it would hold the element at 40 if it were of the content box.
func TestTheSharesOfAnElementThatIgnoresLayoutAreOfItsParentsWholeBox(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		tree.NewElement().ID(1).WidthRel(0.5).HeightRel(0.5).LeftRel(0.1).IgnoreLayout(),
		declareContent(tree, 2, 200, 10).MaxWidthRel(0.5).IgnoreLayout(),
	).Width(100).Height(50).Padding(10))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 10, Width: 50, Height: 25})
	expectRect(t, tree, 2, m.Rect{Width: 50, Height: 10})
}
