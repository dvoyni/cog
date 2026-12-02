package ui_test

import (
	"math"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// The IDs of the scroll area these tests declare and of the first row in it.
const (
	scrollListID gameID = 200 + iota
	firstScrollRowID
)

// declareScrollList declares a list on a blue panel of ten red rows, 20 by 20 with the IDs
// from firstScrollRowID up, that shows five of them.
func declareScrollList(tree tree) element {
	list := tree.Vertical().ID(scrollListID).ScrollY().MaxHeight(100).Visual(ui.Color(ui.ColorParams{Color: blue}))
	for row := range gameID(10) {
		list.Children(declarePanel(tree, red, 20, 20).ID(firstScrollRowID + row))
	}
	return list
}

// scrollReading is where the scroll area was as an update read it.
type scrollReading struct {
	position, furthest m.Vec2
	isDeclared         bool
}

// newScrollHarness answers a harness, its window open, with what the last update read of
// where the scroll area is.
func newScrollHarness(t testing.TB) (*uitest.Harness[gameID], *scrollReading) {
	t.Helper()
	reading := &scrollReading{}
	h := newHarness(t, makeReadingPlugin(func(interactions interactions) {
		reading.position, reading.furthest, reading.isDeclared = interactions.ScrollPosition(scrollListID)
	}))
	return h, reading
}

// expectReading fails t unless the update after the last Step reads where the scroll area is
// as want.
func expectReading(t *testing.T, h *uitest.Harness[gameID], reading *scrollReading, want scrollReading) {
	t.Helper()
	h.Step()
	if *reading != want {
		t.Errorf("the game reads the area as %+v, want %+v", *reading, want)
	}
}

func TestScrollToMovesWhatAnAreaHoldsInTheSameUpdateAndLeavesItsPanel(t *testing.T) {
	h, reading := newScrollHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, declareScrollList(tree))
		tree.ScrollTo(scrollListID, m.Vec2{Y: 30})
	})

	h.Step()

	expectRect(t, h, scrollListID, m.Rect{Width: 20, Height: 100})
	expectRect(t, h, firstScrollRowID, m.Rect{Y: -30, Width: 20, Height: 20})
	expectRect(t, h, firstScrollRowID+1, m.Rect{Y: -10, Width: 20, Height: 20})
	shapes := shapesOf(lastFrame(t, h).Cameras[1])
	box := m.Rect{Width: 20, Height: 100}
	// The first row and the last three are cut to nothing, and the second and the seventh
	// to the area.
	want := []canvas.Shape{
		{Kind: canvas.Fill, Rect: box, Tint: blue},
		{Kind: canvas.Fill, Rect: m.Rect{Y: -10, Width: 20, Height: 20}, Tint: red, Clip: box},
		{Kind: canvas.Fill, Rect: m.Rect{Y: 10, Width: 20, Height: 20}, Tint: red},
		{Kind: canvas.Fill, Rect: m.Rect{Y: 30, Width: 20, Height: 20}, Tint: red},
		{Kind: canvas.Fill, Rect: m.Rect{Y: 50, Width: 20, Height: 20}, Tint: red},
		{Kind: canvas.Fill, Rect: m.Rect{Y: 70, Width: 20, Height: 20}, Tint: red},
		{Kind: canvas.Fill, Rect: m.Rect{Y: 90, Width: 20, Height: 20}, Tint: red, Clip: box},
	}
	visible := slices.DeleteFunc(shapes, func(shape canvas.Shape) bool {
		return shape.Rect.Y <= -20 || shape.Rect.Y >= 100
	})
	if !slices.Equal(visible, want) {
		t.Errorf("drew %+v, want %+v", visible, want)
	}
	expectReading(t, h, reading, scrollReading{m.Vec2{Y: 30}, m.Vec2{Y: 100}, true})
}

// A position outlasts the call, and the area itself.
func TestAScrollPositionIsKeptFromUpdateToUpdate(t *testing.T) {
	h, reading := newScrollHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, declareScrollList(tree))
		tree.ScrollTo(scrollListID, m.Vec2{Y: 30.25})
	})
	h.Step()
	h.Declare(nil)
	h.Step()
	expectReading(t, h, reading, scrollReading{})
	h.Declare(func(tree tree) { tree.Add(0, declareScrollList(tree)) })

	h.Step()

	// Drawn on a whole pixel, it is kept as it was given.
	expectRect(t, h, firstScrollRowID, m.Rect{Y: -30, Width: 20, Height: 20})
	expectReading(t, h, reading, scrollReading{m.Vec2{Y: 30.25}, m.Vec2{Y: 100}, true})
}

