package ui_test

import (
	"fmt"
	"math"
	"slices"
	"strings"
	"sync/atomic"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// declareBarredList declares a list 50 by 100 of rowCount rows, with a scrollbar 10 wide: of ten
// rows half show, so that the thumb is 50 long and a pixel of it is 2 of them.
func declareBarredList(tree *tree, rowCount int) element {
	return declareList(tree, rowCount, 100).Width(50).ScrollbarY(tree.NewElement().Width(10), tree.NewElement())
}

// declareBarredCanvas declares an area 100 by 100, size by size inside, with both scrollbars, 10
// thick.
func declareBarredCanvas(tree *tree, size float32) element {
	return tree.Overlay(declareBox(tree, 1, size, size)).ID(listID).ScrollX().ScrollY().Width(100).Height(100).
		ScrollbarX(tree.NewElement().Height(10), tree.NewElement()).
		ScrollbarY(tree.NewElement().Width(10), tree.NewElement())
}

// findPart answers part of the first scroll area of tree that has it, as it is inspected.
func findPart(t *testing.T, tree *tree, part ui.Part) ui.InspectedElement[gameID, material] {
	t.Helper()
	for _, inspected := range tree.Inspect(nil).Elements {
		if inspected.Part == part {
			return inspected
		}
	}
	t.Fatalf("no element is part %d", part)
	panic("unreachable")
}

// expectPart fails t unless part is shown at want.
func expectPart(t *testing.T, tree *tree, part ui.Part, want m.Rect) {
	t.Helper()
	if found := findPart(t, tree, part); !found.Active || found.Box != want {
		t.Errorf("part %d lies at %v, shown: %v, want it at %v", part, found.Box, found.Active, want)
	}
}

func TestAThumbIsAsMuchOfItsTrackAsShowsOfTheContent(t *testing.T) {
	cases := []struct {
		name string
		// contentHeight is how high the content of the area, 100 by 100, is.
		contentHeight float32
		declare       func(tree *tree, area element)
		track, thumb  m.Rect
	}{
		{"half", 200, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(10), tree.NewElement())
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 90, Width: 10, Height: 50}},
		{"a hair less than all", 101, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(10), tree.NewElement())
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 90, Width: 10, Height: 100}},
		{"never less than the track is thick", 1e6, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(10).Padding(0, 2), tree.NewElement())
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 92, Width: 6, Height: 10}},
		{"never less than its minimum", 1e6, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(10), tree.NewElement().MinHeight(30).MaxHeight(20))
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 90, Width: 10, Height: 30}},
		{"its minimum less than the track is thick", 1e6, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(10), tree.NewElement().MinHeight(4))
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 90, Width: 10, Height: 4}},
		{"its minimum a share of the track", 1e6, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(10).PaddingTop(20), tree.NewElement().MinHeightRel(0.25))
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 90, Y: 20, Width: 10, Height: 20}},
		{"never less than its content lets it be", 1e6, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(10), tree.Visual(nineSliceVisual{}, nineSliceParams{minimum: m.Vec2{Y: 24}}))
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 90, Width: 10, Height: 24}},
		{"no more than its maximum", 200, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(10), tree.NewElement().MaxHeight(7))
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 90, Width: 10, Height: 7}},
		{"no more than the track", 200, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(10), tree.NewElement().MinHeight(500))
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 90, Width: 10, Height: 100}},
		{"within the track's padding, of what shows in the area's", 160, func(tree *tree, area element) {
			area.Padding(10, 30).ScrollbarY(tree.NewElement().Width(10).Padding(10, 3, 10, 1), tree.NewElement())
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 91, Y: 10, Width: 6, Height: 40}},
		{"as thick as it is set", 200, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(10), tree.NewElement().Width(4))
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 90, Width: 4, Height: 50}},
		{"a track as thick as its picture", 200, func(tree *tree, area element) {
			area.ScrollbarY(
				tree.Visual(pictureVisual{}, pictureParams{width: 6, height: 300}).PreserveAspectRatio().Padding(0, 1),
				tree.Visual(pictureVisual{}, pictureParams{width: 60, height: 3}).PreserveAspectRatio(),
			)
		}, m.Rect{X: 92, Width: 8, Height: 100}, m.Rect{X: 93, Width: 6, Height: 50}},
		{"a track a share of the area", 200, func(tree *tree, area element) {
			area.Padding(0, 10).ScrollbarY(tree.NewElement().WidthRel(0.2), tree.NewElement())
		}, m.Rect{X: 80, Width: 20, Height: 100}, m.Rect{X: 80, Width: 20, Height: 50}},
		{"a track within its limits", 200, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(10).MinWidth(20), tree.NewElement())
		}, m.Rect{X: 80, Width: 20, Height: 100}, m.Rect{X: 80, Width: 20, Height: 50}},
		{"a track and a thumb no thicker than their maximums", 200, func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().Width(30).MaxWidth(10), tree.NewElement().MaxWidth(4))
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 90, Width: 4, Height: 50}},
		{"whatever else is set", 200, func(tree *tree, area element) {
			area.ScrollbarY(
				tree.NewElement().Width(10).Height(30).MaxHeight(40).Fill().AlignX(ui.AlignCenter).StretchX(1),
				tree.NewElement().Height(80).Fill().AspectRatio(3).AlignY(ui.AlignEnd).StretchY(1),
			)
		}, m.Rect{X: 90, Width: 10, Height: 100}, m.Rect{X: 90, Width: 10, Height: 50}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			area := tree.Overlay(declareBox(tree, 1, 20, test.contentHeight)).ID(listID).ScrollY().Width(100).Height(100)
			test.declare(tree, area)
			tree.Add(0, area)
			tree.LayOut(screen, measurer{})

			expectPart(t, tree, ui.PartScrollbarYTrack, test.track)
			expectPart(t, tree, ui.PartScrollbarYThumb, test.thumb)
		})
	}
}

// Along X a bar is made as it is along Y, its height found once its width is.
func TestAScrollbarAlongXLiesAtTheBottom(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(declareBox(tree, 1, 200, 20)).ID(listID).ScrollX().Width(100).Height(100).ScrollbarX(
		// Its text wraps into two lines of 20.
		tree.Visual(textVisual{}, textParams{text: "xxxxx xxxxx", wraps: true}).Padding(1),
		tree.NewElement(),
	))
	tree.LayOut(screen, measurer{})

	expectPart(t, tree, ui.PartScrollbarXTrack, m.Rect{Y: 58, Width: 100, Height: 42})
	expectPart(t, tree, ui.PartScrollbarXThumb, m.Rect{X: 1, Y: 59, Width: 49, Height: 40})
}

