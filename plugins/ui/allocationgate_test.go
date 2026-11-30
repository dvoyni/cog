package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// gateWarmStepCount is how many updates and frames the gate steps before it
// measures, for both sets of elements, canvas's tables and the kernel's to grow.
const gateWarmStepCount = 8

// gateMeasuredStepCount is how many the gate measures, besides AllocsPerRun's own
// warm-up step: its count a step is rounded down, so fewer allocations than this
// over them all, made by the runtime or the test framework meanwhile, count none.
const gateMeasuredStepCount = 10

// declareGateScreen declares a screen of everything ui declares: panels in every
// layout, on layers, floating and cut, pictures of every kind under a material, a game's
// own visual, and an element measured before it is added.
func declareGateScreen(tree tree) {
	list := tree.Vertical().ID(1).MaxHeight(100).GapY(2)
	for row := range gameID(40) {
		list.Children(tree.Horizontal(
			declarePanel(tree, red, 8, 8),
			tree.Spacer(),
			tree.Visual(barsVisual{}, barParams{left: green, right: blue}),
		).ID(100 + row).Padding(1).Visual(ui.Color(ui.ColorParams{})))
	}
	header := tree.Overlay(tree.NewElement().Width(20).Height(20))
	header.Width(tree.Measure(header, m.Vec2{X: 100, Y: 100}).X)
	tree.Add(0, tree.Vertical(
		ui.WithFloating(header, declarePanel(tree, blue, 30, 10).Layer(3)),
		list,
		tree.Horizontal(
			tree.Image(ui.SpriteParams{Image: wideSheet, Frame: 1, Fit: ui.SpriteContain, Rotation: 1}),
			tree.Image(ui.SpriteParams{Image: wideImage, Fit: ui.SpriteCover, FlipX: true}).Width(10).Height(10),
			tree.Image9Sliced(ui.Sprite9SlicedParams{Image: panelImage}),
			tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{Images: frameImages}),
		).Material(canvas.SDFMaterial).TextMaterial(canvas.TextMaterial),
		tree.Grid(declarePanel(tree, red, 5, 5), declarePanel(tree, green, 5, 5), element{}).Columns(2),
	).Width(200))
}

func TestASteadyScreenAllocatesNothingOnceWarm(t *testing.T) {
	h := uitest.NewHarness[gameID](t)
	h.RecordNothing()
	h.ExpectReport(ui.ReportKindCameraUneven)
	h.ExpectReport(ui.ReportKindLayerNotTaken)
	var rect m.Rect
	h.Spawn(nil, nil, nil,
		makePicturePlugin(t),
		makeDeclaringPlugin(
			declareGateScreen,
			func(tree tree) {
				tree.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(7), Zoom: 1.5})
				tree.Add(7, declarePanel(tree, red, 10, 10))
			},
			func(tree tree) {
				// A mistake carried past is no less steady.
				tree.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(8), Rotation: 1})
				tree.Add(9, declarePanel(tree, green, 10, 10))
			},
		),
		makeReadingPlugin(func(interactions interactions) { rect, _ = interactions.Rect(139) }),
	)
	h.OpenWindow(windowSize)
	for range gateWarmStepCount {
		h.Step()
	}

	allocations := testing.AllocsPerRun(gateMeasuredStepCount, h.Step)

	if allocations != 0 && !raceEnabled {
		t.Errorf("a warm update and frame of a steady screen allocated %v times, want none", allocations)
	}
	if rect == (m.Rect{}) {
		t.Error("the list's last row was not laid out")
	}
}
