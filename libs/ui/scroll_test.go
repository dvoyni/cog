package ui_test

import (
	"fmt"
	"math"
	"runtime"
	"slices"
	"testing"
	"time"
	"weak"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// listID is the ID of the scroll area most of these tests declare, above those of what is
// in it.
const listID gameID = 100

type scrollPositions = ui.ScrollPositions[gameID]

type interfaceState = ui.Interface[gameID, windowID, measurer, drawer, material]

// update lays trees out on the screen by the scroll positions state keeps, has it keep those
// they end up with, and answers the trees as they are placed.
func update(state *interfaceState, trees ...*tree) placedTrees {
	return updateBy(&scrollPositions{}, state, trees...)
}

// updateBy does what update does, by positions, which may have been used before.
func updateBy(positions *scrollPositions, state *interfaceState, trees ...*tree) placedTrees {
	var placed placedTrees
	state.ReadScrollPositions(positions)
	for _, tree := range trees {
		tree.SetScrollPositions(positions)
	}
	for _, tree := range trees {
		placed = append(placed, placeTree(tree))
	}
	placed.SettleScrollPositions(positions)
	state.KeepScrollPositions(positions)
	return placed
}

// newInstantState answers an interface in which nothing glides.
func newInstantState() *interfaceState {
	state := &interfaceState{}
	state.SetInstantScroll(true)
	return state
}

// declareRows answers count boxes 20 by 20 with the IDs from 1 up.
func declareRows(tree *tree, count int) []element { return declareBoxes(tree, count, 20, 20) }

// declareList declares a list of count rows, up to height high, that scrolls.
func declareList(tree *tree, count int, height float32) element {
	return tree.Vertical(declareRows(tree, count)...).ID(listID).ScrollY().MaxHeight(height)
}

// expectPosition fails t unless the scroll area with id is at position and can get to
// furthest.
func expectPosition(t *testing.T, tree *tree, id gameID, position, furthest m.Vec2) {
	t.Helper()
	gotPosition, gotFurthest, ok := tree.ScrollPosition(id)
	if !ok || gotPosition != position || gotFurthest != furthest {
		t.Errorf("the area is at %v of %v, declared: %v, want at %v of %v", gotPosition, gotFurthest, ok, position, furthest)
	}
}

func TestAListGrowsWithItsContentUpToItsMaximumAndThenScrolls(t *testing.T) {
	cases := []struct {
		rowCount       int
		wantHeight     float32
		furthestToGoTo float32
	}{{0, 0, 0}, {3, 60, 0}, {5, 100, 0}, {8, 100, 60}}
	for _, test := range cases {
		t.Run(fmt.Sprint(test.rowCount), func(t *testing.T) {
			tree := newTree()
			tree.Add(0, declareList(tree, test.rowCount, 100).MinWidth(20))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, listID, m.Rect{Width: 20, Height: test.wantHeight})
			expectPosition(t, tree, listID, m.Vec2{}, m.Vec2{Y: test.furthestToGoTo})
		})
	}
}

// The list's parent sees its content's size and nothing of its minimum, so it gives up room
// before the header, the larger first, and the footer keeps its minimum.
func TestAScrollAreaGivesUpRoomDownToNothingUnlessAMinimumIsSet(t *testing.T) {
	// Its rows have minimums of their own.
	declareFirmList := func(tree *tree) element {
		list := tree.Vertical().ScrollY().MaxHeight(500)
		for range 10 {
			list.Children(tree.Visual(nineSliceVisual{}, nineSliceParams{size: m.Vec2{X: 20, Y: 20}, minimum: m.Vec2{X: 20, Y: 20}}))
		}
		return list
	}
	declareColumn := func(tree *tree, height float32, list element) element {
		return tree.Vertical(
			tree.Visual(nineSliceVisual{}, nineSliceParams{size: m.Vec2{X: 20, Y: 30}, minimum: m.Vec2{Y: 30}}).ID(201),
			list,
			tree.Visual(nineSliceVisual{}, nineSliceParams{size: m.Vec2{X: 20, Y: 30}, minimum: m.Vec2{Y: 30}}).ID(202),
		).ID(200).Height(height)
	}
	tree := newTree()
	tree.Add(0,
		declareColumn(tree, 150, declareFirmList(tree).ID(listID)),
		declareColumn(tree, 40, declareFirmList(tree).ID(203)).ID(204).Left(50),
		declareColumn(tree, 40, declareFirmList(tree).ID(205).MinHeight(25)).ID(206).Left(100),
	)
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 201, m.Rect{Width: 20, Height: 30})
	expectRect(t, tree, listID, m.Rect{Y: 30, Width: 20, Height: 90})
	expectRect(t, tree, 202, m.Rect{Y: 120, Width: 20, Height: 30})
	expectRect(t, tree, 203, m.Rect{X: 50, Y: 30, Width: 20})
	expectRect(t, tree, 205, m.Rect{X: 100, Y: 30, Width: 20, Height: 25})
}

