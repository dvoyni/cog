package ui_test

import (
	"sync/atomic"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// expectCursorShape runs an update and fails t unless window's cursor has the shape want
// after it, as the situation is.
func expectCursorShape(t *testing.T, h *uitest.Harness[gameID], window platform.Window, situation string, want platform.CursorShape) {
	t.Helper()
	h.Step()
	if got := h.CursorShape(window); got != want {
		t.Errorf("%s, the cursor's shape is %d, want %d", situation, got, want)
	}
}

// declareCursorScreen declares a panel with the text shape, one with none, and one that is
// dragged with the move shape.
func declareCursorScreen(tree tree) {
	tree.Add(0, tree.Horizontal(
		declarePanel(tree, red, 20, 20).Cursor(ui.CursorShapeText),
		declarePanel(tree, green, 20, 20).ID(2),
		declarePanel(tree, blue, 20, 20).ID(3).Draggable().Cursor(ui.CursorShapeMove),
	))
}

func TestTheCursorTakesTheShapeOfWhatIsUnderThePointerAndTheGamesBackAfter(t *testing.T) {
	var asked []platform.CursorShape
	h, window := newWindowHarness(t, makeManagerPlugin(func(manager *platform.WindowManager) {
		for _, shape := range asked {
			manager.SetCursorShape(manager.AppendWindows(nil)[0], shape)
		}
		asked = nil
	}))
	moveTo := func(x float32) { h.KeyboardMouse().MovePointer(window, platform.Point{X: x, Y: 5}) }
	h.Declare(declareCursorScreen)
	h.Step()
	expectCursorShape(t, h, window, "at first", platform.CursorShapeDefault)

	moveTo(5)
	expectCursorShape(t, h, window, "over the first", platform.CursorShapeText)
	expectCursorShape(t, h, window, "still there", platform.CursorShapeText)
	moveTo(45)
	expectCursorShape(t, h, window, "over the third", platform.CursorShapeMove)
	moveTo(25)
	expectCursorShape(t, h, window, "over one with none", platform.CursorShapeDefault)

	asked = []platform.CursorShape{platform.CursorShapeCrosshair}
	expectCursorShape(t, h, window, "with the game's own", platform.CursorShapeCrosshair)
	moveTo(5)
	expectCursorShape(t, h, window, "over the first", platform.CursorShapeText)
	moveTo(45)
	expectCursorShape(t, h, window, "over the third", platform.CursorShapeMove)
	moveTo(200)
	expectCursorShape(t, h, window, "over nothing", platform.CursorShapeCrosshair)

	// What the game asks for meanwhile shows once the elements give none.
	moveTo(5)
	expectCursorShape(t, h, window, "over the first again", platform.CursorShapeText)
	asked = []platform.CursorShape{platform.CursorShapeWait}
	expectCursorShape(t, h, window, "asked for another meanwhile", platform.CursorShapeText)
	h.KeyboardMouse().MovePointerOut()
	expectCursorShape(t, h, window, "outside the window", platform.CursorShapeWait)

	// As it does when it is asked for as they end to give one.
	moveTo(5)
	expectCursorShape(t, h, window, "over the first once more", platform.CursorShapeText)
	asked = []platform.CursorShape{platform.CursorShapeNotAllowed}
	moveTo(200)
	expectCursorShape(t, h, window, "asked for as the pointer leaves", platform.CursorShapeNotAllowed)
	expectCursorShape(t, h, window, "after it", platform.CursorShapeNotAllowed)
}

func TestWhileAButtonIsHeldTheCursorHasItsHoldersShape(t *testing.T) {
	h, window := newWindowHarness(t)
	h.Declare(declareCursorScreen)
	h.Step()
	h.Drag(3, platform.Point{X: -40})
	expectCursorShape(t, h, window, "dragged over another", platform.CursorShapeMove)
	expectCursorShape(t, h, window, "still", platform.CursorShapeMove)

	h.Drop()
	expectCursorShape(t, h, window, "dropped", platform.CursorShapeText)

	h.Drag(3, platform.Point{X: 200})
	expectCursorShape(t, h, window, "dragged over nothing", platform.CursorShapeMove)
	h.SetFocused(window, false)
	expectCursorShape(t, h, window, "the hold lost", platform.CursorShapeDefault)
}

// The pointer does not move: the element does.
func TestTheCursorTakesTheShapeOfWhatIsLaidOutUnderIt(t *testing.T) {
	isOpen := false
	h, window := newWindowHarness(t)
	h.Declare(func(tree tree) {
		if isOpen {
			declareCursorScreen(tree)
		}
	})
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 5})
	expectCursorShape(t, h, window, "over nothing", platform.CursorShapeDefault)

	isOpen = true
	expectCursorShape(t, h, window, "as it opens", platform.CursorShapeText)
	isOpen = false
	expectCursorShape(t, h, window, "as it closes", platform.CursorShapeDefault)
}