// A picture keeps no ratio along either axis.
func TestAScrollbarKeepsNoRatio(t *testing.T) {
	tree := newTree()
	declarePicture := func(width, height float32) element {
		return tree.Visual(pictureVisual{}, pictureParams{width: width, height: height}).PreserveAspectRatio()
	}
	tree.Add(0, tree.Overlay(declareBox(tree, 1, 200, 200)).ID(listID).ScrollX().ScrollY().Width(100).Height(100).
		ScrollbarX(declarePicture(20, 5), declarePicture(5, 20)).ScrollbarY(declarePicture(5, 20), declarePicture(20, 5)))
	tree.LayOut(screen, measurer{})

	expectPart(t, tree, ui.PartScrollbarXTrack, m.Rect{Y: 95, Width: 95, Height: 5})
	expectPart(t, tree, ui.PartScrollbarXThumb, m.Rect{Y: 95, Width: 48, Height: 5})
	expectPart(t, tree, ui.PartScrollbarYTrack, m.Rect{X: 95, Width: 5, Height: 95})
	expectPart(t, tree, ui.PartScrollbarYThumb, m.Rect{X: 95, Width: 5, Height: 48})
}

// What is inside a track and a thumb takes its shares of them.
func TestWhatIsInsideAPartIsLaidOutInIt(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareList(tree, 10, 100).Width(50).ScrollbarY(
		tree.Vertical(tree.Spacer(), tree.NewElement().ID(60).WidthRel(0.5).HeightRel(0.1)).Width(10),
		tree.Overlay(tree.NewElement().ID(61).WidthRel(0.5).HeightRel(0.5).AlignX(ui.AlignCenter).AlignY(ui.AlignEnd)).Padding(1),
	))
	tree.ScrollTo(listID, m.Vec2{Y: 100})
	update(&interfaceState{}, tree)

	expectRect(t, tree, 60, m.Rect{X: 40, Y: 90, Width: 5, Height: 10})
	expectRect(t, tree, 61, m.Rect{X: 43, Y: 75, Width: 4, Height: 24})
}

func TestAThumbIsAsFarAlongItsTrackAsTheAreaHasScrolled(t *testing.T) {
	for position, want := range map[float32]float32{0: 0, 40: 20, 100: 50, 500: 50} {
		tree := newTree()
		tree.Add(0, declareBarredList(tree, 10).Left(5).Top(7))
		tree.ScrollTo(listID, m.Vec2{Y: position})
		update(&interfaceState{}, tree)

		expectPart(t, tree, ui.PartScrollbarYTrack, m.Rect{X: 45, Y: 7, Width: 10, Height: 100})
		expectPart(t, tree, ui.PartScrollbarYThumb, m.Rect{X: 45, Y: 7 + want, Width: 10, Height: 50})
	}
}

func TestEachOfTwoScrollbarsStopsShortOfTheOther(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareBarredCanvas(tree, 200))
	tree.LayOut(screen, measurer{})
	expectPart(t, tree, ui.PartScrollbarXTrack, m.Rect{Y: 90, Width: 90, Height: 10})
	expectPart(t, tree, ui.PartScrollbarXThumb, m.Rect{Y: 90, Width: 45, Height: 10})
	expectPart(t, tree, ui.PartScrollbarYTrack, m.Rect{X: 90, Width: 10, Height: 90})
	expectPart(t, tree, ui.PartScrollbarYThumb, m.Rect{X: 90, Width: 10, Height: 45})

	// But not of one that does not show.
	tree.Reset()
	tree.Add(0, declareBarredCanvas(tree, 200).Width(300))
	tree.LayOut(screen, measurer{})
	expectPart(t, tree, ui.PartScrollbarYTrack, m.Rect{X: 290, Width: 10, Height: 100})

	// There may be no room left.
	tree.Reset()
	tree.Add(0, declareBarredCanvas(tree, 200).Width(4))
	tree.LayOut(screen, measurer{})
	expectPart(t, tree, ui.PartScrollbarXTrack, m.Rect{Y: 90, Height: 10})
	expectPart(t, tree, ui.PartScrollbarXThumb, m.Rect{Y: 90, Height: 10})
	expectPart(t, tree, ui.PartScrollbarYTrack, m.Rect{X: -6, Width: 10, Height: 90})
}

func TestAScrollbarShowsOnlyWhileThereIsSomethingToScroll(t *testing.T) {
	cases := map[string]func(tree *tree) element{
		"all shows": func(tree *tree) element { return declareList(tree, 5, 100).Width(50) },
		"no area": func(tree *tree) element {
			return declareBox(tree, listID, 50, 100).Children(declareBox(tree, 1, 20, 200))
		},
		"it scrolls along the other axis alone": func(tree *tree) element {
			return tree.Overlay(declareBox(tree, 1, 200, 200)).ID(listID).ScrollX().Width(50).Height(100)
		},
	}
	for name, declare := range cases {
		t.Run(name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, declare(tree).ScrollbarY(tree.NewElement().Width(10), tree.Overlay(declareBox(tree, 60, 5, 5))))
			trees := placedTrees{placeTree(tree)}

			for _, part := range [...]ui.Part{ui.PartScrollbarYTrack, ui.PartScrollbarYThumb} {
				if found := findPart(t, tree, part); found.Active {
					t.Errorf("part %d shows, at %v", part, found.Box)
				}
			}
			if _, ok := tree.Rect(60); ok {
				t.Error("what is inside a thumb not shown was laid out")
			}
			if target, _ := trees.FindTarget(mainWindow, m.Vec2{X: 45, Y: 5}); target.Part != ui.PartNone {
				t.Errorf("the pointer is over part %d", target.Part)
			}
		})
	}
}

// One that showed is gone once there is nothing to scroll, with no Reset between.
func TestAScrollbarGoesOnceThereIsNothingToScroll(t *testing.T) {
	tree := newTree()
	area := declareBarredList(tree, 10)
	tree.Add(0, area)
	placeTree(tree)
	area.MaxHeight(300)
	trees := placedTrees{placeTree(tree)}

	if findPart(t, tree, ui.PartScrollbarYTrack).Active {
		t.Error("the track still shows")
	}
	if target, _ := trees.FindTarget(mainWindow, m.Vec2{X: 45, Y: 5}); target.Part != ui.PartNone {
		t.Errorf("the pointer is over part %d", target.Part)
	}
}

func TestAScrollbarSizesNothing(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareList(tree, 10, 100).ScrollbarY(tree.NewElement().Width(300), tree.NewElement().Width(400)))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, listID, m.Rect{Width: 20, Height: 100})
	expectRect(t, tree, 1, m.Rect{Width: 20, Height: 20})
	expectPosition(t, tree, listID, m.Vec2{}, m.Vec2{Y: 100})
}

// What is in an area lies under its bars, given to it before them or after, and the area cuts them:
// the track reaches past the area, and what is inside it and the thumb back into it.
func TestAScrollbarIsDrawnOverTheContentAndCutToTheArea(t *testing.T) {
	tree := newTree()
	area := tree.Vertical(declareNamed(tree, "before").Width(50).Height(20)).ID(listID).ScrollY().Height(100).Width(50).ScrollbarY(
		declareNamed(tree, "track").Width(60).Children(declareNamed(tree, "inside the track").Width(15).Height(5)),
		declareNamed(tree, "thumb").Children(declareNamed(tree, "inside the thumb").Width(15).Height(5)),
	)
	area.Children(declareNamed(tree, "after").Width(50).Height(200))
	tree.Add(0, area, declareNamed(tree, "a later root").Width(5).Height(5))
	tree.LayOut(screen, measurer{})

	notes := draw(tree)
	expectPicturesDrawn(t, notes, "before", "after", "track", "inside the track", "thumb", "inside the thumb", "a later root")
	if clip, isCut := notes[2].element.Clip.Get(); !isCut || clip != (m.Rect{Width: 50, Height: 100}) {
		t.Errorf("the track is cut %v to %v", isCut, clip)
	}
}

