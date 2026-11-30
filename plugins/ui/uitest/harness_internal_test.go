package uitest

import (
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// itemID is the test screens' type of element IDs, which may hold pointers.
type itemID struct{ name string }

func TestDeclaresFunctionRunsOnEveryUpdateUntilReplaced(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	if rect, found := h.Rect(itemID{"first"}); found {
		t.Errorf("before the first step the element lies at %+v", rect)
	}
	declareCount := 0
	h.Declare(func(tree ui.Tree[itemID]) {
		declareCount++
		tree.Add(0, tree.ColorPanel(ui.ColorParams{}).ID(itemID{"first"}).Width(float32(10*declareCount)).Height(5))
	})

	h.Step()
	h.Step()

	if rect, found := h.Rect(itemID{"first"}); !found || rect != (m.Rect{Width: 20, Height: 5}) {
		t.Errorf("after two updates the element lies at %+v, found %v, want the second's", rect, found)
	}
	if frames := h.Frames(); len(frames) != 2 || declareCount != 2 {
		t.Errorf("two steps drew %d frames over %d updates, want one each", len(frames), declareCount)
	}

	h.Declare(func(tree ui.Tree[itemID]) { tree.Add(0, tree.NewElement().ID(itemID{"second"})) })
	h.Step()

	_, firstFound := h.Rect(itemID{"first"})
	_, secondFound := h.Rect(itemID{"second"})
	if firstFound || !secondFound {
		t.Errorf("after the function was replaced, the first element was found: %v, the second: %v", firstFound, secondFound)
	}
}

// What the fake devices are given before a Step is input's by its update.
func TestInputIsProcessedInAnUpdateBeforeUIsHandlerOfIt(t *testing.T) {
	var heldWhileReacting, connectedWhileReacting bool
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil, reactingPlugin{react: func(state *input.State) {
		heldWhileReacting = state.IsHeld(input.KeyMouseLeft)
		for range state.Gamepads() {
			connectedWhileReacting = true
		}
	}})
	window := h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.keyboardMouse.MovePointer(window, platform.Point{X: 10, Y: 10})
	h.keyboardMouse.PressKey(window, input.KeyMouseLeft)
	h.gamepads.Connect(input.GamepadTypeXbox, "gamepad")

	h.Step()

	if !heldWhileReacting || !connectedWhileReacting {
		t.Errorf("as the game reacted, the button was held: %v, and a gamepad connected: %v, want both", heldWhileReacting, connectedWhileReacting)
	}
}

func TestAReportExpectedFailsNothingAndIsKept(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.ExpectReport(ui.ReportKindLayerNotTaken)
	h.Declare(func(tree ui.Tree[itemID]) {
		tree.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(1)})
		tree.Add(0, tree.ColorPanel(ui.ColorParams{}))
	})

	h.Step()

	if reports := h.Reports(); len(reports) != 1 || reports[0].Kind != ui.ReportKindLayerNotTaken {
		t.Errorf("the harness kept %v, want the one report", reports)
	}
}

func TestUIIsSpawnedWithTheConfigGiven(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, &ui.Config{FloatingPointPosition: true})
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.Declare(func(tree ui.Tree[itemID]) { tree.Add(0, tree.NewElement().ID(itemID{"half"}).Width(0.5).Height(1)) })

	h.Step()

	if rect, _ := h.Rect(itemID{"half"}); rect.Width != 0.5 {
		t.Errorf("the element is %v wide, want the half a pixel it was set to", rect.Width)
	}
}

// reactingPlugin is a test's plugin whose task calls react with input's state off
// ui.ReactEvent.
type reactingPlugin struct {
	react func(state *input.State)
}

func (reactingPlugin) Name() kernel.PluginName { return "reacting" }

func (reactingPlugin) Dependencies() []kernel.PluginName { return []kernel.PluginName{ui.PluginName} }

func (p reactingPlugin) Init(configurator *kernel.Configurator, _ any) error {
	react := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, state kernel.Read[*input.State]) kernel.NoResult {
		p.react(state.Get())
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(react, kernel.NoArg{}, event.Ready).Handle())
	})
	return nil
}

func (reactingPlugin) Start(*kernel.Kernel) error { return nil }

func (reactingPlugin) Stop(*kernel.Kernel) error { return nil }

func (reactingPlugin) Destroy() error { return nil }

func TestEachStepsFrameIsInspectedAndRectReadsTheLast(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	declareCount := 0
	h.Declare(func(tree ui.Tree[itemID]) {
		declareCount++
		tree.Add(0,
			tree.Grid(tree.NewElement(), tree.NewElement().ID(itemID{"panel"})).Columns(1).Rows(1),
			tree.ColorPanel(ui.ColorParams{}).ID(itemID{"panel"}).Width(float32(10*declareCount)).Height(5),
			tree.ColorPanel(ui.ColorParams{}).ID(itemID{"panel"}).Width(50),
		)
	})

	h.Step()
	h.Step()

	inspections := h.Inspections()
	frames := h.Frames()
	if len(inspections) != 2 || len(frames) != 2 {
		t.Fatalf("two steps inspected %d frames in ui's words and %d in canvas's", len(inspections), len(frames))
	}
	for index, inspection := range inspections {
		if inspection.Beat != frames[index].Beat || inspection.Canvas.Beat != frames[index].Beat {
			t.Errorf("step %d inspected frame %+v, with canvas's of %+v, want %+v", index, inspection.Beat, inspection.Canvas.Beat, frames[index].Beat)
		}
	}
	// The first of the ID that was laid out: the one before has no cell.
	if rect, found := h.Rect(itemID{"panel"}); !found || rect != (m.Rect{Width: 20, Height: 5}) {
		t.Errorf("the panel lies at %+v, found %v, want the second update's", rect, found)
	}
}

func TestAfterRecordNothingNoFrameIsInspectedAndRectStillAnswers(t *testing.T) {
	h := NewHarness[itemID](t)
	h.RecordNothing()
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.Declare(func(tree ui.Tree[itemID]) { tree.Add(0, tree.NewElement().ID(itemID{"panel"}).Width(10).Height(5)) })

	h.Step()

	if inspections := h.Inspections(); len(inspections) != 0 {
		t.Errorf("%d frames were inspected, want none", len(inspections))
	}
	if rect, found := h.Rect(itemID{"panel"}); !found || rect != (m.Rect{Width: 10, Height: 5}) {
		t.Errorf("the panel lies at %+v, found %v", rect, found)
	}
}