// Along the axis it scrolls, what an area holds is as long as it asks to be, however it is
// laid out, and stretched as far as the visible box alone. Along the other it is shrunk.
func TestContentIsNeverShrunkAndOnlyStretchedIntoTheVisibleBox(t *testing.T) {
	cases := []struct {
		name    string
		declare func(tree *tree) element
		want    map[gameID]m.Rect
	}{
		{"a line", func(tree *tree) element {
			return tree.Vertical(declareBox(tree, 1, 300, 80), declareBox(tree, 2, 20, 80).StretchY(1)).ScrollY()
		}, map[gameID]m.Rect{1: {Width: 100, Height: 80}, 2: {Y: 80, Width: 20, Height: 80}}},
		{"a line with room to spare", func(tree *tree) element {
			return tree.Vertical(declareBox(tree, 1, 20, 30), declareBox(tree, 2, 20, 30).StretchY(1)).ScrollY()
		}, map[gameID]m.Rect{1: {Width: 20, Height: 30}, 2: {Y: 30, Width: 20, Height: 70}}},
		{"across a line", func(tree *tree) element {
			return tree.Vertical(declareBox(tree, 1, 300, 80), tree.NewElement().ID(2).Height(80)).
				ScrollX().ChildrenAlignmentX(ui.AlignStretch)
		}, map[gameID]m.Rect{1: {Width: 300, Height: 50}, 2: {Y: 50, Width: 100, Height: 50}}},
		{"an overlay", func(tree *tree) element {
			return tree.Overlay(declareBox(tree, 1, 300, 80), tree.NewElement().ID(2).Fill()).ScrollX().ScrollY()
		}, map[gameID]m.Rect{1: {Width: 300, Height: 80}, 2: {Width: 100, Height: 100}}},
		{"a grid", func(tree *tree) element {
			return tree.Grid(declareBox(tree, 1, 80, 80), declareBox(tree, 2, 80, 80)).Columns(1).ScrollY()
		}, map[gameID]m.Rect{1: {Width: 80, Height: 80}, 2: {Y: 80, Width: 80, Height: 80}}},
		{"a grid with room to spare", func(tree *tree) element {
			return tree.Grid(tree.Spacer().ID(1), tree.Spacer().ID(2)).Columns(1).ScrollY()
		}, map[gameID]m.Rect{1: {Width: 100, Height: 50}, 2: {Y: 50, Width: 100, Height: 50}}},
		{"a grid's cell", func(tree *tree) element {
			// A cell is none of the visible box, and its child is shrunk into it.
			return tree.Grid(declareBox(tree, 1, 80, 150), tree.NewElement().ID(2).HeightRel(2).Width(5)).Columns(2).ScrollY()
		}, map[gameID]m.Rect{1: {Width: 80, Height: 150}, 2: {X: 94, Width: 5, Height: 150}}},
		{"what keeps its ratio", func(tree *tree) element {
			return tree.Overlay(declareImage(tree, 1, 40, 20).Height(150)).ScrollX().ScrollY()
		}, map[gameID]m.Rect{1: {Width: 300, Height: 150}}},
		{"columns", func(tree *tree) element {
			return tree.Vertical(declareBoxes(tree, 4, 80, 50)...).Wrap().ScrollX()
		}, map[gameID]m.Rect{2: {Y: 50, Width: 80, Height: 50}, 3: {X: 80, Width: 80, Height: 50}}},
		{"nothing is shrunk by its own weight", func(tree *tree) element {
			return tree.Horizontal(declareBox(tree, 1, 80, 20).ShrinkX(5), declareBox(tree, 2, 80, 20)).ScrollX()
		}, map[gameID]m.Rect{1: {Width: 80, Height: 20}, 2: {X: 80, Width: 80, Height: 20}}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, test.declare(tree).ID(listID).Width(100).Height(100))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, listID, m.Rect{Width: 100, Height: 100})
			for id, want := range test.want {
				expectRect(t, tree, id, want)
			}
		})
	}
}

// A wrapped line is as tall as what is in it asks to be, and holds each in it to that, as a
// cell does.
func TestAWrappedLineOfAScrollAreaHoldsWhatIsInItToItsHeight(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(declareBox(tree, 1, 80, 20), tree.NewElement().ID(2).Width(5).HeightRel(2)).
		ID(listID).Wrap().ScrollY().Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 80, Width: 5, Height: 20})
}

func TestTextInASidewaysScrollAreaDoesNotWrapWithoutAWidthOrAMaximum(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareWrapped(tree, 1, makeWords(40)),
		declareWrapped(tree, 2, makeWords(40)).MaxWidth(200),
	).ID(listID).ScrollX().Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 400, Height: 20})
	expectRect(t, tree, 2, m.Rect{Y: 20, Width: 200, Height: 40})
	expectPosition(t, tree, listID, m.Vec2{}, m.Vec2{X: 300})
}