// The pixels are whole, and the thumb reaches both ends.
func TestAThumbLiesOnWholePixels(t *testing.T) {
	for _, position := range []float32{0, 13.37, 33, 47, 1000} {
		tree := newTreeAt(1.5)
		tree.Add(0, declareList(tree, 7, 100).Width(50).ScrollbarY(tree.NewElement().Width(7), tree.NewElement()))
		tree.ScrollTo(listID, m.Vec2{Y: position})
		update(&interfaceState{}, tree)
		box := findPart(t, tree, ui.PartScrollbarYThumb).Box
		for _, length := range [...]float32{box.X, box.Y, box.Width, box.Height} {
			if pixels := float64(length * 1.5); math.Abs(pixels-math.Round(pixels)) > 0.001 {
				t.Errorf("at %v the thumb lies at %v, %v pixels of it", position, box, pixels)
			}
		}
		if position == 1000 && math.Abs(float64(box.Y+box.Height-100)) > 0.001 {
			t.Errorf("at the end the thumb lies at %v", box)
		}
	}
}

// Nothing lies between two whole pixels, and where positions are floating point nothing is rounded.
func TestAFloatingPointThumbIsNotRounded(t *testing.T) {
	tree := newTree()
	tree.SetFloatingPointPosition(true)
	tree.Add(0, tree.Overlay(declareBox(tree, 1, 20, 300)).ID(listID).ScrollY().Width(50).Height(100).
		ScrollbarY(tree.NewElement().Width(5), tree.NewElement()))
	tree.ScrollTo(listID, m.Vec2{Y: 50})
	update(&interfaceState{}, tree)

	box := findPart(t, tree, ui.PartScrollbarYThumb).Box
	if box.Min().Distance(m.Vec2{X: 45, Y: 50.0 / 3}) > 0.001 || box.Size().Distance(m.Vec2{X: 5, Y: 100.0 / 3}) > 0.001 {
		t.Errorf("the thumb lies at %v", box)
	}
}

// What ScrollIntoView moves at once has its thumb where a layout by its position puts it.
func TestScrollIntoViewMovesTheThumbToo(t *testing.T) {
	tree := newTree()
	list := declareList(tree, 10, 100).Width(50).
		ScrollbarY(tree.NewElement().Width(10), tree.Overlay(declareBox(tree, 60, 4, 4)))
	tree.Add(0, tree.Vertical(list.ShrinkY(0), declareBox(tree, 30, 20, 300)).
		ID(pageID).ScrollY().Height(80).Width(60))
	tree.ScrollIntoView(10)
	update(newInstantState(), tree)

	// The page shows the list's end, 20 down.
	expectPart(t, tree, ui.PartScrollbarYTrack, m.Rect{X: 40, Y: -20, Width: 10, Height: 100})
	expectPart(t, tree, ui.PartScrollbarYThumb, m.Rect{X: 40, Y: 30, Width: 10, Height: 50})
	expectRect(t, tree, 60, m.Rect{X: 40, Y: 30, Width: 4, Height: 4})
}

// What is inside a bar stays put on its area, so showing it scrolls that nowhere.
func TestWhatIsInsideAScrollbarIsShownByWhatIsAroundItsArea(t *testing.T) {
	tree := newTree()
	list := declareList(tree, 10, 100).Width(50).PaddingBottom(20).ScrollbarY(
		tree.Vertical(tree.Spacer(), declareBox(tree, 60, 4, 4)).Width(10), tree.NewElement())
	tree.Add(0, tree.Vertical(list.ShrinkY(0), declareBox(tree, 30, 20, 300)).ID(pageID).ScrollY().Height(80).Width(60))
	tree.ScrollTo(listID, m.Vec2{Y: 30})
	tree.ScrollIntoView(60)
	update(newInstantState(), tree)

	expectPosition(t, tree, listID, m.Vec2{Y: 30}, m.Vec2{Y: 120})
	expectPosition(t, tree, pageID, m.Vec2{Y: 20}, m.Vec2{Y: 320})
}

// The screen starts elsewhere than at zero, at two pixels to a unit.
func TestAThumbIsDraggedInTheUnitsOfItsScreen(t *testing.T) {
	tree := newTreeAt(2)
	player := newPlayer(t)
	var positions scrollPositions
	layOut := func() placedTrees {
		tree.Reset()
		tree.Add(0, declareBarredList(tree, 10))
		player.state.ReadScrollPositions(&positions)
		tree.SetScrollPositions(&positions)
		offScreen := m.Rect{X: 30, Y: 20, Width: 400, Height: 300}
		tree.LayOut(offScreen, measurer{})
		trees := placedTrees{placeLaidOutTree(tree, offScreen, nil)}
		player.state.KeepScrollPositions(&positions)
		return trees
	}
	trees := layOut()
	track := findPart(t, tree, ui.PartScrollbarYTrack).Box
	if want := (m.Rect{X: 70, Y: 20, Width: 10, Height: 100}); track != want {
		t.Fatalf("the track lies at %v, want %v", track, want)
	}
	unitsToPoints, _ := trees[0].PointsToUnits.Inverse()
	// The thumb's middle, 25 into it, comes under the pointer and stays there.
	pressed := unitsToPoints.TransformPoint(m.Vec2{X: 75, Y: 80})
	player.press(ui.ButtonLeft, pressed.X, pressed.Y)
	player.update(trees...)
	trees = layOut()
	expectPosition(t, tree, listID, m.Vec2{Y: 70}, m.Vec2{Y: 100})
	moved := unitsToPoints.TransformPoint(m.Vec2{X: 75, Y: 90})
	player.moveTo(moved.X, moved.Y)
	player.update(trees...)
	layOut()
	expectPosition(t, tree, listID, m.Vec2{Y: 90}, m.Vec2{Y: 100})
}

func TestAThumbIsDraggedInProportionWithNoThreshold(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, 10)) })
	player.press(ui.ButtonLeft, 45, 10)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	for _, move := range []struct{ x, y, want float32 }{
		{45, 11, 2},
		// Across the bar it may be anywhere.
		{300, 31, 42},
		// Past the end it stays there, until the pointer is back where it left the thumb.
		{45, 400, 100}, {45, 70, 100}, {45, 40, 60}, {45, 0, 0},
	} {
		player.moveTo(move.x, move.y)
		player.update(0)
		player.expectAt(map[gameID]m.Vec2{listID: {Y: move.want}})
	}
}

