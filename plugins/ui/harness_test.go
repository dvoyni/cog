package ui_test

import (
	"bytes"
	"image"
	"image/png"
	"slices"
	"strings"
	"testing"
	"testing/fstest"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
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

// topLeft is the pivot of a camera that shows its world from the top left.
var topLeft = m.Vec2{X: -0.5, Y: -0.5}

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
	h, _ := newWindowHarness(t, plugins...)
	return h
}

// newWindowHarness answers what newHarness does, with its window.
func newWindowHarness(t testing.TB, plugins ...kernel.Plugin) (*uitest.Harness[gameID], platform.Window) {
	t.Helper()
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil, plugins...)
	return h, h.OpenWindow(windowSize)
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

// makeManagerPlugin answers a plugin that does change to the windows as each update
// reacts.
func makeManagerPlugin(change func(manager *platform.WindowManager)) kernel.Plugin {
	return testPlugin{name: "manager", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
			change(manager.Get())
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}}
}

// makeClosingPlugin answers a plugin that closes window, as each update reacts, once
// isClosing is set, and until it has closed.
func makeClosingPlugin(window *platform.Window, isClosing *bool) kernel.Plugin {
	return makeManagerPlugin(func(manager *platform.WindowManager) {
		if *isClosing {
			manager.Close(*window)
		}
	})
}

// makeHidingPlugin answers a plugin that hides the pointer in window, as each update reacts,
// while isHidden is set.
func makeHidingPlugin(window *platform.Window, isHidden *bool) kernel.Plugin {
	return testPlugin{name: "hiding", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, hiddenPointers kernel.Write[*input.HiddenPointers]) kernel.NoResult {
			hiddenPointers.Get().SetHidden(*window, *isHidden)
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

// expectConfigPanics fails t unless ui refuses each of configs, which are named.
func expectConfigPanics(t *testing.T, configs map[string]ui.Config) {
	t.Helper()
	for name, config := range configs {
		t.Run(name, func(t *testing.T) {
			defer func() {
				if message, _ := recover().(string); !strings.HasPrefix(message, "ui: ") {
					t.Errorf("it panicked with %q", message)
				}
			}()
			ui.NewPlugin[gameID]().Init(nil, &config)
		})
	}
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

// newPictureHarness answers a harness with the tests' pictures, its window open.
func newPictureHarness(t testing.TB) *uitest.Harness[gameID] {
	t.Helper()
	return newHarness(t, makePicturePlugin(t))
}

// makePicturePlugin answers a plugin that mounts the tests' pictures.
func makePicturePlugin(t testing.TB) kernel.Plugin {
	t.Helper()
	files := fstest.MapFS{}
	for path, size := range map[string]m.Vec2i{
		"wide.png":        {X: 20, Y: 10},
		"panel.png":       {X: 12, Y: 12},
		"topleft.png":     {X: 5, Y: 7},
		"bottomright.png": {X: 3, Y: 4},
	} {
		var encoded bytes.Buffer
		if err := png.Encode(&encoded, image.NewNRGBA(image.Rect(0, 0, size.X, size.Y))); err != nil {
			t.Fatalf("encoding %s: %v", path, err)
		}
		files[path] = &fstest.MapFile{Data: encoded.Bytes()}
	}
	return testPlugin{name: "pictures", init: func(configurator *kernel.Configurator) {
		configurator.BindSocket(platform.ReadMountSocket{FS: files})
	}}
}

// drawnSprites answers the sprites drawn in the last frame, in the order they were drawn.
func drawnSprites(t testing.TB, h *uitest.Harness[gameID]) []canvas.Sprite {
	t.Helper()
	var sprites []canvas.Sprite
	for _, camera := range lastFrame(t, h).Cameras {
		for _, batch := range camera.Batches {
			for _, entry := range batch.Entries {
				if entry.Kind == canvas.EntryKindSprite {
					sprites = append(sprites, entry.Sprite)
				}
			}
		}
	}
	return sprites
}

// expectSprites fails t unless the sprites drawn in the last frame are want.
func expectSprites(t testing.TB, h *uitest.Harness[gameID], want ...canvas.Sprite) {
	t.Helper()
	if got := drawnSprites(t, h); !slices.Equal(got, want) {
		t.Errorf("drew %+v, want %+v", got, want)
	}
}