// A share, an edge, a wrapping direction and a grid choosing its shape go by what shows of
// the content.
func TestTheRoomOfContentIsTheVisibleBox(t *testing.T) {
	tree := newTree()
	tree.Add(0,
		tree.Vertical(declareBox(tree, 1, 20, 300), tree.NewElement().ID(2).Width(20).HeightRel(0.5)).
			ID(listID).ScrollY().Width(100).Height(100).PaddingBottom(20),
		tree.Overlay(declareBox(tree, 3, 20, 300), declareBox(tree, 4, 20, 20).Bottom(10), declareBox(tree, 5, 20, 20).TopRel(0.5)).
			ID(listID+1).ScrollY().Height(100).Left(100),
		tree.Horizontal(declareBox(tree, 6, 60, 20), declareBox(tree, 7, 60, 20), declareBox(tree, 8, 150, 20)).
			ID(listID+2).ScrollX().Wrap().Width(100).Top(100),
		tree.Vertical(declareBox(tree, 9, 20, 60), declareBox(tree, 10, 20, 60), declareBox(tree, 11, 20, 150)).
			ID(listID+3).ScrollY().Wrap().Height(100).Top(200),
		tree.Grid(declareBox(tree, 12, 40, 70), declareBox(tree, 13, 40, 70), declareBox(tree, 14, 40, 70)).
			ID(listID+4).ScrollY().Width(100).Top(300).MaxHeight(100),
		tree.Vertical(declareBox(tree, 15, 300, 20), declareBox(tree, 16, 20, 20).AlignX(ui.AlignEnd)).
			ID(listID+5).ScrollX().Width(100).Top(400),
	)
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Y: 300, Width: 20, Height: 40})
	expectPosition(t, tree, listID, m.Vec2{}, m.Vec2{Y: 260})
	expectRect(t, tree, 4, m.Rect{X: 100, Y: 70, Width: 20, Height: 20})
	expectRect(t, tree, 5, m.Rect{X: 100, Y: 50, Width: 20, Height: 20})
	expectRect(t, tree, 7, m.Rect{Y: 120, Width: 60, Height: 20})
	expectRect(t, tree, 8, m.Rect{Y: 140, Width: 150, Height: 20})
	expectPosition(t, tree, listID+2, m.Vec2{}, m.Vec2{X: 50})
	expectRect(t, tree, 10, m.Rect{X: 20, Y: 200, Width: 20, Height: 60})
	expectRect(t, tree, 11, m.Rect{X: 40, Y: 200, Width: 20, Height: 150})
	expectPosition(t, tree, listID+3, m.Vec2{}, m.Vec2{Y: 50})
	// The grid takes as many columns as fit its width, and its rows are as tall as they ask.
	expectRect(t, tree, 13, m.Rect{X: 50, Y: 300, Width: 40, Height: 70})
	expectRect(t, tree, 14, m.Rect{Y: 370, Width: 40, Height: 70})
	expectPosition(t, tree, listID+4, m.Vec2{}, m.Vec2{Y: 40})
	expectRect(t, tree, 16, m.Rect{X: 80, Y: 420, Width: 20, Height: 20})
}

// Rows set on a grid that no child reaches are part of its content, with their gaps.
func TestTheContentOfAGridIsAllItsRows(t *testing.T) {
	tree := newTree()
	tree.Add(0,
		tree.Grid(declareBox(tree, 1, 20, 90)).ID(listID).Columns(1).Rows(3).GapY(10).ScrollY().MaxHeight(100),
		// The last row is as tall as its child asks to be, which a share then makes smaller.
		tree.Grid(declareBox(tree, 2, 20, 90), declareBox(tree, 3, 20, 90).HeightRel(0.5)).ID(listID+1).Columns(1).ScrollY().MaxHeight(100),
	)
	tree.LayOut(screen, measurer{})

	expectPosition(t, tree, listID, m.Vec2{}, m.Vec2{Y: 10})
	expectPosition(t, tree, listID+1, m.Vec2{}, m.Vec2{Y: 80})
}

func TestScrolledContentIsMovedAndWhatIgnoresLayoutStays(t *testing.T) {
	tree := newTree()
	var state interfaceState
	tree.Add(0, tree.Vertical(
		declareBox(tree, 1, 20, 80),
		tree.Overlay(declareBox(tree, 3, 10, 10).IgnoreLayout(), declareBox(tree, 4, 10, 10)).ID(2).Height(80),
		declareBox(tree, 5, 20, 20).IgnoreLayout().Top(200),
	).ID(listID).ScrollY().Width(100).Height(100).Padding(10))
	tree.ScrollTo(listID, m.Vec2{Y: 30})
	update(&state, tree)

	expectRect(t, tree, listID, m.Rect{Width: 100, Height: 100})
	expectRect(t, tree, 1, m.Rect{X: 10, Y: -20, Width: 20, Height: 80})
	expectRect(t, tree, 2, m.Rect{X: 10, Y: 60, Width: 10, Height: 80})
	expectRect(t, tree, 3, m.Rect{X: 10, Y: 60, Width: 10, Height: 10})
	expectRect(t, tree, 4, m.Rect{X: 10, Y: 60, Width: 10, Height: 10})
	expectRect(t, tree, 5, m.Rect{Y: 200, Width: 20, Height: 20})
	// What ignores layout adds nothing to the content.
	expectPosition(t, tree, listID, m.Vec2{Y: 30}, m.Vec2{Y: 80})
}

