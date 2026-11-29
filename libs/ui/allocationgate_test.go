package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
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
// units, an overlay on another layer, and the zero Element as a child and a
// root.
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
}

func TestLayingATreeOutTwiceGivesTheSameResult(t *testing.T) {
	tree := newTree()
	declareGateScreen(tree)
	ids := []gameID{1, 2, 3, 4, 5, 6, 7, 8}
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
	tree := newTree()
	update := func() {
		tree.Reset()
		declareGateScreen(tree)
		tree.LayOut(screen)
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
