package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// gateRowCount is how many rows the gate's screen lists, enough for its
// elements to outgrow those a tree starts with.
const gateRowCount = 400

// gateMeasuredRunCount is how many times the gate declares its screen while it
// counts, besides AllocsPerRun's own warm-up run: its count a run is rounded
// down, so fewer allocations than this over them all, made by the runtime or
// the test framework meanwhile, count none.
const gateMeasuredRunCount = 10

// declareGateScreen declares a screen through every constructor and setter: a
// header over a list of rows added in a loop, more of them than it has room
// for, a footer whose children stretch and shrink into thirds and parts of
// units, an overlay on another layer, a bar of relative sizes aligned every
// way, the zero Element as a child and a root, and what declareGateVisuals
// declares.
func declareGateScreen(tree *tree) {
	list := tree.Vertical().Width(300).Height(400).GapY(2).ShrinkY(2)
	for row := range gameID(gateRowCount) {
		list.Children(tree.Horizontal(
			tree.Overlay().Width(16).Height(16).ShrinkX(0),
			tree.Spacer().Width(8),
			tree.NewElement().Width(100).Height(16).MaxHeight(18),
			element{},
		).ID(100 + row).Height(20).MinHeight(float32(row % 3)).GapX(4).Padding(2))
	}
	tree.Add(0, tree.Vertical(
		tree.Horizontal(tree.Overlay().Width(40).Height(40)).ID(1).Height(48).
			PaddingTop(4).PaddingRight(4).PaddingBottom(4).PaddingLeft(4),
		list,
		tree.Horizontal(
			tree.NewElement().ID(3).StretchX(1).StretchY(1).MaxWidth(20),
			tree.NewElement().ID(4).StretchX(1),
			tree.NewElement().ID(5).StretchX(1),
		).Width(101).Height(8),
		tree.Horizontal(
			tree.NewElement().ID(6).Width(300).MinWidth(20),
			tree.NewElement().ID(7).Width(300).ShrinkX(3),
			tree.Vertical(tree.NewElement().Width(90)).ID(8).IgnoreChildrenSize().Width(50).MaxWidth(60),
		).Width(100).Height(8),
	).Width(320).Height(480).Padding(8, 10).GapY(4), element{})
	tree.Add(1000, tree.Overlay(tree.Overlay().ID(2).Width(10).Height(10)).Padding(1, 2, 3))
	tree.Add(1001, tree.Horizontal(
		tree.NewElement().ID(9).Width(30).WidthRel(0.25).Height(10).AlignY(ui.AlignEnd),
		tree.NewElement().ID(10).MinWidth(5).MinWidthRel(0.1).MaxWidth(90).MaxWidthRel(0.2).
			HeightRel(0.5).MinHeightRel(0.1).MaxHeightRel(0.9),
		tree.Vertical(
			tree.NewElement().Width(10).Height(5).AlignX(ui.AlignEnd),
			tree.NewElement().ID(11).Width(10).Height(5).AlignX(ui.AlignBaseline),
		).GapY(1).GapYRel(0.1).ChildrenAlignmentX(ui.AlignCenter).ChildrenAlignmentY(ui.AlignSpaceAround),
		tree.Vertical(tree.NewElement().ID(12)).ChildrenAlignmentY(ui.AlignStretch),
	).Width(200).Height(40).PaddingRel(0.05, 0.02).
		PaddingTopRel(0.1).PaddingRightRel(0.01).PaddingBottomRel(0.1).PaddingLeftRel(0.01).
		GapX(2).GapXRel(0.05).ChildrenAlignmentX(ui.AlignSpaceBetween).ChildrenAlignmentY(ui.AlignStretch).
		AlignX(ui.AlignCenter).AlignY(ui.AlignEnd))
	tree.Add(1002, declareGateVisuals(tree))
}

// gateVisualRowCount is how many rows of visuals the gate's screen lists, enough
// to outgrow the places the tree makes at once for visuals of one type of
// params.
const gateVisualRowCount = 100

// declareGateVisuals declares a list through every call a visual takes part in:
// rows on baselines of an image keeping its ratio and wrapped text, a visual
// with a minimum, one ignored but for its ratio, and an author's ratio.
func declareGateVisuals(tree *tree) element {
	list := tree.Vertical().ID(13).MaxWidth(200).Height(300).ChildrenAlignmentX(ui.AlignStretch)
	for range gateVisualRowCount {
		list.Children(tree.Horizontal(
			tree.Visual(pictureVisual{}, pictureParams{width: 32, height: 32}).PreserveAspectRatio(),
			tree.Visual(textVisual{}, textParams{text: "text long enough to wrap in its list", wraps: true}),
			tree.Horizontal(
				tree.Visual(glyphVisual{}, glyphParams{width: 10, height: 20, ascent: 15}),
			).ChildrenAlignmentY(ui.AlignBaseline),
		).GapX(8).ChildrenAlignmentY(ui.AlignBaseline))
	}
	return tree.Vertical(
		list,
		tree.NewElement().ID(14).AspectRatio(2).Width(50).
			Visual(nineSliceVisual{}, nineSliceParams{size: m.Vec2{X: 20, Y: 20}, minimum: m.Vec2{X: 4, Y: 4}}),
		tree.Visual(pictureVisual{}, pictureParams{width: 40, height: 20}).ID(15).
			IgnoreVisualSize().PreserveAspectRatio().Height(30),
	)
}

func TestLayingATreeOutTwiceGivesTheSameResult(t *testing.T) {
	tree := newTree()
	declareGateScreen(tree)
	ids := []gameID{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}
	for row := range gameID(gateRowCount) {
		ids = append(ids, 100+row)
	}

	tree.LayOut(screen, measurer{})
	first := make([]m.Rect, len(ids))
	for index, id := range ids {
		first[index], _ = tree.Rect(id)
	}
	tree.LayOut(screen, measurer{})

	for index, id := range ids {
		expectRect(t, tree, id, first[index])
	}
}

func TestDeclaringAndLayingOutAnUnchangedScreenAllocatesNothing(t *testing.T) {
	tree := newTree()
	update := func() {
		tree.Reset()
		declareGateScreen(tree)
		measured := tree.Visual(textVisual{}, textParams{text: "measured on its own", wraps: true}).Padding(4)
		if size := tree.Measure(measured, m.Vec2{X: 100, Y: 100}, measurer{}); size.Y == 0 {
			t.Fatal("the element measured alone has no height")
		}
		tree.LayOut(screen, measurer{})
		if _, ok := tree.Rect(100 + gateRowCount - 1); !ok {
			t.Fatal("the list's last row was not laid out")
		}
	}
	update()

	allocations := testing.AllocsPerRun(gateMeasuredRunCount, update)
	if allocations != 0 && !raceEnabled {
		t.Errorf("declaring and laying out an unchanged screen allocated %v times, want none", allocations)
	}
}
