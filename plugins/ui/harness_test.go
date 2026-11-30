package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// gameID is the ID type of the game the tests stand for.
type gameID int

type tree = ui.Tree[gameID]

type element = ui.Element[gameID]

type interactions = ui.Interactions[gameID]

// windowSize is the size of the window the tests open, in points and, at scale 1,
// in pixels.
var windowSize = platform.Size{Width: 320, Height: 240}

// The colours the tests' panels are told apart by.
var (
	red   = m.Color{R: 1, A: 1}
	green = m.Color{G: 1, A: 1}
	blue  = m.Color{B: 1, A: 1}
)

// newHarness answers a harness spawned with plugins and the default configs, its
// window open.
func newHarness(t testing.TB, plugins ...kernel.Plugin) *uitest.Harness[gameID] {
	t.Helper()
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil, plugins...)
	h.OpenWindow(windowSize)
	return h
}

// declarePanel declares a panel of color, width by height.
func declarePanel(tree tree, color m.Color, width, height float32) element {
	return tree.ColorPanel(ui.ColorParams{Color: color}).Width(width).Height(height)
}

// testPlugin is a test's plugin, listed after ui, that does what its init does.
type testPlugin struct {
	name kernel.PluginName
	init func(configurator *kernel.Configurator)
}

func (p testPlugin) Name() kernel.PluginName { return p.name }

func (testPlugin) Dependencies() []kernel.PluginName { return []kernel.PluginName{ui.PluginName} }

func (p testPlugin) Init(configurator *kernel.Configurator, _ any) error {
	p.init(configurator)
	return nil
}

func (testPlugin) Start(*kernel.Kernel) error { return nil }

func (testPlugin) Stop(*kernel.Kernel) error { return nil }

func (testPlugin) Destroy() error { return nil }

// joinReacting has task scheduled with arg after ReactEvent's Ready, joined to it.
func joinReacting[A any](configurator *kernel.Configurator, task *kernel.Task[A, kernel.NoResult], arg A) {
	configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(task, arg, event.Ready).Handle())
	})
}

// joinDeclaring has task scheduled with arg after DeclareEvent's Ready, joined to it.
func joinDeclaring[A any](configurator *kernel.Configurator, task *kernel.Task[A, kernel.NoResult], arg A) {
	configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent) (ui.DeclareEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(task, arg, event.Ready).Handle())
	})
}

// makeDeclaringPlugin answers a plugin with a declaring task for each of declares, in
// their order, each scheduled after DeclareEvent's Ready and joined to it.
func makeDeclaringPlugin(declares ...func(tree tree)) kernel.Plugin {
	return testPlugin{name: "declaring", init: func(configurator *kernel.Configurator) {
		for _, declare := range declares {
			joinDeclaring(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, tree tree) kernel.NoResult {
				declare(tree)
				return kernel.NoResult{}
			}), kernel.NoArg{})
		}
	}}
}

// makeReadingPlugin answers a plugin that calls read with Interactions in each update,
// as it reacts.
func makeReadingPlugin(read func(interactions interactions)) kernel.Plugin {
	return testPlugin{name: "reading", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Read[interactions]) kernel.NoResult {
			read(handle.Get())
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}}
}

// makeCanvasPlugin answers a plugin that records into canvas, each frame, what record
// does.
func makeCanvasPlugin(record func(list canvas.CommandList)) kernel.Plugin {
	return testPlugin{name: "canvas user", init: func(configurator *kernel.Configurator) {
		task := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, list canvas.CommandList) kernel.NoResult {
			record(list)
			return kernel.NoResult{}
		})
		configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent) (canvas.FrameEvent, kernel.JobHandle) {
			return event, ex.Join(in, ex.Schedule(task, kernel.NoArg{}, event.Ready).Handle())
		})
	}}
}

// lastFrame answers the frame the last Step drew.
func lastFrame(t testing.TB, h *uitest.Harness[gameID]) canvas.Inspection {
	t.Helper()
	frames := h.Frames()
	if len(frames) == 0 {
		t.Fatal("no frame was drawn")
	}
	return frames[len(frames)-1]
}

// shapesOf answers the shapes camera drew, in the order they were drawn.
func shapesOf(camera canvas.InspectedCamera) []canvas.Shape {
	var shapes []canvas.Shape
	for _, batch := range camera.Batches {
		for _, entry := range batch.Entries {
			shapes = append(shapes, entry.Shape)
		}
	}
	return shapes
}

// colorsOf answers the colours of the shapes camera drew, in the order they were
// drawn.
func colorsOf(camera canvas.InspectedCamera) []m.Color {
	var colors []m.Color
	for _, shape := range shapesOf(camera) {
		colors = append(colors, shape.Tint)
	}
	return colors
}

// frameColors answers the colours of the shapes frame drew, camera by camera.
func frameColors(frame canvas.Inspection) []m.Color {
	var colors []m.Color
	for _, camera := range frame.Cameras {
		colors = append(colors, colorsOf(camera)...)
	}
	return colors
}

// expectRect fails t unless the element with id was laid out at want.
func expectRect(t testing.TB, h *uitest.Harness[gameID], id gameID, want m.Rect) {
	t.Helper()
	if got, found := h.Rect(id); !found || got != want {
		t.Errorf("element %d lies at %+v, found %v, want %+v", id, got, found, want)
	}
}