// The content box of a label or an image holds all of it and is moved, cut to the whole
// rectangle, and what is drawn over the whole box is not moved.
func TestAVisualsContentBoxIsItsContentsMoved(t *testing.T) {
	tree := newTree()
	var state interfaceState
	tree.Add(0,
		declareWrapped(tree, listID, makeWords(80)).ScrollY().Width(220).Height(60).Padding(10),
		declareWrapped(tree, listID+1, makeWords(80)).ScrollX().Width(200).Left(300),
		declareImage(tree, listID+2, 40, 100).ScrollY().Width(80).MaxHeight(50).Top(100),
		declareImage(tree, listID+3, 100, 40).ScrollX().Height(80).MaxWidth(50).Top(200),
		declareImage(tree, listID+4, 100, 400).ScrollX().ScrollY().Width(50).Height(50).Top(300),
		declareWrapped(tree, listID+5, makeWords(20)).ScrollY().Width(200).Height(60).Top(400),
		declareImage(tree, listID+6, 40, 10).ScrollX().ScrollY().Width(50).Height(50).Top(500),
	)
	for area := range gameID(7) {
		tree.ScrollTo(listID+area, m.Vec2{X: 15, Y: 25})
	}
	update(&state, tree)

	notes := draw(tree)

	want := []struct {
		box, contentBox m.Rect
		measuredWidth   float32
		isCut           bool
	}{
		{m.Rect{Width: 220, Height: 60}, m.Rect{X: 10, Y: -15, Width: 200, Height: 80}, 200, true},
		{m.Rect{X: 300, Width: 200, Height: 20}, m.Rect{X: 285, Width: 800, Height: 20}, 800, true},
		{m.Rect{Y: 100, Width: 80, Height: 50}, m.Rect{Y: 75, Width: 80, Height: 200}, 80, true},
		{m.Rect{Y: 200, Width: 50, Height: 80}, m.Rect{X: -15, Y: 200, Width: 200, Height: 80}, 100, true},
		{m.Rect{Y: 300, Width: 50, Height: 50}, m.Rect{X: -15, Y: 275, Width: 100, Height: 400}, 100, true},
		// What fits is neither moved nor cut.
		{m.Rect{Y: 400, Width: 200, Height: 60}, m.Rect{Y: 400, Width: 200, Height: 60}, 200, false},
		{m.Rect{Y: 500, Width: 50, Height: 50}, m.Rect{Y: 500, Width: 50, Height: 50}, 50, false},
	}
	for index, note := range notes {
		clip, isCut := note.element.ContentClip.Get()
		isMeasured := math.Abs(float64(note.element.MeasuredWidth-want[index].measuredWidth)) < 0.01
		if note.element.Box != want[index].box || note.element.ContentBox != want[index].contentBox || !isMeasured {
			t.Errorf("visual %d is drawn in %+v, content box %+v, measured %v wide, want %+v",
				index, note.element.Box, note.element.ContentBox, note.element.MeasuredWidth, want[index])
		}
		if isCut != want[index].isCut || isCut && clip != want[index].box {
			t.Errorf("visual %d's content is cut to %+v, cut: %v, want %+v, %v", index, clip, isCut, want[index].box, want[index].isCut)
		}
	}
}

func TestAVisualsContentBoxReachesAsFarAsTheChildrenDo(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareNamed(tree, "list").Children(declareRows(tree, 10)...).Layout(ui.LayoutVertical).
		ID(listID).ScrollY().Height(100))
	tree.LayOut(screen, measurer{})

	if got, want := draw(tree)[0].element.ContentBox, (m.Rect{Width: 20, Height: 200}); got != want {
		t.Errorf("the content box is %+v, want %+v", got, want)
	}
}

// canvas reads a clip of no area as none, so a visual is not asked to cut by one.
func TestAnAreaOfNoSizeDrawsNoneOfItsContent(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareWrapped(tree, listID, "text").ScrollY().Height(0))
	tree.LayOut(screen, measurer{})

	if notes := draw(tree); len(notes) != 0 {
		t.Errorf("drew %+v, want nothing", notes)
	}
}

func TestContentIsCutToTheWholeRectangleForTheEyeAndThePointer(t *testing.T) {
	tree := newTree()
	var state interfaceState
	tree.Add(0, declareList(tree, 10, 100).Padding(10))
	tree.ScrollTo(listID, m.Vec2{Y: 25})
	placed := update(&state, tree)

	// The second row shows over the padding, as far as the rectangle goes.
	box := m.Rect{Width: 40, Height: 100}
	expectRect(t, tree, 1, m.Rect{X: 10, Y: -15, Width: 20, Height: 20})
	expectClip(t, tree, 1, box)
	expectNoClip(t, tree, 2)
	expectClip(t, tree, 6, box)
	expectTarget(t, placed, m.Vec2{X: 15, Y: 2}, 1)
	expectTarget(t, placed, m.Vec2{X: 15, Y: 8}, 2)
	expectTarget(t, placed, m.Vec2{X: 15, Y: 99}, 6)
	expectTarget(t, placed, m.Vec2{X: 2, Y: 50}, listID)
	expectNoTarget(t, placed, m.Vec2{X: 15, Y: 102}, false)
}

func TestAScrollPositionNeverPassesEitherEnd(t *testing.T) {
	cases := []struct{ asked, want m.Vec2 }{
		{m.Vec2{Y: 30}, m.Vec2{Y: 30}},
		{m.Vec2{Y: -30}, m.Vec2{}},
		{m.Vec2{X: 40, Y: 100}, m.Vec2{Y: 100}},
		{m.Vec2{Y: math.MaxFloat32}, m.Vec2{Y: 100}},
	}
	for _, test := range cases {
		t.Run(fmt.Sprint(test.asked), func(t *testing.T) {
			tree := newTreeAt(2)
			var state interfaceState
			tree.Add(0, declareList(tree, 10, 100))
			tree.ScrollTo(listID, test.asked)
			update(&state, tree)

			expectPosition(t, tree, listID, test.want, m.Vec2{Y: 100})
			expectRect(t, tree, 1, m.Rect{Y: -test.want.Y, Width: 20, Height: 20})
		})
	}
}