// On a camera that is scaled, turned or mirrored a thumb follows the pointer along its bar.
func TestAThumbIsDraggedOnAnyCamera(t *testing.T) {
	for _, unitsToPoints := range []m.Mat2x3{
		m.Scaling2x3(2, 3), m.Translation2x3(0, 500).Mul(m.Scaling2x3(1, -1)), m.Translation2x3(300, 100).Mul(m.Rotation2x3(1)),
	} {
		player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, 10)) })
		findPoint := func(y float32) m.Vec2 {
			player.trees[0].PointsToUnits, _ = unitsToPoints.Inverse()
			return unitsToPoints.TransformPoint(m.Vec2{X: 45, Y: y})
		}
		point := findPoint(10)
		player.press(ui.ButtonLeft, point.X, point.Y)
		player.update(0)
		point = findPoint(30)
		player.moveTo(point.X, point.Y)
		player.update(0)
		player.expectAt(map[gameID]m.Vec2{listID: {Y: 40}})
	}
}

func TestAThumbAlongXIsDragged(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredCanvas(tree, 1000)) })
	// The thumb is as short as its track is thick, and has 80 to go.
	player.drag(85, 95, m.Vec2{})
	player.expectAt(map[gameID]m.Vec2{listID: {X: 900}})
	player.moveTo(45, 20)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {X: 450}})
	player.release(ui.ButtonLeft, 43, 20)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {X: 427.5}})
	player.moveTo(5, 95)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {X: 427.5}})
}

func TestAPressOnATrackBringsTheThumbsMiddleThereAndDragsIt(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, 10)) })
	player.press(ui.ButtonLeft, 45, 60)
	player.expect(player.update(0), interaction{
		ID: listID, Part: ui.PartScrollbarYTrack, Kind: ui.InteractionDown,
		Position: m.Vec2{X: 45, Y: 60}, Rect: m.Rect{X: 40, Width: 10, Height: 100},
	})
	// The thumb, 50 long, then lies from 35.
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 70}})
	expectPart(t, player.tree, ui.PartScrollbarYThumb, m.Rect{X: 40, Y: 35, Width: 10, Height: 50})

	player.moveTo(45, 50)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 50}})
	player.release(ui.ButtonLeft, 45, 40)
	expectTold(t, player.update(0), interaction{ID: listID, Kind: ui.InteractionUp})
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 30}})

	// Near an end it goes as far as it can, and its middle is still where the pointer holds it.
	player.press(ui.ButtonLeft, 45, 95)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})
	player.moveTo(45, 80)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})
	player.moveTo(45, 70)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 90}})
	// Nor is it past the end for what comes after in the update.
	player.release(ui.ButtonLeft, 45, 500)
	player.swipe(5, 5, m.Vec2{Y: -10})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 90}})
}

// A press and a movement of one update, and a press and its release, are none lost.
func TestAThumbIsDraggedWithinOneUpdate(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, 10)) })
	player.press(ui.ButtonLeft, 45, 10)
	player.moveTo(45, 20)
	player.release(ui.ButtonLeft, 45, 30)
	player.update(0)

	player.expectAt(map[gameID]m.Vec2{listID: {Y: 40}})
}

func TestAPartIsToldOfByItsAreasIDAndItsPart(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, 10).Padding(0, 20, 0, 0)) })
	area := interaction{ID: listID, Button: ui.ButtonNone, Rect: m.Rect{Width: 50, Height: 100}}
	track := interaction{ID: listID, Part: ui.PartScrollbarYTrack, Button: ui.ButtonNone, Rect: m.Rect{X: 40, Width: 10, Height: 100}}
	thumb := interaction{ID: listID, Part: ui.PartScrollbarYThumb, Button: ui.ButtonNone, Rect: m.Rect{X: 40, Width: 10, Height: 50}}
	tell := func(told interaction, kind ui.InteractionKind, y float32) interaction {
		told.Kind = kind
		told.Position = m.Vec2{X: 45, Y: y}
		return told
	}
	told := func() []interaction {
		player.timePassed = 0
		return player.player.updateAll(player.trees...)
	}

	player.moveTo(35, 10)
	told()
	player.moveTo(45, 10)
	player.expect(told(), tell(area, ui.InteractionOut, 10), tell(thumb, ui.InteractionIn, 10), tell(thumb, ui.InteractionHover, 10))
	player.moveTo(45, 60)
	player.expect(told(), tell(thumb, ui.InteractionOut, 60), tell(track, ui.InteractionIn, 60), tell(track, ui.InteractionHover, 60))

	// A click is on the part that was pressed.
	thumb.Button = ui.ButtonRight
	player.click(ui.ButtonRight, 45, 12)
	player.moveTo(500, 500)
	player.expect(told(), tell(thumb, ui.InteractionDown, 12), tell(thumb, ui.InteractionUp, 12), tell(thumb, ui.InteractionClick, 12),
		interaction{ID: listID, Part: ui.PartScrollbarYTrack, Kind: ui.InteractionOut, Button: ui.ButtonNone, Position: m.Vec2{X: 500, Y: 500}, Rect: track.Rect})
	player.press(ui.ButtonRight, 45, 12)
	player.release(ui.ButtonRight, 45, 60)
	player.moveTo(500, 500)
	player.expect(told(), tell(thumb, ui.InteractionDown, 12), tell(thumb, ui.InteractionUp, 60))

	// Nor are clicks on two parts one after the other a double click.
	player.click(ui.ButtonRight, 35, 49)
	player.click(ui.ButtonRight, 45, 49)
	player.click(ui.ButtonRight, 45, 51)
	player.moveTo(500, 500)
	for _, told := range told() {
		if told.Kind == ui.InteractionDoubleClick {
			t.Errorf("told of %+v", told)
		}
	}
}

func TestOtherButtonsDragNoThumb(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, 10)) })
	for _, y := range []float32{10, 80} {
		player.press(ui.ButtonRight, 45, y)
		player.update(0)
		player.moveTo(45, y+10)
		player.update(0)
		player.expectAt(map[gameID]m.Vec2{listID: {}})
	}
}

func TestThePointerIsTakenWhileAThumbIsHeld(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, 10)) })
	player.press(ui.ButtonLeft, 45, 10)
	player.moveTo(500, 10)
	player.update(0)
	player.expectTaken(mainWindow)
	player.release(ui.ButtonLeft, 500, 10)
	player.update(0)
	player.expectTaken()
}

// declareStyledList declares the barred list, its track and its thumb drawn by their states.
func declareStyledList(tree *tree) element {
	return declareList(tree, 10, 100).Width(50).Padding(0, 20, 0, 0).ScrollbarY(declareWithStateParams(tree).Width(10), declareWithStateParams(tree))
}

// findPartStates answers the states part is in once those of input are settled in trees.
func (p *wheelPlayer) findPartStates(part ui.Part) ui.VisualStateFlags {
	p.state.SettleVisualStates(p.trees, nil)
	return findPart(p.t, p.tree, part).VisualStates
}

