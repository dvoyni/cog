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
// way, the zero Element as a child and a root, elements placed by edges and
// pivots, in an overlay and out of the layout of a row, and what floats, stays
// on screen, takes layers of its own and is clipped or not.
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
	tree.Add(1002, tree.Overlay(
		tree.NewElement().ID(13).Width(20).Height(10).Left(3).Top(4).PivotLeft(2).PivotTop(1),
		tree.NewElement().ID(14).Right(5).Bottom(6).PivotRight(2).PivotBottom(1),
		tree.NewElement().ID(15).LeftRel(0.1).RightRel(0.2).TopRel(0.3).BottomRel(0.4).
			PivotLeftRel(0.1).PivotRightRel(0.2).PivotTopRel(0.3).PivotBottomRel(0.4),
		tree.Horizontal(
			tree.NewElement().ID(16).Width(10).Height(10),
			tree.NewElement().ID(17).Fill().IgnoreLayout(),
		).Left(1),
	).Width(100).Height(60))
	tree.Add(1003, tree.Overlay(
		ui.WithFloating(
			tree.NewElement().ID(18).Width(20).Height(20),
			tree.NewElement().ID(19).Width(60).Height(10).TopRel(1).AlignX(ui.AlignCenter).
				Layer(5).StayOnScreen(),
		),
		tree.NewElement().ID(20).Width(30).Height(30).Left(40).Layer(-1),
		tree.NewElement().ID(21).Width(30).Height(30).Left(40).IgnoreClip(),
	).Width(50).Height(40))
}

func TestLayingATreeOutTwiceGivesTheSameResult(t *testing.T) {
	tree := newTree()
	declareGateScreen(tree)
	ids := []gameID{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21}
	for row := range gameID(gateRowCount) {
		ids = append(ids, 100+row)
	}

	tree.LayOut(screen)
	first := make([]m.Rect, len(ids))
	for index, id := range ids {
		first[index], _ = tree.Rect(id)
	}
	tree.LayOut(screen)

	for index, id := range ids {
		expectRect(t, tree, id, first[index])
	}
}

func TestDeclaringAndLayingOutAnUnchangedScreenAllocatesNothing(t *testing.T) {
	cases := []struct {
		name          string
		pixelsPerUnit float32
		floating      bool
	}{
		{"one pixel a unit", 1, false},
		{"150%", 1.5, false},
		{"floating point positions", 1.5, true},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			update := func() {
				tree.Reset()
				tree.SetPixelsPerUnit(test.pixelsPerUnit)
				tree.SetFloatingPointPosition(test.floating)
				declareGateScreen(tree)
				tree.LayOut(screen)
				if _, ok := tree.Rect(100 + gateRowCount - 1); !ok {
					t.Fatal("the list's last row was not laid out")
				}
				_, onALayer := tree.Layer(19)
				_, cut := tree.Clip(20)
				_, drawn := tree.DrawOrder(21)
				if !onALayer || !cut || !drawn {
					t.Fatal("what floats and is clipped was not laid out as it should be")
				}
			}
			update()

			allocations := testing.AllocsPerRun(gateMeasuredRunCount, update)
			if allocations != 0 && !raceEnabled {
				t.Errorf("declaring and laying out an unchanged screen allocated %v times, want none", allocations)
			}
		})
	}
}