// Arithmetic's hair past the visible box is nothing to scroll to.
func TestContentThatFitsButForAHairHasNowhereToGo(t *testing.T) {
	tree := newTree()
	tree.SetFloatingPointPosition(true)
	tree.Add(0, declareBox(tree, listID, 100, 100).ScrollY().Children(declareBox(tree, 1, 20, 100.005)))
	tree.LayOut(screen, measurer{})

	expectPosition(t, tree, listID, m.Vec2{}, m.Vec2{})
}

func TestAPositionIsPulledBackWhereTheContentShrinks(t *testing.T) {
	tree := newTree()
	var state interfaceState
	declare := func(rowCount int) {
		tree.Reset()
		tree.Add(0, declareList(tree, rowCount, 100))
	}
	declare(10)
	tree.ScrollTo(listID, m.Vec2{Y: 100})
	update(&state, tree)
	declare(7)
	update(&state, tree)
	expectPosition(t, tree, listID, m.Vec2{Y: 40}, m.Vec2{Y: 40})
	declare(10)
	update(&state, tree)
	expectPosition(t, tree, listID, m.Vec2{Y: 40}, m.Vec2{Y: 100})
}

func TestAPositionIsKeptWhileItsAreaIsNotDeclared(t *testing.T) {
	tree := newTree()
	var state interfaceState
	tree.Add(0, declareList(tree, 10, 100))
	tree.ScrollTo(listID, m.Vec2{Y: 30})
	update(&state, tree)

	tree.Reset()
	update(&state, tree)
	if _, _, ok := tree.ScrollPosition(listID); ok {
		t.Error("an area not declared answers a position")
	}
	tree.Reset()
	tree.Add(0, declareList(tree, 10, 100))
	update(&state, tree)

	expectPosition(t, tree, listID, m.Vec2{Y: 30}, m.Vec2{Y: 100})
}

func TestScrollToOfAnAreaNotDeclaredIsKeptForWhenItIs(t *testing.T) {
	tree := newTree()
	var state interfaceState
	// An element with the ID that does not scroll is no area.
	tree.Add(0, tree.NewElement().ID(listID))
	tree.ScrollTo(listID, m.Vec2{Y: 10})
	tree.ScrollTo(listID, m.Vec2{Y: 300})
	update(&state, tree)
	tree.Reset()
	update(&state, tree)
	tree.Reset()
	tree.Add(0, declareList(tree, 10, 100))
	update(&state, tree)

	expectPosition(t, tree, listID, m.Vec2{Y: 100}, m.Vec2{Y: 100})
}

// The area is in the tree laid out first, and the last call for it, in the tree laid out
// last, wins.
func TestScrollToReachesAnAreaOfAnotherTree(t *testing.T) {
	listTree := newTree()
	otherTree := newTree()
	var state interfaceState
	listTree.Add(0, declareList(listTree, 10, 100))
	listTree.ScrollTo(listID, m.Vec2{Y: 10})
	otherTree.ScrollTo(listID, m.Vec2{Y: 50})
	update(&state, listTree, otherTree)
	expectPosition(t, listTree, listID, m.Vec2{Y: 50}, m.Vec2{Y: 100})

	listTree.Reset()
	otherTree.Reset()
	listTree.Add(0, declareList(listTree, 10, 100))
	update(&state, otherTree, listTree)
	expectPosition(t, listTree, listID, m.Vec2{Y: 50}, m.Vec2{Y: 100})
}

// A log follows its end while its panel is disabled.
func TestTheGameScrollsADisabledArea(t *testing.T) {
	tree := newTree()
	state := newInstantState()
	declare := func() {
		tree.Reset()
		// It is its parent's state.
		tree.Add(0, tree.Overlay(declareList(tree, 10, 100)).State(ui.VisualStateFlagDisabled, 0))
	}
	declare()
	tree.ScrollTo(listID, m.Vec2{Y: 30})
	update(state, tree)
	expectPosition(t, tree, listID, m.Vec2{Y: 30}, m.Vec2{Y: 100})

	declare()
	tree.ScrollIntoView(10)
	update(state, tree)
	expectPosition(t, tree, listID, m.Vec2{Y: 100}, m.Vec2{Y: 100})

	state.SetInstantScroll(false)
	declare()
	tree.ScrollIntoView(1)
	trees := update(state, tree)
	state.ApplyInput(trees, ui.Input[windowID]{TimePassed: time.Second}, measurer{}, nil)
	declare()
	update(state, tree)
	expectPosition(t, tree, listID, m.Vec2{}, m.Vec2{Y: 100})
}