func TestAPartLooksHoveredAndPressedByThePointerOnItAlone(t *testing.T) {
	const (
		hovered = ui.VisualStateFlagHovered
		pressed = ui.VisualStateFlagPressed
	)
	cases := []struct {
		name               string
		play               func(player *wheelPlayer)
		area, track, thumb ui.VisualStateFlags
	}{
		{"on nothing", func(*wheelPlayer) {}, 0, 0, 0},
		{"on the area", func(player *wheelPlayer) { player.press(ui.ButtonLeft, 35, 10) }, hovered | pressed, 0, 0},
		{"over the thumb", func(player *wheelPlayer) { player.moveTo(45, 10) }, 0, 0, hovered},
		{"on the thumb", func(player *wheelPlayer) { player.press(ui.ButtonLeft, 45, 10) }, 0, 0, hovered | pressed},
		{"on the thumb, dragged off it", func(player *wheelPlayer) {
			player.pressAndMoveOff(ui.ButtonLeft, 45, 10)
		}, 0, 0, pressed},
		// What is inside an element looks as that does.
		{"over the track", func(player *wheelPlayer) { player.moveTo(45, 80) }, 0, hovered, hovered},
		{"on the track", func(player *wheelPlayer) { player.press(ui.ButtonRight, 45, 80) }, 0, hovered | pressed, hovered | pressed},
		// The thumb comes to the pointer.
		{"on the track, scrolling", func(player *wheelPlayer) { player.press(ui.ButtonLeft, 45, 60) }, 0, pressed, hovered | pressed},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareStyledList(tree)) })
			test.play(player)
			player.update(0)
			if got := player.findPartStates(ui.PartScrollbarYTrack); got != test.track {
				t.Errorf("the track is in %b, want %b", got, test.track)
			}
			if got := findPart(t, player.tree, ui.PartScrollbarYThumb).VisualStates; got != test.thumb {
				t.Errorf("the thumb is in %b, want %b", got, test.thumb)
			}
			if got := findInspected(t, player.tree.Inspect(nil), listID).VisualStates; got != test.area {
				t.Errorf("the area is in %b, want %b", got, test.area)
			}
		})
	}
}

func TestAPartTakesItsAreasOtherStates(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		list := declareStyledList(tree).Focusable().State(stateFlagSelected, 0)
		tree.Add(0, tree.Overlay(list).State(ui.VisualStateFlagHovered|ui.VisualStateFlagPressed|ui.VisualStateFlagActive, 0))
	})
	player.state.SetAlwaysShowFocus(true)
	player.settleFocus(player.requestFocus(listID), player.trees...)
	player.update(0)

	want := ui.VisualStateFlagActive | ui.VisualStateFlagFocused | stateFlagSelected
	for _, part := range [...]ui.Part{ui.PartScrollbarYTrack, ui.PartScrollbarYThumb} {
		if got := player.findPartStates(part); got != want {
			t.Errorf("part %d is in %b, want %b", part, got, want)
		}
	}
}

// What shows a part draws by its states.
func TestAPartIsDrawnByItsStates(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, declareList(tree, 10, 100).Width(50).ScrollbarY(tree.NewElement().Width(10),
			declareNamed(tree, "thumb").StateParams(ui.VisualStateFlagPressed, pictureParams{name: "pressed thumb"})))
	})
	player.press(ui.ButtonLeft, 45, 10)
	player.update(0)
	player.state.SettleVisualStates(player.trees, nil)

	notes := draw(player.tree)
	if name := notes[len(notes)-1].params.(pictureParams).name; name != "pressed thumb" {
		t.Errorf("the thumb is drawn as %q", name)
	}
}

func TestADisabledAreasScrollbarTakesThePointerAndDoesNothing(t *testing.T) {
	isTrackAlone := false
	declare := func(tree *tree) {
		list := declareList(tree, 10, 100).Width(50)
		track := tree.NewElement().Width(10)
		if isTrackAlone {
			track.State(ui.VisualStateFlagDisabled, 0)
		} else {
			list.State(ui.VisualStateFlagDisabled, 0)
		}
		tree.Add(0, list.ScrollbarY(track, tree.NewElement()))
	}
	for _, isTrackAlone = range []bool{false, true} {
		player := newWheelPlayer(t, declare)
		player.press(ui.ButtonLeft, 45, 80)
		expectTold(t, player.update(0))
		player.drag(45, 10, m.Vec2{Y: 20})
		player.expectAt(map[gameID]m.Vec2{listID: {}})
		player.expectTaken(mainWindow)
		if got := player.findPartStates(ui.PartScrollbarYThumb); got != ui.VisualStateFlagDisabled {
			t.Errorf("the thumb is in %b", got)
		}
	}
}

// Each way a hold is lost ends the drag of a thumb, with a Cancel.
func TestADragOfAThumbIsLostAsAHoldIs(t *testing.T) {
	isDisabled := false
	isBarDisabled := false
	cases := map[string]func(player *wheelPlayer){
		"its release made up": func(player *wheelPlayer) { player.loseButton(ui.ButtonLeft) },
		"the pointer locked":  func(player *wheelPlayer) { player.lockedWindows = []windowID{mainWindow} },
		"the window closed":   func(player *wheelPlayer) { player.closeWindow() },
		"the area disabled":   func(*wheelPlayer) { isDisabled = true },
		"the bar disabled":    func(*wheelPlayer) { isBarDisabled = true },
		"pressed again": func(player *wheelPlayer) {
			player.press(ui.ButtonLeft, 500, 500)
		},
	}
	for name, lose := range cases {
		t.Run(name, func(t *testing.T) {
			isDisabled = false
			isBarDisabled = false
			player := newWheelPlayer(t, func(tree *tree) {
				list := declareList(tree, 10, 100).Width(50)
				track := tree.NewElement().Width(10)
				if isDisabled {
					list.State(ui.VisualStateFlagDisabled, 0)
				}
				if isBarDisabled {
					track.State(ui.VisualStateFlagDisabled, 0)
				}
				// What shares its ID and has no bar does not keep the hold.
				tree.Add(0, list.ScrollbarY(track, tree.NewElement()), declareBox(tree, listID, 5, 5).Left(400))
			})
			player.drag(45, 10, m.Vec2{Y: 10})
			player.expectAt(map[gameID]m.Vec2{listID: {Y: 20}})

			lose(player)
			told := player.update(0)
			// A disabled one is found by the update after it is laid out so.
			player.moveTo(45, 20)
			told = append(told, player.update(0)...)
			expectTold(t, told, interaction{ID: listID, Kind: ui.InteractionCancel})
			if told[0].Part != ui.PartScrollbarYThumb {
				t.Errorf("told of %+v", told[0])
			}
			player.lockedWindows = nil
			player.enter()
			player.moveTo(45, 50)
			player.update(0)
			player.release(ui.ButtonLeft, 45, 60)
			player.update(0)
			player.expectAt(map[gameID]m.Vec2{listID: {Y: 20}})
		})
	}
}

