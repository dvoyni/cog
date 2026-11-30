package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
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

// gateButtonID is the gate's button's ID.
const gateButtonID gameID = 2

// declareGateScreen declares a screen of everything ui declares: panels in every
// layout, on layers, floating and cut, a game's own visual, panels in states, a button,
// and an element measured before it is added.
func declareGateScreen(tree tree) {
	list := tree.Vertical().ID(1).MaxHeight(100).GapY(2)
	for row := range gameID(40) {
		list.Children(tree.Horizontal(
			declarePanel(tree, red, 8, 8),
			tree.Spacer(),
			tree.Visual(barsVisual{}, barParams{left: green, right: blue}).
				StateParams(ui.VisualStateFlagHovered, barParams{left: blue, right: green}),
			declareStatePanel(tree).State(ui.VisualStateFlagHovered, 0),
		).ID(100 + row).Padding(1).Visual(ui.Color(ui.ColorParams{})))
	}
	header := tree.Overlay(tree.NewElement().Width(20).Height(20))
	header.Width(tree.Measure(header, m.Vec2{X: 100, Y: 100}).X)
	tree.Add(0, tree.Vertical(
		ui.WithFloating(header, declarePanel(tree, blue, 30, 10).Layer(3)),
		list,
		tree.Button(gateButtonID, declareStatePanel(tree).IgnoreHitTest()).Height(20),
		tree.Grid(declarePanel(tree, red, 5, 5), declarePanel(tree, green, 5, 5), element{}).Columns(2),
	).Width(200))
}

func TestASteadyScreenAllocatesNothingOnceWarm(t *testing.T) {
	h := uitest.NewHarness[gameID](t)
	h.RecordNothing()
	h.ExpectReport(ui.ReportKindCameraUneven)
	h.ExpectReport(ui.ReportKindLayerNotTaken)
	var rect m.Rect
	var clickCount, interactionCount int
	var isTaken bool
	h.Spawn(nil, nil, nil,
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
		makeReadingPlugin(func(interactions interactions) {
			rect, _ = interactions.Rect(139)
			for _, interaction := range interactions.All() {
				interactionCount += int(interaction.Kind)
			}
			if interactions.Clicked(gateButtonID) {
				clickCount++
			}
			isTaken = interactions.IsPointerTaken(platform.Window{})
		}),
	)
	window := h.OpenWindow(windowSize)
	h.Step()
	button, _ := h.Rect(gateButtonID)
	update := func() {
		// The button is clicked, and then pressed again and held.
		clickAt(h, window, button.Center().X, button.Center().Y)
		h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
		h.Step()
	}
	for range gateWarmStepCount {
		update()
	}
	clickCount = 0

	allocations := testing.AllocsPerRun(gateMeasuredStepCount, update)

	if clickCount != gateMeasuredStepCount+1 || interactionCount == 0 || !isTaken {
		t.Errorf("%d updates told of %d clicks, the pointer taken: %v", gateMeasuredStepCount+1, clickCount, isTaken)
	}
	if allocations != 0 && !raceEnabled {
		t.Errorf("a warm update and frame of a steady screen allocated %v times, want none", allocations)
	}
	if rect == (m.Rect{}) {
		t.Error("the list's last row was not laid out")
	}
}