func TestAScrollAreaWithNoIDIsReportedAndStaysAtItsStart(t *testing.T) {
	tree := newTree()
	var state interfaceState
	declare := func(isGivenID bool) {
		tree.Reset()
		list := tree.Vertical(declareRows(tree, 10)...).ScrollY().MaxHeight(100)
		if isGivenID {
			list.ID(0)
		}
		tree.Add(0, list)
	}
	declare(false)
	// The zero ID is an ID like any other, and not that of an element with none.
	tree.ScrollTo(0, m.Vec2{Y: 30})
	update(&state, tree)
	expectRect(t, tree, 1, m.Rect{Width: 20, Height: 20})
	if reports := tree.AppendReports(nil); !slices.Equal(reports, []error{ui.ErrScrollAreaWithoutID}) {
		t.Errorf("the reports are %v, want one of an area with no ID", reports)
	}

	declare(true)
	update(&state, tree)
	if reports := tree.AppendReports(nil); len(reports) != 0 {
		t.Errorf("the reports are %v, want none", reports)
	}
	expectRect(t, tree, 1, m.Rect{Y: -30, Width: 20, Height: 20})
}

func TestScrollIntoViewMovesAnAreaJustFarEnough(t *testing.T) {
	cases := []struct {
		name string
		from float32
		id   gameID
		want float32
	}{
		{"shown", 30, 4, 30},
		{"below", 30, 8, 60},
		{"cut at the end", 30, 7, 40},
		{"above", 100, 2, 20},
		{"cut at the start", 30, 2, 20},
		{"the last", 0, 10, 100},
		{"the first", 100, 1, 0},
		{"inside a row", 0, 11, 61},
		{"not declared", 30, 99, 30},
		{"the area itself", 30, listID, 30},
	}
	for number, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			// At two pixels a unit it is the same, in units.
			tree := newTreeAt(float32(1 + number%2))
			state := newInstantState()
			rows := declareRows(tree, 10)
			rows[7].Children(declareBox(tree, 11, 5, 5).Top(16))
			tree.Add(0, tree.Vertical(rows...).ID(listID).ScrollY().Padding(10).MaxHeight(120))
			tree.ScrollTo(listID, m.Vec2{Y: test.from})
			tree.ScrollIntoView(test.id)
			placed := update(state, tree)

			expectPosition(t, tree, listID, m.Vec2{Y: test.want}, m.Vec2{Y: 100})
			// The content is where it would have been with the position from the first.
			expectRect(t, tree, 1, m.Rect{X: 10, Y: 10 - test.want, Width: 20, Height: 20})
			if test.want == 60 {
				expectClip(t, tree, 3, m.Rect{Width: 40, Height: 120})
				expectNoClip(t, tree, 4)
				expectTarget(t, placed, m.Vec2{X: 15, Y: 11}, 4)
			}
		})
	}
}

func TestScrollIntoViewShowsWhatIsLargerThanTheVisibleBoxFromItsStart(t *testing.T) {
	for _, from := range []float32{0, 150, 250, 500} {
		tree := newTree()
		state := newInstantState()
		tree.Add(0, tree.Vertical(declareBox(tree, 1, 20, 200), declareBox(tree, 2, 20, 200), declareBox(tree, 3, 20, 200)).
			ID(listID).ScrollY().Height(100))
		tree.ScrollTo(listID, m.Vec2{Y: from})
		tree.ScrollIntoView(2)
		update(state, tree)

		expectPosition(t, tree, listID, m.Vec2{Y: 200}, m.Vec2{Y: 500})
	}
}

// A page holds a tall strip of columns that scrolls both ways inside it: each is moved, the
// page to show what the strip shows.
func TestScrollIntoViewMovesEveryAreaAround(t *testing.T) {
	declare := func(tree *tree, target element) {
		tree.Add(0, tree.Vertical(
			declareBox(tree, 1, 50, 300),
			tree.Vertical(declareBox(tree, 2, 400, 200), target).
				ID(listID+1).ScrollX().ScrollY().Width(100).Height(80),
			declareBox(tree, 3, 50, 300),
		).ID(listID).ScrollY().Height(100))
	}
	cases := []struct {
		name      string
		target    func(tree *tree) element
		wantInner m.Vec2
		wantOuter float32
	}{
		{"a small one", func(tree *tree) element { return declareBox(tree, 4, 20, 20).Left(0) }, m.Vec2{Y: 140}, 280},
		// The outer area shows as much of it as the inner does.
		{"a tall one", func(tree *tree) element { return declareBox(tree, 4, 20, 500) }, m.Vec2{Y: 200}, 280},
		{"one far to the right", func(tree *tree) element {
			return tree.Horizontal(tree.Spacer().Width(250), declareBox(tree, 4, 20, 20))
		}, m.Vec2{X: 170, Y: 140}, 280},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			state := newInstantState()
			declare(tree, test.target(tree))
			tree.ScrollIntoView(4)
			update(state, tree)

			expectEnds := func() {
				t.Helper()
				position, _, _ := tree.ScrollPosition(listID + 1)
				outerPosition, _, _ := tree.ScrollPosition(listID)
				if position != test.wantInner || outerPosition.Y != test.wantOuter {
					t.Errorf("the inner area is at %v and the outer one at %v, want %v and %v", position, outerPosition.Y, test.wantInner, test.wantOuter)
				}
			}
			expectEnds()

			// Laid out again by the positions kept, it lands the same.
			rect, _ := tree.Rect(4)
			tree.Reset()
			declare(tree, test.target(tree))
			update(state, tree)
			expectRect(t, tree, 4, rect)

			// Both glide there too, asked again on their way or not.
			for _, isAskedAgain := range []bool{false, true} {
				gliding := &interfaceState{}
				for step := range 10 {
					gliding.ApplyInput(nil, ui.Input[windowID]{TimePassed: 20 * time.Millisecond}, measurer{}, nil)
					tree.Reset()
					declare(tree, test.target(tree))
					if step == 0 || isAskedAgain {
						tree.ScrollIntoView(4)
					}
					update(gliding, tree)
				}
				expectEnds()
				expectRect(t, tree, 4, rect)
			}
		})
	}
}