// A thumb that is gone while held moves nothing, and is held still once it is back.
func TestAThumbHeldOutlivesItsArea(t *testing.T) {
	rowCount := 10
	player := newWheelPlayer(t, func(tree *tree) {
		if rowCount > 0 {
			tree.Add(0, declareBarredList(tree, rowCount))
		}
	})
	player.drag(45, 10, m.Vec2{Y: 10})
	for _, rowCount = range []int{0, 2} {
		player.update(0)
		player.moveTo(45, 40)
		expectTold(t, player.update(0))
		player.state.SettleVisualStates(player.trees, nil)
	}
	rowCount = 10
	player.update(0)
	player.moveTo(45, 25)
	expectTold(t, player.update(0))
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 30}})
	player.release(ui.ButtonLeft, 45, 25)
	expectTold(t, player.update(0),
		interaction{ID: listID, Kind: ui.InteractionUp}, interaction{ID: listID, Kind: ui.InteractionClick})
}

// One whose bar no longer shows is told of as it last lay.
func TestAThumbHeldIsToldOfAsItLastShowed(t *testing.T) {
	rowCount := 10
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, rowCount)) })
	player.drag(45, 10, m.Vec2{Y: 10})
	rowCount = 2
	player.update(0)
	player.loseButton(ui.ButtonLeft)

	player.expect(player.update(0), interaction{
		ID: listID, Part: ui.PartScrollbarYThumb, Kind: ui.InteractionCancel,
		Position: m.Vec2{X: 45, Y: 20}, Rect: m.Rect{X: 40, Y: 10, Width: 10, Height: 50},
	})
}

// What moves or grows the content under a thumb held still is not undone.
func TestAThumbHeldStillMovesNothing(t *testing.T) {
	rowCount := 10
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, rowCount)) })
	player.drag(45, 10, m.Vec2{Y: 10})
	rowCount = 20
	player.update(0)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 20}})
	player.swipe(5, 5, m.Vec2{Y: 7})
	player.update(0)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 27}})
}

func TestAScrollbarStopsAGlideAndACoast(t *testing.T) {
	for _, y := range []float32{30, 80} {
		t.Run(fmt.Sprint(y), func(t *testing.T) {
			player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, 10).DragScroll()) })
			player.wheel(5, 5, m.Vec2{Y: 0.5})
			player.update(0)
			player.update(50 * time.Millisecond)
			glidden, _, _ := player.tree.ScrollPosition(listID)
			if glidden.Y <= 0 || glidden.Y >= 30 {
				t.Fatalf("it has glidden to %v", glidden)
			}
			want := glidden
			if y == 80 {
				want = m.Vec2{Y: 100}
			}
			player.press(ui.ButtonLeft, 45, y)
			player.update(0)
			player.expectAt(map[gameID]m.Vec2{listID: want})
			player.update(time.Second)
			player.expectAt(map[gameID]m.Vec2{listID: want})

			// Nor does a notch glide while it is held, unlike one along the other axis.
			player.wheel(5, 5, m.Vec2{Y: -0.5})
			player.update(0)
			player.update(time.Second)
			player.expectAt(map[gameID]m.Vec2{listID: want})
			player.release(ui.ButtonLeft, 45, y)
			player.update(time.Second)
			player.expectAt(map[gameID]m.Vec2{listID: want})
		})
	}
}

// A press and a release of one update do too.
func TestAClickOnAThumbStopsAGlide(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, 10)) })
	player.wheel(5, 5, m.Vec2{Y: 0.5})
	player.update(0)
	player.update(50 * time.Millisecond)
	glidden, _, _ := player.tree.ScrollPosition(listID)
	player.clickAt(45, 30)
	player.update(time.Second)

	player.expectAt(map[gameID]m.Vec2{listID: glidden})
}

func TestAThumbHeldStopsTheGlidesOfItsAxisAlone(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, declareBarredCanvas(tree, 1000),
			tree.Vertical(declareBox(tree, 2, 20, 500)).ID(pageID).ScrollY().Height(100).Left(200))
	})
	player.press(ui.ButtonLeft, 95, 5)
	player.update(0)
	player.wheel(5, 5, m.Vec2{X: 1, Y: 1})
	player.wheel(205, 5, m.Vec2{Y: 1})
	player.update(0)
	player.update(time.Second)

	player.expectAt(map[gameID]m.Vec2{listID: {X: 60}, pageID: {Y: 60}})
}

// A press on a bar ends a coast, its area's or that of one around it, and holds the thumb all the
// same.
func TestAPressOnAScrollbarEndsACoastAndHolds(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, tree.Vertical(
			declareBarredList(tree, 100).ShrinkY(0).DragScroll(), declareBox(tree, 200, 20, 5000),
		).ID(pageID).ScrollY().DragScroll().Height(300).Width(100))
	})
	player.flick(5, 90, m.Vec2{Y: -10})
	player.update(100 * time.Millisecond)
	coasted, _, _ := player.tree.ScrollPosition(listID)
	if coasted.Y <= 10 {
		t.Fatalf("the list has coasted to %v", coasted)
	}
	player.press(ui.ButtonLeft, 45, 10)
	expectTold(t, player.update(0), interaction{ID: listID, Kind: ui.InteractionDown})
	player.update(time.Second)
	player.expectAt(map[gameID]m.Vec2{listID: coasted})
	player.release(ui.ButtonLeft, 500, 500)
	player.update(0)

	player.flick(5, 290, m.Vec2{Y: -10})
	player.update(time.Millisecond)
	page, _, _ := player.tree.ScrollPosition(pageID)
	if page.Y <= 10 || page.Y > 40 {
		t.Fatalf("the page has coasted to %v", page)
	}
	player.press(ui.ButtonLeft, 45, 50)
	expectTold(t, player.update(0), interaction{ID: listID, Kind: ui.InteractionDown})
	player.update(time.Second)
	player.expectAt(map[gameID]m.Vec2{pageID: page})
}

// The button held on a bar drags no content, its area's or that of one around it.
func TestAPressOnAScrollbarDragsNoContent(t *testing.T) {
	isDisabled := false
	player := newWheelPlayer(t, func(tree *tree) {
		list := declareBarredList(tree, 10).ShrinkY(0).DragScroll()
		if isDisabled {
			list.State(ui.VisualStateFlagDisabled, 0)
		}
		tree.Add(0, tree.Vertical(list, declareBox(tree, 200, 20, 5000)).ID(pageID).ScrollY().DragScroll().Height(300).Width(100))
	})
	player.drag(45, 40, m.Vec2{Y: -20})
	player.expectAt(map[gameID]m.Vec2{listID: {}, pageID: {}})
	player.moveTo(45, 50)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 20}, pageID: {}})
	player.release(ui.ButtonLeft, 45, 50)
	player.update(time.Second)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 20}, pageID: {}})

	// On one that is disabled it drags what any disabled element does.
	isDisabled = true
	player.update(0)
	player.drag(45, 40, m.Vec2{Y: -20})
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 20}, pageID: {Y: 20}})
}

func TestTheWheelOverAScrollbarScrollsItsArea(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, 10)) })
	player.swipe(45, 80, m.Vec2{Y: 15})
	player.update(0)

	player.expectAt(map[gameID]m.Vec2{listID: {Y: 15}})
}