// A game follows a log's end so: the row is added and shown by one update, by a task of its
// own whose tree is laid out before the list's, in each of the updates of the glide too.
func TestScrollIntoViewShowsWhatAnotherTasksTreeJustAdded(t *testing.T) {
	isAdded := false
	h := newHarness(t, makeDeclaringPlugin(
		func(tree tree) {
			if isAdded {
				tree.ScrollIntoView(50)
			}
		},
		func(tree tree) {
			list := declareScrollList(tree)
			if isAdded {
				list.Children(declarePanel(tree, green, 20, 30).ID(50))
			}
			tree.Add(0, list)
		},
	))
	h.Step()
	isAdded = true

	stepGlide(h)

	expectRect(t, h, 50, m.Rect{Y: 70, Width: 20, Height: 30})
	expectRect(t, h, firstScrollRowID, m.Rect{Y: -130, Width: 20, Height: 20})
}

func TestALabelsTextAndAnImagesPictureAreScrolledAndCutToTheArea(t *testing.T) {
	h := newPictureHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0,
			tree.Label(ui.TextParams{Text: sentence, WordWrapping: true}).ID(1).ScrollY().Width(80).Height(20).Padding(2),
			tree.Image(ui.SpriteParams{Image: wideImage}).ID(2).ScrollX().ScrollY().Width(10).Height(10).Left(100),
			tree.Image(ui.SpriteParams{Image: wideImage}).ID(3).ScrollY().Left(200),
		)
		tree.ScrollTo(1, m.Vec2{Y: 7})
		tree.ScrollTo(2, m.Vec2{X: 4})
	})

	h.Step()

	text := expectTexts(t, h, 1)[0]
	if text.Clip != (m.Rect{Width: 80, Height: 20}) {
		t.Errorf("the label's text is cut to %+v, want to its box", text.Clip)
	}
	area, _ := requireInspected(t, lastInspection(t, h), 1).ScrollArea.Get()
	if text.Transform.TransformPoint(m.Vec2{}).Y != 2-7+area.ContentSize.Y/2 || area.Position.Y != 7 {
		t.Errorf("the label's text is placed by %v in an area %+v", text.Transform, area)
	}
	sprites := drawnSprites(t, h)
	if len(sprites) != 2 {
		t.Fatalf("drew %+v, want two pictures", sprites)
	}
	if picture := sprites[0]; picture.Clip != (m.Rect{X: 100, Width: 10, Height: 10}) || picture.Size != (m.Vec2{X: 20, Y: 10}) ||
		picture.Transform.TransformPoint(m.Vec2{}) != (m.Vec2{X: 106, Y: 5}) {
		t.Errorf("the scrolled picture is drawn as %+v", picture)
	}
	// What fits is not cut.
	if picture := sprites[1]; picture.Clip != (m.Rect{}) {
		t.Errorf("the picture that fits is drawn as %+v", picture)
	}
}

// Scrolled by two rows, the first lies above the area and the last two below it, while the second
// and the eighth only touch its edges.
func TestRowsScrolledOutOfSightRecordNothingAndAreInspectedAsOutOfSight(t *testing.T) {
	h := newHarness(t, makeDeclaringPlugin(func(tree tree) {
		tree.Add(0, declareScrollList(tree))
		tree.ScrollTo(scrollListID, m.Vec2{Y: 40})
	}))

	h.Step()

	written := lastInspection(t, h)
	for row := range gameID(10) {
		element := requireInspected(t, written, firstScrollRowID+row)
		isOutOfSight := row == 0 || row >= 8
		if element.IsOutOfSight != isOutOfSight || (len(findEntries(written, element)) == 0) != isOutOfSight {
			t.Errorf("row %d is out of sight %v with entries %v, want out of sight %v:\n%s", row, element.IsOutOfSight, element.Entries, isOutOfSight, element)
		}
	}
}

func TestAScrollAreaWithNoIDIsReportedOnceForItsTree(t *testing.T) {
	h := newHarness(t, makeDeclaringPlugin(func(tree tree) {
		tree.Add(0, tree.Vertical(declarePanel(tree, red, 20, 200)).ScrollY().Height(100))
	}))
	h.ExpectReport(ui.ReportKindScrollAreaWithoutID)

	h.Step()
	h.Step()

	if reports := h.Reports(); len(reports) != 1 || reports[0].Kind != ui.ReportKindScrollAreaWithoutID {
		t.Errorf("reported %v, want the area with no ID, once", reports)
	}
}

func TestALayoutThatPanicsLeavesTheScrollPositions(t *testing.T) {
	h, reading := newScrollHarness(t)
	h.ExpectError(func(logged error) bool { return strings.Contains(logged.Error(), "past what an int32 holds") })
	h.Declare(func(tree tree) {
		tree.Add(0, declareScrollList(tree))
		tree.ScrollTo(scrollListID, m.Vec2{Y: 30})
	})
	h.Step()
	h.Declare(func(tree tree) {
		tree.Add(0, declareScrollList(tree))
		tree.ScrollTo(scrollListID, m.Vec2{Y: 70})
		tree.Add(math.MaxInt32, declarePanel(tree, green, 10, 10).Layer(1))
	})
	h.Step()
	h.Declare(func(tree tree) { tree.Add(0, declareScrollList(tree)) })
	h.Step()

	expectReading(t, h, reading, scrollReading{m.Vec2{Y: 30}, m.Vec2{Y: 100}, true})
}