// What ignores layout hung on an area is not moved by it, and what stays on screen inside it
// is put back there once more.
func TestScrollIntoViewMovesOnlyWhatItsAreaMoves(t *testing.T) {
	tree := newTree()
	state := newInstantState()
	rows := declareRows(tree, 10)
	ui.WithFloating(rows[0], declareBox(tree, 20, 30, 30).StayOnScreen())
	ui.WithFloating(rows[9], declareBox(tree, 21, 30, 30).StayOnScreen())
	tree.Add(0, tree.Vertical(rows...).ID(listID).ScrollY().Height(100).
		Children(declareBox(tree, 22, 5, 5).IgnoreLayout().Top(400)))
	tree.ScrollIntoView(22)
	update(state, tree)
	expectPosition(t, tree, listID, m.Vec2{}, m.Vec2{Y: 100})

	tree.ScrollIntoView(10)
	update(state, tree)
	expectRect(t, tree, 20, m.Rect{Width: 30, Height: 30})
	expectRect(t, tree, 21, m.Rect{Y: 80, Width: 30, Height: 30})
	expectRect(t, tree, 22, m.Rect{Y: 400, Width: 5, Height: 5})
}

func TestScrollIntoViewReachesAnElementOfAnotherTree(t *testing.T) {
	listTree := newTree()
	otherTree := newTree()
	state := newInstantState()
	listTree.Add(0, declareList(listTree, 10, 100))
	otherTree.ScrollIntoView(10)
	update(state, otherTree, listTree)

	expectPosition(t, listTree, listID, m.Vec2{Y: 100}, m.Vec2{Y: 100})
}

// The content is drawn on whole pixels, and its position kept as it was given.
func TestADrawnPositionIsAWholePixelAndTheKeptOneMayBeAFraction(t *testing.T) {
	cases := []struct {
		pixelsPerUnit float32
		floating      bool
		wantY         float32
	}{{1, false, -10}, {1, true, -10.25}, {2, false, -10.5}, {1.5, false, -10}}
	for _, test := range cases {
		t.Run(fmt.Sprint(test), func(t *testing.T) {
			tree := newTreeAt(test.pixelsPerUnit)
			tree.SetFloatingPointPosition(test.floating)
			var state interfaceState
			tree.Add(0, declareList(tree, 10, 100))
			tree.ScrollTo(listID, m.Vec2{Y: 10.25})
			update(&state, tree)

			expectRect(t, tree, 1, m.Rect{Y: test.wantY, Width: 20, Height: 20})
			expectPosition(t, tree, listID, m.Vec2{Y: 10.25}, m.Vec2{Y: 100})
		})
	}
}

// A row's baseline is the first line's of all of a label's text, not of what shows of it.
func TestALabelThatScrollsSitsOnItsFirstLinesBaseline(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareGlyphs(tree, 1, 40, 35),
		declareWrapped(tree, listID, makeWords(50)).ScrollY().Width(100).MaxHeight(50),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, listID, m.Rect{X: 10, Y: 20, Width: 100, Height: 50})
}

// Elements that share an ID share its position, each within its own content, and the first
// of them that scrolls answers it.
func TestAreasThatShareAnIDShareItsPosition(t *testing.T) {
	tree := newTree()
	var state interfaceState
	tree.Add(0,
		tree.NewElement().ID(listID),
		declareList(tree, 10, 100),
		tree.Vertical(declareBox(tree, 20, 20, 200)).ID(listID).ScrollY().Height(150).Left(50),
	)
	tree.ScrollTo(listID, m.Vec2{Y: 30})
	update(&state, tree)

	expectRect(t, tree, 1, m.Rect{Y: -30, Width: 20, Height: 20})
	expectRect(t, tree, 20, m.Rect{X: 50, Y: -30, Width: 20, Height: 200})
	expectPosition(t, tree, listID, m.Vec2{Y: 30}, m.Vec2{Y: 100})
}

// A row sits a scrolled list on its first row's baseline, wherever that is scrolled to.
func TestScrollingMovesNothingAroundTheArea(t *testing.T) {
	tree := newTree()
	var state interfaceState
	declare := func() {
		tree.Reset()
		tree.Add(0, tree.Horizontal(
			declareGlyphs(tree, 20, 40, 30),
			tree.Vertical(declareGlyphs(tree, 1, 20, 10), declareGlyphs(tree, 2, 200, 10)).ID(listID).ScrollY().MaxHeight(50),
		).ChildrenAlignmentY(ui.AlignBaseline))
	}
	declare()
	update(&state, tree)
	list, _ := tree.Rect(listID)
	declare()
	tree.ScrollTo(listID, m.Vec2{Y: 60})
	update(&state, tree)

	expectRect(t, tree, listID, list)
}

