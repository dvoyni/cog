package ui_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

func TestAColorPanelCoversTheWholeBoxAndGivesNoSize(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0,
			tree.Vertical(tree.NewElement().Width(20).Height(10)).ID(1).Padding(5).
				Visual(ui.Color(ui.ColorParams{Color: green})),
			tree.ColorPanel(ui.ColorParams{Color: red}).ID(2),
		)
	})

	h.Step()

	expectRect(t, h, 1, m.Rect{Width: 30, Height: 20})
	expectRect(t, h, 2, m.Rect{})
	shapes := shapesOf(lastFrame(t, h).Cameras[1])
	if want := (canvas.Shape{Kind: canvas.Fill, Rect: m.Rect{Width: 30, Height: 20}, Tint: green}); len(shapes) == 0 || shapes[0] != want {
		t.Errorf("drew %+v, want %+v", shapes, want)
	}
}

// barParams are a game's own visual's, barsVisual's.
type barParams struct{ left, right m.Color }

// barsVisual is a game's own visual: two bars, recorded on layers, orders and clips
// of their own.
type barsVisual struct{}

func (barsVisual) DefaultSize(ui.Measurer, barParams) m.Vec2 { return m.Vec2{X: 40, Y: 10} }

func (barsVisual) Draw(list canvas.CommandList, element ui.DrawnElement, params barParams) {
	left := element.ContentBox
	left.Width /= 2
	right := left
	right.X += left.Width
	list.DrawShape(canvas.Shape{Rect: left, Tint: params.left, Layer: 100, Order: 100, Clip: left})
	list.DrawShape(canvas.Shape{Rect: right, Tint: params.right, Layer: -100, Order: -100})
}

var _ ui.Visual[barParams] = barsVisual{}

func TestAGamesOwnVisualIsSizedAndDrawnAsUIsAre(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(5, tree.Horizontal(
			tree.Visual(barsVisual{}, barParams{left: red, right: green}).ID(1).Padding(2),
			declarePanel(tree, blue, 10, 10),
		).Width(30).ShrinkX(0))
	})

	h.Step()

	// Its picture is 40 by 10, shrunk into the row's 30 beside the panel.
	rect, _ := h.Rect(1)
	shapes := shapesOf(lastFrame(t, h).Cameras[1])
	half := (rect.Width - 4) / 2
	want := []canvas.Shape{
		{Rect: m.Rect{X: 2, Y: 2, Width: half, Height: 10}, Tint: red, Layer: 5, Clip: m.Rect{X: 2, Y: 2, Width: half, Height: 10}},
		{Rect: m.Rect{X: 2 + half, Y: 2, Width: half, Height: 10}, Tint: green, Layer: 5},
	}
	if len(shapes) != 3 || !slices.Equal(shapes[:2], want) {
		t.Errorf("drew %+v, want %+v on the element's layer in the order recorded, and the panel", shapes, want)
	}
}

func TestWhatSticksOutIsDrawnCutAndWhatIsCutToNothingIsNot(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Overlay(
			declarePanel(tree, red, 10, 10).Left(15),
			tree.Overlay(declarePanel(tree, green, 10, 10)).Left(30),
			declarePanel(tree, blue, 10, 10),
		).Width(20).Height(20).Left(100))
	})

	h.Step()

	shapes := shapesOf(lastFrame(t, h).Cameras[1])
	if len(shapes) != 2 || shapes[0].Tint != red || shapes[1].Tint != blue {
		t.Fatalf("drew %+v, want the red panel and the blue", shapes)
	}
	if want := (m.Rect{X: 100, Width: 20, Height: 20}); shapes[0].Clip != want || shapes[1].Clip != (m.Rect{}) {
		t.Errorf("the panels are cut to %+v and %+v, want %+v and nothing", shapes[0].Clip, shapes[1].Clip, want)
	}
}

func TestLayersAndFloatingElementsComeFromTheLibraryByUIsNames(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		anchor := ui.WithFloating(declarePanel(tree, red, 20, 20), declarePanel(tree, green, 40, 10).Layer(2).AlignX(ui.AlignCenter).Top(20))
		tree.Add(10, tree.Horizontal(tree.Spacer(), anchor).ID(1).Layout(ui.LayoutVertical).ChildrenAlignmentX(ui.AlignEnd).Width(100).Height(40))
	})

	h.Step()

	shapes := shapesOf(lastFrame(t, h).Cameras[1])
	want := []canvas.Shape{
		{Rect: m.Rect{X: 80, Y: 20, Width: 20, Height: 20}, Tint: red, Layer: 10},
		{Rect: m.Rect{X: 70, Y: 40, Width: 40, Height: 10}, Tint: green, Layer: 12},
	}
	if !slices.Equal(shapes, want) {
		t.Errorf("drew %+v, want %+v", shapes, want)
	}
}

func TestATreeStartsWithConfigsElementsAndGrows(t *testing.T) {
	const rowCount = 600
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, &ui.Config{TreeElements: 1})
	h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		list := tree.Vertical()
		for row := range gameID(rowCount) {
			list.Children(tree.NewElement().ID(row).Width(10).Height(1).ShrinkY(0))
		}
		tree.Add(0, list.ShrinkY(0))
	})

	h.Step()

	expectRect(t, h, rowCount-1, m.Rect{Y: rowCount - 1, Width: 10, Height: 1})
}