func TestEachWindowsCursorHasAShapeOfItsOwn(t *testing.T) {
	var second platform.Window
	isClosing := false
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil,
		makeDeclaringPlugin(func(tree tree) {
			tree.SetCamera(canvas.Camera{Window: second, Pivot: topLeft, Layers: canvas.MakeLayer(5)})
			tree.Add(5, declarePanel(tree, green, 50, 50).ID(2).Cursor(ui.CursorShapeWait))
		}),
		makeClosingPlugin(&second, &isClosing),
	)
	first := h.OpenWindow(windowSize)
	second = h.OpenWindow(windowSize)
	h.Declare(declareCursorScreen)
	h.Step()

	h.KeyboardMouse().MovePointer(second, platform.Point{X: 5, Y: 5})
	expectCursorShape(t, h, second, "over the second's", platform.CursorShapeWait)
	expectCursorShape(t, h, first, "beside it", platform.CursorShapeDefault)
	h.KeyboardMouse().MovePointer(first, platform.Point{X: 5, Y: 5})
	expectCursorShape(t, h, first, "over the first's", platform.CursorShapeText)
	expectCursorShape(t, h, second, "beside it", platform.CursorShapeDefault)

	// A window that closes takes its shape with it.
	h.KeyboardMouse().MovePointer(second, platform.Point{X: 5, Y: 5})
	expectCursorShape(t, h, second, "over the second's again", platform.CursorShapeWait)
	isClosing = true
	h.Step()
	isClosing = false
	expectCursorShape(t, h, first, "the second closed", platform.CursorShapeDefault)
	h.KeyboardMouse().MovePointer(first, platform.Point{X: 5, Y: 5})
	expectCursorShape(t, h, first, "back over the first's", platform.CursorShapeText)
}

func TestEveryCursorShapeIsShownAsPlatformsOfItsName(t *testing.T) {
	shapes := map[ui.CursorShape]platform.CursorShape{
		ui.CursorShapeDefault:                  platform.CursorShapeDefault,
		ui.CursorShapePointer:                  platform.CursorShapePointer,
		ui.CursorShapeText:                     platform.CursorShapeText,
		ui.CursorShapeCrosshair:                platform.CursorShapeCrosshair,
		ui.CursorShapeMove:                     platform.CursorShapeMove,
		ui.CursorShapeResizeNorthSouth:         platform.CursorShapeResizeNorthSouth,
		ui.CursorShapeResizeEastWest:           platform.CursorShapeResizeEastWest,
		ui.CursorShapeResizeNorthwestSoutheast: platform.CursorShapeResizeNorthwestSoutheast,
		ui.CursorShapeResizeNortheastSouthwest: platform.CursorShapeResizeNortheastSouthwest,
		ui.CursorShapeNotAllowed:               platform.CursorShapeNotAllowed,
		ui.CursorShapeWait:                     platform.CursorShapeWait,
	}
	var declared ui.CursorShape
	h, window := newWindowHarness(t)
	h.Declare(func(tree tree) { tree.Add(0, tree.NewElement().Fill().Cursor(declared)) })
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 5})
	for shape, want := range shapes {
		declared = shape
		expectCursorShape(t, h, window, "declared", want)
	}
	if len(shapes) != int(ui.CursorShapeWait)+1 {
		t.Errorf("%d shapes were shown, want all", len(shapes))
	}
}

// The game's own jobs, in no order with ui's, ask for shapes and read them while ui shows
// its own.
func TestTheGameAsksForCursorShapesWhileTheInterfaceShowsItsOwn(t *testing.T) {
	var readCount atomic.Int64
	var window platform.Window
	h := canvastest.NewHarness(t)
	h.AddTrack(metronome.NewTrack[metronome.UpdateEvent]("update", metronome.Variable()))
	var shape atomic.Int64
	h.Spawn(nil, nil, input.NewPlugin(), ui.NewPlugin[gameID](),
		makeDeclaringPlugin(func(tree tree) {
			tree.Add(0, tree.NewElement().Fill().ID(1).Cursor(ui.CursorShape(shape.Add(1)%3)))
		}),
		testPlugin{name: "asking", init: func(configurator *kernel.Configurator) {
			ask := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
				for range 20 {
					manager.Get().SetCursorShape(window, platform.CursorShapeWait)
				}
				return kernel.NoResult{}
			})
			read := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, manager kernel.Read[*platform.WindowManager]) kernel.NoResult {
				for range 200 {
					if _, isOpen := manager.Get().RequestedCursorShape(window); isOpen {
						readCount.Add(1)
					}
				}
				return kernel.NoResult{}
			})
			// What gives the pointer to the interface, with no device.
			enter := configurator.RegisterTask0(func(k *kernel.Kernel, _ kernel.NoArg) kernel.NoResult {
				k.Publish(input.PointerEnterEvent{Window: window})
				return kernel.NoResult{}
			})
			configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent) (canvas.FrameEvent, kernel.JobHandle) {
				ex.Schedule(enter, kernel.NoArg{}, event.Ready)
				ex.Schedule(read, kernel.NoArg{}, event.Ready)
				ex.Schedule(ask, kernel.NoArg{}, event.Ready)
				return event, in
			})
		}},
	)
	window = h.OpenWindow(windowSize)

	for range 60 {
		h.Step()
	}

	if readCount.Load() == 0 {
		t.Error("no shape was read")
	}
}