func TestAScrollAreaIsInspected(t *testing.T) {
	tree := newTree()
	var state interfaceState
	tree.Add(0,
		declareList(tree, 10, 100).Padding(10).Width(50),
		tree.Grid(declareBox(tree, 20, 20, 30), declareBox(tree, 21, 20, 80)).Columns(1).ID(listID+1).ScrollY().Height(50).Left(50),
	)
	tree.ScrollTo(listID, m.Vec2{Y: 30.5})
	tree.ScrollTo(listID+1, m.Vec2{Y: 40})
	update(&state, tree)

	inspected := tree.Inspect(nil)
	list := findInspected(t, inspected, listID)
	want := ui.InspectedScrollArea{Position: m.Vec2{Y: 30.5}, ContentSize: m.Vec2{X: 30, Y: 200}}
	if got, ok := list.ScrollArea.Get(); !ok || got != want {
		t.Errorf("the area is inspected as %+v, want %+v", got, want)
	}
	if want := (m.Rect{X: 10, Y: 10, Width: 30, Height: 80}); list.ContentBox != want {
		t.Errorf("its content box is %+v, want %+v", list.ContentBox, want)
	}
	if row := findInspected(t, inspected, 1); row.ScrollArea.Present() {
		t.Errorf("a row is inspected as a scroll area: %+v", row.ScrollArea)
	}
	if cell, _ := findInspected(t, inspected, 21).Sizes.Cell.Get(); cell != (m.Rect{X: 50, Y: -10, Width: 20, Height: 80}) {
		t.Errorf("a cell of the scrolled grid is inspected at %+v", cell)
	}
}

// What a tree was asked to scroll, and by what, is gone with what it declared.
func TestAResetTreeScrollsNothingItWasAskedToBefore(t *testing.T) {
	tree := newTree()
	state := newInstantState()
	// The zero ID is the one a request let go of would be left with.
	declare := func() {
		tree.Reset()
		tree.Add(0, declareList(tree, 10, 100).Children(declareBox(tree, 50, 20, 20), declareBox(tree, 0, 20, 20)))
	}
	declare()
	tree.ScrollIntoView(50)
	update(state, tree)
	expectPosition(t, tree, listID, m.Vec2{Y: 120}, m.Vec2{Y: 140})

	declare()
	tree.ScrollTo(listID, m.Vec2{Y: 10})
	update(state, tree)
	declare()
	tree.LayOut(screen, measurer{})
	expectPosition(t, tree, listID, m.Vec2{}, m.Vec2{Y: 140})

	declare()
	update(state, tree)
	expectPosition(t, tree, listID, m.Vec2{Y: 10}, m.Vec2{Y: 140})
}

func TestScrollToANumberThatIsInfiniteOrNotANumberPanics(t *testing.T) {
	tree := newTree()
	for _, number := range []float32{float32(math.Inf(1)), float32(math.Inf(-1)), float32(math.NaN())} {
		expectPanic(t, "ScrollTo", func() { tree.ScrollTo(listID, m.Vec2{X: number}) })
		expectPanic(t, "ScrollTo", func() { tree.ScrollTo(listID, m.Vec2{Y: number}) })
	}
}

func TestAScrollAreaLetsGoOfItsIDAtItsStartOnceItIsNotDeclared(t *testing.T) {
	var state ui.Interface[*heldValue, windowID, measurer, drawer, material]
	var positions ui.ScrollPositions[*heldValue]
	tree := ui.NewTree[*heldValue, measurer, drawer, material](0)
	layOut := func() {
		state.ReadScrollPositions(&positions)
		tree.SetScrollPositions(&positions)
		tree.LayOut(screen, measurer{})
		ui.PlacedTrees[*heldValue, windowID, measurer, drawer, material]{{Tree: tree}}.SettleScrollPositions(&positions)
		state.KeepScrollPositions(&positions)
		tree.Reset()
	}
	// It is no part of the test, whose frame would hold the ID.
	declare := func() (kept, dropped weak.Pointer[heldValue]) {
		keptID := &heldValue{}
		droppedID := &heldValue{}
		shownID := &heldValue{}
		for _, id := range []*heldValue{keptID, droppedID} {
			tree.Add(0, tree.Vertical(tree.NewElement().Height(100)).ID(id).ScrollY().Height(10))
			tree.ScrollTo(id, m.Vec2{Y: 10})
		}
		layOut()
		// It glides meanwhile, over two layouts.
		for range 2 {
			tree.Add(0, tree.Vertical(tree.NewElement().Height(100), tree.NewElement().ID(shownID)).ID(droppedID).ScrollY().Height(10))
			tree.ScrollIntoView(shownID)
			layOut()
		}
		state.ApplyInput(nil, ui.Input[windowID]{TimePassed: time.Second}, measurer{}, nil)
		tree.Add(0, tree.Vertical(tree.NewElement().Height(100)).ID(droppedID).ScrollY().Height(10))
		tree.ScrollTo(droppedID, m.Vec2{})
		tree.ScrollIntoView(droppedID)
		layOut()
		return weak.Make(keptID), weak.Make(droppedID)
	}
	kept, dropped := declare()
	layOut()
	layOut()
	runtime.GC()

	if kept.Value() == nil {
		t.Error("the ID of an area scrolled away from its start is let go")
	}
	if dropped.Value() != nil {
		t.Error("the ID of an area at its start is held")
	}
	runtime.KeepAlive(tree)
	runtime.KeepAlive(&state)
	runtime.KeepAlive(&positions)
}