// A thumb as long as its track has nowhere to go, so it moves nothing.
func TestAThumbAsLongAsItsTrackMovesNothing(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, declareList(tree, 10, 100).Width(50).ScrollbarY(tree.NewElement().Width(10), tree.NewElement().MinHeight(100)))
	})
	player.swipe(5, 5, m.Vec2{Y: 30})
	player.update(0)
	player.drag(45, 40, m.Vec2{Y: 20})

	player.expectAt(map[gameID]m.Vec2{listID: {Y: 30}})
}

// The thumb pressed stays under the pointer where it was drawn elsewhere than it is kept.
func TestAThumbGrabbedDoesNotJump(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, tree.Overlay(declareBox(tree, 1, 20, 100000)).ID(listID).ScrollY().Width(50).Height(100).
			ScrollbarY(tree.NewElement().Width(10), tree.NewElement()))
	})
	player.swipe(5, 5, m.Vec2{Y: 400})
	player.update(0)
	// 90 to go for 99900: 400 is less than half a pixel.
	player.press(ui.ButtonLeft, 45, 5)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 400}})
	player.moveTo(45, 6)
	player.update(0)
	if got, _, _ := player.tree.ScrollPosition(listID); math.Abs(float64(got.Y-1510)) > 0.1 {
		t.Errorf("a pixel of the thumb scrolled to %v", got)
	}
}

// What scrolls the area before the press in one update moves the thumb under it.
func TestAThumbScrolledInTheUpdateOfItsPressIsGrabbedWhereItComesToLie(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareBarredList(tree, 10)) })
	player.swipe(5, 5, m.Vec2{Y: 500})
	player.press(ui.ButtonLeft, 45, 10)
	player.update(0)
	player.moveTo(45, 9)
	player.update(0)

	player.expectAt(map[gameID]m.Vec2{listID: {Y: 98}})
}

func TestTheScrollbarsOfOneIDAreOneTarget(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0,
			declareList(tree, 10, 100).Width(50),
			declareBarredList(tree, 10).Left(100),
			declareBarredList(tree, 20).Left(200),
		)
	})
	// The first bar says how far.
	player.drag(245, 10, m.Vec2{Y: 10})
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 20}})
	player.state.SettleVisualStates(player.trees, nil)
	pressedCount := 0
	for _, inspected := range player.tree.Inspect(nil).Elements {
		if inspected.Part == ui.PartScrollbarYThumb && inspected.VisualStates&ui.VisualStateFlagPressed != 0 {
			pressedCount++
		}
	}
	if pressedCount != 2 {
		t.Errorf("%d thumbs look pressed, want both", pressedCount)
	}
}

// An area with no ID stays at its start: its bar shows, and is its parent's to the pointer.
func TestAnAreaWithNoIDHasAScrollbarThatScrollsNothing(t *testing.T) {
	tree := newTree()
	area := tree.Vertical(declareRows(tree, 10)...).ScrollY().Height(100).Width(50).ScrollbarY(tree.NewElement().Width(10), tree.NewElement())
	tree.Add(0, tree.Overlay(area).ID(50))
	trees := placedTrees{placeTree(tree)}

	expectPart(t, tree, ui.PartScrollbarYThumb, m.Rect{X: 40, Width: 10, Height: 50})
	if target, _ := trees.FindTarget(mainWindow, m.Vec2{X: 45, Y: 5}); target.ID != m.Some[gameID](50) || target.Part != ui.PartNone {
		t.Errorf("the target is %+v", target)
	}
}

func TestATrackThatIgnoresHitTestsLetsThePointerThroughToTheContent(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareList(tree, 10, 100).ScrollbarY(tree.NewElement().Width(10).IgnoreHitTest(), tree.NewElement()).IgnoreHitTest())
	trees := placedTrees{placeTree(tree)}

	for _, test := range []struct {
		y    float32
		id   gameID
		part ui.Part
	}{{5, listID, ui.PartScrollbarYThumb}, {75, 4, ui.PartNone}} {
		target, _ := trees.FindTarget(mainWindow, m.Vec2{X: 15, Y: test.y})
		if target.ID != m.Some(test.id) || target.Part != test.part {
			t.Errorf("at %v the target is %+v, want part %d of %d", test.y, target, test.part, test.id)
		}
	}
}

func TestAnElementWithAnIDInsideAThumbIsItsOwnTarget(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareList(tree, 10, 100).ScrollbarY(tree.NewElement().Width(10),
		tree.Overlay(tree.NewElement().Width(5).Height(5), declareBox(tree, 60, 10, 10).Top(20))))
	trees := placedTrees{placeTree(tree)}

	if target, _ := trees.FindTarget(mainWindow, m.Vec2{X: 12, Y: 2}); target.ID != m.Some(listID) || target.Part != ui.PartScrollbarYThumb {
		t.Errorf("over what has no ID the target is %+v", target)
	}
	if target, _ := trees.FindTarget(mainWindow, m.Vec2{X: 12, Y: 25}); target.ID != m.Some[gameID](60) || target.Part != ui.PartNone {
		t.Errorf("over what has an ID the target is %+v", target)
	}
}

func TestTheCursorOverAPartIsItsOwnAndStaysWhileItIsHeld(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, declareList(tree, 10, 100).Width(50).Cursor(ui.CursorShapeText).
			ScrollbarY(tree.NewElement().Width(10).Cursor(ui.CursorShapeMove), tree.NewElement()))
	})
	player.moveTo(5, 10)
	player.update(0)
	player.expectCursorShape(m.Some(ui.CursorShapeText), player.trees...)
	player.pressAndMoveOff(ui.ButtonLeft, 45, 10)
	player.update(0)
	player.expectCursorShape(m.Some(ui.CursorShapeMove), player.trees...)
}

func TestAClickOnAScrollbarMovesNoFocus(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, declareBarredList(tree, 10).Focusable(), declareFocusable(tree, 70, 200, 0, 20, 20))
	})
	player.settleFocus(player.requestFocus(70), player.trees...)
	player.clickAt(45, 10)
	player.expectFocused(70)
	player.clickAt(45, 99)
	player.expectFocused(70)
}

// Editing a text field neither starts nor ends by a press on its scrollbar.
func TestAPressOnAFieldsScrollbarLeavesItsEditingAlone(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, declareField(tree, listID, "text").Width(100).Height(40).ScrollY().Children(declareBox(tree, 0, 10, 100).IgnoreHitTest()).
			ScrollbarY(tree.NewElement().Width(10), tree.NewElement()))
	})
	player.clickAt(95, 5)
	player.expectEditing(0)
	player.clickAt(50, 5)
	player.expectEditing(listID)
	player.clickAt(95, 5)
	player.expectEditing(listID)
}

func TestAScrollbarThatCannotBePanics(t *testing.T) {
	cases := []struct {
		name, want string
		declare    func(tree *tree, area element)
	}{
		{"a track with an ID", "ScrollbarY was given a track or a thumb with an ID", func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement().ID(1), tree.NewElement())
		}},
		{"a thumb with an ID", "ScrollbarX was given a track or a thumb with an ID", func(tree *tree, area element) {
			area.ScrollbarX(tree.NewElement(), tree.Button(1))
		}},
		{"an ID given after", "ID was called on a scrollbar's track or thumb", func(tree *tree, area element) {
			thumb := tree.NewElement()
			area.ScrollbarX(tree.NewElement(), thumb)
			thumb.ID(1)
		}},
		{"a second one", "ScrollbarY was called twice", func(tree *tree, area element) {
			area.ScrollbarY(tree.NewElement(), tree.NewElement()).ScrollbarY(tree.NewElement(), tree.NewElement())
		}},
		{"a child", "second parent", func(tree *tree, area element) {
			track := tree.NewElement()
			tree.Vertical(track)
			area.ScrollbarY(track, tree.NewElement())
		}},
		{"one element for both", "second parent", func(tree *tree, area element) {
			track := tree.NewElement()
			area.ScrollbarY(track, track)
		}},
		{"given away after", "second parent", func(tree *tree, area element) {
			thumb := tree.NewElement()
			area.ScrollbarY(tree.NewElement(), thumb)
			tree.Add(0, thumb)
		}},
		{"the area itself", "inside itself", func(tree *tree, area element) { area.ScrollbarY(area, tree.NewElement()) }},
		{"the area in its own thumb", "inside itself", func(tree *tree, area element) {
			thumb := tree.NewElement()
			area.ScrollbarY(tree.NewElement(), thumb)
			thumb.Children(area)
		}},
		{"of another tree", "another tree", func(_ *tree, area element) {
			other := newTree()
			area.ScrollbarY(other.NewElement(), other.NewElement())
		}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			expectPanic(t, test.want, func() { test.declare(tree, tree.NewElement().ScrollY()) })
		})
	}
}

// The bars, the children and the setters that have an element scroll are given in any order, and both bars, of
// several areas, are each area's own.
func TestScrollbarsAreGivenInAnyOrder(t *testing.T) {
	tree := newTree()
	declareArea := func(thickness, left float32) element {
		return tree.Overlay().ScrollbarY(tree.NewElement().Width(thickness), tree.NewElement()).ScrollY().
			Children(declareBox(tree, 1, 20, 200)).Width(50).Height(100).Left(left)
	}
	tree.Add(0, declareArea(5, 0).ID(1), declareArea(8, 100).ID(2))
	tree.LayOut(screen, measurer{})

	var boxes []m.Rect
	for _, inspected := range tree.Inspect(nil).Elements {
		if inspected.Part == ui.PartScrollbarYTrack {
			boxes = append(boxes, inspected.Box)
		}
	}
	if want := []m.Rect{{X: 45, Width: 5, Height: 100}, {X: 142, Width: 8, Height: 100}}; !slices.Equal(boxes, want) {
		t.Errorf("the tracks lie at %v, want %v", boxes, want)
	}
}

func TestAScrollbarIsInspected(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareBarredList(tree, 10).ScrollbarX(tree.NewElement(), tree.NewElement()))
	tree.LayOut(screen, measurer{})
	inspected := tree.Inspect(nil)

	list := findInspected(t, inspected, listID)
	if !list.Declaration.ScrollbarX || !list.Declaration.ScrollbarY {
		t.Errorf("the area is declared as %+v", list.Declaration)
	}
	other := newTree()
	other.Add(0, declareBarredList(other, 10))
	if declaration := findInspected(t, other.Inspect(nil), listID).Declaration; declaration.ScrollbarX || !declaration.ScrollbarY {
		t.Errorf("the area with one bar is declared as %+v", declaration)
	}
	text := inspected.String()
	for _, want := range []string{
		"ScrollbarX() ScrollbarY()",
		"\n  overlay part scrollbar x track, not laid out\n",
		"\n    overlay part scrollbar x thumb, not laid out\n",
		"\n  overlay part scrollbar y track at (40, 0) 10×100, layer 0, drawn 11\n",
		"\n    overlay part scrollbar y thumb at (40, 0) 10×50, layer 0, drawn 12\n",
	} {
		if !strings.Contains(text, want) {
			t.Errorf("the inspection is\n%s\nwant %q in it", text, want)
		}
	}
}

// A shown bar of a random tree lies along its area's edge, its thumb inside its track where the
// area is long enough, as far along it as the area has scrolled.
func TestTheScrollbarsOfARandomTreeLieInTheirAreas(t *testing.T) {
	var shownCount atomic.Int32
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, _ []landing) {
		inspected := random.tree.Inspect(nil)
		for _, thumb := range inspected.Elements {
			isX := thumb.Part == ui.PartScrollbarXThumb
			if !isX && thumb.Part != ui.PartScrollbarYThumb || !thumb.Active {
				continue
			}
			shownCount.Add(1)
			track := inspected.Elements[thumb.ParentIndex]
			area := inspected.Elements[track.ParentIndex]
			axis := alongY
			if isX {
				axis = alongX
			}
			areaBox := random.scaleToPixels(area.Box, axis)
			trackBox := random.scaleToPixels(track.Box, axis)
			trackContent := random.scaleToPixels(track.ContentBox, axis)
			thumbBox := random.scaleToPixels(thumb.Box, axis)
			tolerance := 2 * findTolerance(max(math.Abs(areaBox.start), math.Abs(areaBox.end)))
			if math.Abs(trackBox.start-areaBox.start) > tolerance || trackBox.end > areaBox.end+tolerance {
				t.Errorf("the track of %v lies at %v along axis %d, its area at %v", area.ID, trackBox, axis, areaBox)
			}
			if thumbBox.start < trackContent.start-tolerance || thumbBox.end > max(trackContent.end, trackContent.start)+tolerance {
				t.Errorf("the thumb of %v lies at %v along axis %d, its track at %v", area.ID, thumbBox, axis, trackContent)
			}
			across := alongY - axis
			trackAcross := random.scaleToPixels(track.Box, across)
			areaAcross := random.scaleToPixels(area.Box, across)
			if tolerance := 2 * findTolerance(max(math.Abs(areaAcross.start), math.Abs(areaAcross.end), trackAcross.length())); math.Abs(trackAcross.end-areaAcross.end) > tolerance {
				t.Errorf("the track of %v lies at %v across axis %d, its area at %v", area.ID, trackAcross, axis, areaAcross)
			}
			id, _ := area.ID.Get()
			moved, furthest := random.findExactScroll(int(id), axis)
			want := trackContent.start + (trackContent.length()-thumbBox.length())*moved/furthest
			if !random.floatingPoint {
				// It is drawn on the nearest pixel.
				tolerance += 0.5
			}
			if math.Abs(thumbBox.start-want) > tolerance {
				t.Errorf("the thumb of %v starts at %v along axis %d, want %v", area.ID, thumbBox.start, axis, want)
			}
		}
	})
	if count := shownCount.Load(); count < 10 {
		t.Errorf("%d scrollbars were compared", count)
	}
}
