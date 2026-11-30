package ui_test

import (
	"math"
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

type interaction = ui.Interaction[gameID]

// clickAt has the player click at (x, y) of window, by the left button.
func clickAt(h *uitest.Harness[gameID], window platform.Window, x, y float32) {
	h.KeyboardMouse().MovePointer(window, platform.Point{X: x, Y: y})
	h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
}

// findClicked answers the IDs the last update told clicks of, in their order.
func findClicked(h *uitest.Harness[gameID]) []gameID {
	var clicked []gameID
	for _, interaction := range lastInteractions(h) {
		if interaction.Kind == ui.InteractionClick {
			clicked = append(clicked, interaction.ID)
		}
	}
	return clicked
}

// lastInteractions answers the last update's interactions.
func lastInteractions(h *uitest.Harness[gameID]) []interaction {
	updates := h.Interactions()
	return updates[len(updates)-1]
}

// expectClicked fails t unless a click at (x, y) of window, in the next update, is told of
// as want says, none where it is empty.
func expectClicked(t *testing.T, h *uitest.Harness[gameID], window platform.Window, x, y float32, want ...gameID) {
	t.Helper()
	clickAt(h, window, x, y)
	h.Step()
	if got := findClicked(h); !slices.Equal(got, want) {
		t.Errorf("a click at (%v, %v) clicked %v, want %v", x, y, got, want)
	}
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

func TestAClickIsHandledAndShownInTheSameUpdate(t *testing.T) {
	isOpen := false
	h := newHarness(t, makeReadingPlugin(func(interactions interactions) {
		if interactions.Clicked(1) {
			isOpen = !isOpen
		}
	}))
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Button(1, declarePanel(tree, red, 10, 10)).Padding(5))
		if isOpen {
			tree.Add(0, declarePanel(tree, green, 30, 30).ID(2).Left(100))
		}
	})
	h.Step()
	h.Click(1)

	h.Step()

	expectRect(t, h, 2, m.Rect{X: 100, Width: 30, Height: 30})
	if colors := frameColors(lastFrame(t, h)); !slices.Equal(colors, []m.Color{red, green}) {
		t.Errorf("the frame of the click drew %v, want what it opened", colors)
	}
	h.Step()
	if !isOpen || len(lastInteractions(h)) != 0 {
		t.Errorf("the next update was told of %v", lastInteractions(h))
	}
}

// v1's TestPluginSeesAScriptedClickAsAClick and TestPluginMapsWindowPointerToLogicalViewport,
// the viewport being a camera now.
func TestAnUpdatesInteractionsTellWhatHappenedInTheUnitsOfTheScreen(t *testing.T) {
	var last []interaction
	var latest interaction
	var hasUp, hasRight, hasOther, clicked bool
	h := newHarness(t, makeReadingPlugin(func(interactions interactions) {
		last = slices.Clone(interactions.All())
		latest, hasUp = interactions.Has(1, ui.InteractionUp, ui.ButtonLeft)
		_, hasRight = interactions.Has(1, ui.InteractionUp, ui.ButtonRight)
		_, hasOther = interactions.Has(2, ui.InteractionUp, ui.ButtonLeft)
		// Reading takes nothing away.
		clicked = interactions.Clicked(1) && interactions.Clicked(1)
	}))
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		// Two units to a point, from (100, 50).
		tree.SetCamera(canvas.Camera{Window: window, Position: m.Vec2{X: 100, Y: 50}, Pivot: m.Vec2{X: -0.5, Y: -0.5}, Zoom: 0.5})
		tree.Add(0, declarePanel(tree, red, 40, 40).ID(1).Left(20).Top(10))
	})
	h.Step()
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 12, Y: 8})
	h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 15, Y: 10})
	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)

	h.Step()

	makeWanted := func(kind ui.InteractionKind, x, y float32) interaction {
		return interaction{ID: 1, Kind: kind, Position: m.Vec2{X: x, Y: y}, Rect: m.Rect{X: 120, Y: 60, Width: 40, Height: 40}}
	}
	want := []interaction{makeWanted(ui.InteractionDown, 124, 66), makeWanted(ui.InteractionUp, 130, 70), makeWanted(ui.InteractionClick, 130, 70)}
	if !slices.Equal(last, want) {
		t.Errorf("the update was told of %+v, want %+v", last, want)
	}
	if !hasUp || latest != want[1] || hasRight || hasOther || !clicked {
		t.Errorf("Has answered %+v (%v, %v, %v), and Clicked %v", latest, hasUp, hasRight, hasOther, clicked)
	}
}

// v1's TestInteractionsHasUsesAndConsumesTopmostKind, which now neither consumes nor minds
// what happened to others.
func TestHasAnswersTheLatestInteractionWhateverElseHappened(t *testing.T) {
	var latest interaction
	h := newHarness(t, makeReadingPlugin(func(interactions interactions) {
		latest, _ = interactions.Has(1, ui.InteractionDown, ui.ButtonLeft)
	}))
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Horizontal(declarePanel(tree, red, 20, 20).ID(1), declarePanel(tree, red, 20, 20).ID(2)))
	})
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Window: window, Pivot: m.Vec2{X: -0.5, Y: -0.5}})
		tree.Add(0, tree.Horizontal(declarePanel(tree, red, 20, 20).ID(1), declarePanel(tree, red, 20, 20).ID(2)))
	})
	h.Step()
	clickAt(h, window, 5, 5)
	clickAt(h, window, 15, 5)
	clickAt(h, window, 25, 5)

	h.Step()

	if latest.Position != (m.Vec2{X: 15, Y: 5}) {
		t.Errorf("the latest press is %+v, want the second of two", latest)
	}
	if clicked := findClicked(h); !slices.Equal(clicked, []gameID{1, 1, 2}) {
		t.Errorf("clicked %v", clicked)
	}
}

// Events are collected by jobs of their own, and taken in the order they came.
func TestNothingThePlayerDoesInOneUpdateIsLostOrOutOfOrder(t *testing.T) {
	var window platform.Window
	h := newHarness(t)
	h.Declare(func(tree tree) {
		row := tree.Horizontal()
		for id := range gameID(30) {
			row.Children(declarePanel(tree, red, 10, 10).ID(id))
		}
		tree.SetCamera(canvas.Camera{Window: window, Pivot: m.Vec2{X: -0.5, Y: -0.5}})
		tree.Add(0, row)
	})
	window = h.OpenWindow(windowSize)
	h.Step()
	var want []interaction
	for round := range 20 {
		for id := range gameID(30) {
			x := float32(10*id + 5)
			clickAt(h, window, x, 5)
			for _, kind := range []ui.InteractionKind{ui.InteractionDown, ui.InteractionUp, ui.InteractionClick} {
				want = append(want, interaction{ID: id, Kind: kind, Position: m.Vec2{X: x, Y: 5}, Rect: m.Rect{X: 10 * float32(id), Width: 10, Height: 10}})
			}
		}
		h.Step()
		if got := lastInteractions(h); !slices.Equal(got, want) {
			t.Fatalf("round %d told of %d interactions, want %d in their order", round, len(got), len(want))
		}
		want = want[:0]
	}
}

// The update that moves an element applies its input to where it was.
func TestInputIsAppliedToTheTreesTheUpdateBeforeLaidOut(t *testing.T) {
	left := float32(0)
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil)
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.Add(0, declarePanel(tree, red, 10, 10).ID(1).Left(left))
		left += 100
	})
	expectClicked(t, h, window, 5, 5)

	expectClicked(t, h, window, 5, 5, 1)
	expectClicked(t, h, window, 105, 5, 1)
	expectClicked(t, h, window, 105, 5)
}

func TestEachWindowsPointerIsTriedAgainstItsOwnCameras(t *testing.T) {
	var second platform.Window
	var takenOfZero, takenOfSecond bool
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil,
		makeDeclaringPlugin(func(tree tree) {
			tree.SetCamera(canvas.Camera{Window: second, Pivot: m.Vec2{X: -0.5, Y: -0.5}, Layers: canvas.MakeLayer(5)})
			tree.Add(5, declarePanel(tree, green, 50, 50).ID(2))
		}),
		makeReadingPlugin(func(interactions interactions) {
			takenOfZero = interactions.IsPointerTaken(platform.Window{})
			takenOfSecond = interactions.IsPointerTaken(second)
		}),
	)
	first := h.OpenWindow(windowSize)
	second = h.OpenWindow(windowSize)
	h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, red, 20, 20).ID(1)) })
	h.Step()

	expectClicked(t, h, first, 5, 5, 1)
	if !takenOfZero || takenOfSecond {
		t.Errorf("over the main window's panel, its pointer is taken: %v, the other's: %v", takenOfZero, takenOfSecond)
	}
	expectClicked(t, h, second, 5, 5, 2)
	if takenOfZero || !takenOfSecond {
		t.Errorf("over the other window's panel, the main one's pointer is taken: %v, its own: %v", takenOfZero, takenOfSecond)
	}
	expectClicked(t, h, first, 40, 40)
	if takenOfZero || takenOfSecond {
		t.Errorf("over nothing, the pointers are taken: %v, %v", takenOfZero, takenOfSecond)
	}
}

// Whatever order the trees come in, the camera of the highest order lies over the others,
// and of two of one order the one set later.
func TestAClickIsRoutedByTryingTheCamerasFromTheHighestOrderDown(t *testing.T) {
	makeTree := func(id gameID, layer int32, order render.Order, width float32) func(tree tree) {
		return func(tree tree) {
			tree.SetCamera(canvas.Camera{Pivot: m.Vec2{X: -0.5, Y: -0.5}, Order: order, Layers: canvas.MakeLayer(layer)})
			tree.Add(layer, declarePanel(tree, red, width, 10).ID(id))
		}
	}
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil, makeDeclaringPlugin(
		makeTree(2, 2, 5, 40),
		makeTree(3, 9, 1, 60),
		makeTree(4, 1, 5, 30),
		// Of one camera with the second, on its layer and so over it.
		makeTree(5, 9, 1, 50),
		// Of the first's camera, which the third's lies over.
		makeTree(6, 2, 5, 25),
	))
	window := h.OpenWindow(windowSize)
	// The default camera is drawn after every other, though its tree is the first.
	h.Declare(func(tree tree) { tree.Add(100, declarePanel(tree, red, 10, 10).ID(1)) })
	h.Step()

	expectClicked(t, h, window, 5, 5, 1)
	expectClicked(t, h, window, 20, 5, 4)
	expectClicked(t, h, window, 35, 5, 2)
	expectClicked(t, h, window, 45, 5, 5)
	expectClicked(t, h, window, 55, 5, 3)
	expectClicked(t, h, window, 65, 5)
}

// Of the trees of one camera, a layer goes before the order of the trees.
func TestTreesThatShareACameraAreOneInterfaceToThePointer(t *testing.T) {
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil, makeDeclaringPlugin(
		func(tree tree) { tree.Add(0, declarePanel(tree, red, 10, 10).ID(1).Layer(5)) },
		func(tree tree) { tree.Add(0, declarePanel(tree, red, 20, 10).ID(2)) },
		func(tree tree) { tree.Add(0, declarePanel(tree, red, 15, 10).ID(3)) },
	))
	window := h.OpenWindow(windowSize)
	h.Step()

	expectClicked(t, h, window, 5, 5, 1)
	expectClicked(t, h, window, 12, 5, 3)
	expectClicked(t, h, window, 17, 5, 2)
}

// Each case clicks at (40, 30) of the window, with what a camera shows there.
func TestAClickIsConvertedByTheCameraAndKeptToWhatItDrawsInto(t *testing.T) {
	topLeft := m.Vec2{X: -0.5, Y: -0.5}
	cases := []struct {
		name       string
		camera     canvas.Camera
		isOver     bool
		at         m.Vec2
		hasReports bool
	}{
		{"plain", canvas.Camera{Pivot: topLeft}, true, m.Vec2{X: 40, Y: 30}, false},
		{"centred", canvas.Camera{}, true, m.Vec2{X: -120, Y: -90}, false},
		{"zoomed", canvas.Camera{Pivot: topLeft, Zoom: 2}, true, m.Vec2{X: 20, Y: 15}, false},
		{"turned", canvas.Camera{Rotation: math.Pi / 2}, true, m.Vec2{X: 90, Y: -120}, true},
		{"mirrored", canvas.Camera{Pivot: topLeft, Zoom: -1}, true, m.Vec2{X: -40, Y: -30}, true},
		{"in a viewport", canvas.Camera{Pivot: topLeft, Viewport: m.Rect{X: 0.0625, Width: 0.5, Height: 1}}, true, m.Vec2{X: 20, Y: 30}, false},
		{"beside a viewport", canvas.Camera{Pivot: topLeft, Viewport: m.Rect{X: 0.5, Width: 0.5, Height: 1}}, false, m.Vec2{}, false},
		{"on an edge of a viewport", canvas.Camera{Pivot: topLeft, Viewport: m.Rect{X: 0.125, Width: 0.5, Height: 1}}, true, m.Vec2{Y: 30}, false},
		{"on the far edge of a viewport", canvas.Camera{Pivot: topLeft, Viewport: m.Rect{Width: 0.125, Height: 1}}, false, m.Vec2{}, false},
		{"turned in a viewport", canvas.Camera{Rotation: 0.5, Viewport: m.Rect{Width: 0.5, Height: 1}}, true, m.Vec2{X: 8.04498, Y: -98.15945}, true},
		{"turned in a viewport beside", canvas.Camera{Rotation: 0.5, Viewport: m.Rect{X: 0.5, Width: 0.5, Height: 1}}, false, m.Vec2{}, true},
		{"in a bar", canvas.Camera{Size: m.Vec2{X: 100, Y: 200}, Fit: canvas.FitInscribe}, false, m.Vec2{}, false},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			h := uitest.NewHarness[gameID](t)
			h.Spawn(nil, nil, nil)
			if test.hasReports {
				h.ExpectReport(ui.ReportKindCameraUneven)
			}
			window := h.OpenWindow(windowSize)
			h.Declare(func(tree tree) {
				tree.SetCamera(test.camera)
				tree.Add(0, tree.NewElement().Fill().ID(1))
			})
			h.Step()
			clickAt(h, window, 40, 30)

			h.Step()

			got := lastInteractions(h)
			if !test.isOver {
				if len(got) != 0 {
					t.Errorf("told of %+v, want nothing", got)
				}
				return
			}
			if len(got) != 3 || got[0].Position.Sub(test.at).Length() > 1e-3 {
				t.Errorf("told of %+v, want a click at %v", got, test.at)
			}
		})
	}
}

func TestAViewportTakesThePointerFromItsOwnPixelsAtAnyZoom(t *testing.T) {
	var camera canvas.Camera
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil)
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.SetCamera(camera)
		// Past the screen, whose last pixels layout cuts.
		tree.Add(0, tree.NewElement().ID(1).Left(-10).Top(-10).Right(-10).Bottom(-10).ShrinkX(0))
	})
	for step := range 10 {
		zoom := 0.7 + 0.3*float32(step)
		camera = canvas.Camera{Viewport: m.Rect{X: 0.125, Y: 0.125, Width: 0.5, Height: 0.5}, Zoom: zoom, Position: m.Vec2{X: 313.7, Y: 217.3}}
		h.Step()
		expectClicked(t, h, window, 40, 30, 1)
		expectClicked(t, h, window, 39, 30)
		expectClicked(t, h, window, 40, 29)
		expectClicked(t, h, window, 199, 149, 1)
		expectClicked(t, h, window, 200, 149)
		expectClicked(t, h, window, 199, 150)
	}
}

func TestATreeOnATextureTakesNoPointer(t *testing.T) {
	var texture render.Texture
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil, makeTextureMaker(&texture))
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Texture: texture, Pivot: m.Vec2{X: -0.5, Y: -0.5}})
		tree.Add(0, declarePanel(tree, red, 64, 32).ID(1))
	})
	h.Step()
	h.Step()
	expectRect(t, h, 1, m.Rect{Width: 64, Height: 32})

	expectClicked(t, h, window, 5, 5)
}

func TestAVisualOnALayerItsCameraDoesNotTakeTakesNoPointer(t *testing.T) {
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil)
	h.ExpectReport(ui.ReportKindLayerNotTaken)
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Pivot: m.Vec2{X: -0.5, Y: -0.5}, Layers: canvas.MakeLayer(1)})
		tree.Add(1, tree.Overlay(declarePanel(tree, green, 20, 20).ID(2).Layer(1)).ID(1).Width(20).Height(20))
	})
	h.Step()

	expectClicked(t, h, window, 5, 5, 1)
}

// The position the events carry lies on the panel all the same.
func TestWhileThePointerIsHiddenOrOutOfTheWindowAPressIsOverNothing(t *testing.T) {
	isHidden := false
	var window platform.Window
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil, testPlugin{name: "hiding", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, hiddenPointers kernel.Write[*input.HiddenPointers]) kernel.NoResult {
			hiddenPointers.Get().SetHidden(window, isHidden)
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}})
	window = h.OpenWindow(windowSize)
	h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, red, 20, 20).ID(1)) })
	h.Step()
	expectClicked(t, h, window, 5, 5, 1)

	isHidden = true
	h.Step()
	expectClicked(t, h, window, 5, 5)

	isHidden = false
	h.Step()
	expectClicked(t, h, window, 5, 5, 1)

	h.KeyboardMouse().MovePointerOut()
	h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
	h.Step()
	if told := lastInteractions(h); len(told) != 0 {
		t.Errorf("outside the window, told of %+v", told)
	}
}

// lockableWindows is a WindowsSocket of windows whose cursor locks, as a headless one's
// does not.
type lockableWindows struct {
	platform.WindowsSocket
	isLocked *bool
}

// EffectiveCursorMode answers CursorModeLocked where the windows are locked.
func (w lockableWindows) EffectiveCursorMode(window platform.Window) platform.CursorMode {
	if *w.isLocked {
		return platform.CursorModeLocked
	}
	return w.WindowsSocket.EffectiveCursorMode(window)
}

func TestAWindowWithALockedCursorGivesUINoPointer(t *testing.T) {
	var window platform.Window
	isLocked := false
	isTaken := false
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil,
		testPlugin{name: "locking", init: func(configurator *kernel.Configurator) {
			configurator.WrapSocket(func(windows platform.WindowsSocket) platform.WindowsSocket {
				return lockableWindows{WindowsSocket: windows, isLocked: &isLocked}
			})
		}},
		makeReadingPlugin(func(interactions interactions) { isTaken = interactions.IsPointerTaken(window) }),
	)
	window = h.OpenWindow(windowSize)
	h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, red, 20, 20).ID(1)) })
	h.Step()
	expectClicked(t, h, window, 5, 5, 1)
	if !isTaken {
		t.Error("over the panel, the pointer is not taken")
	}

	isLocked = true
	h.Step()
	h.Step()
	expectClicked(t, h, window, 5, 5)
	if isTaken {
		t.Error("with the cursor locked, the pointer is taken")
	}

	isLocked = false
	h.Step()
	expectClicked(t, h, window, 5, 5, 1)
}

// A window that closes takes with it the button held in it, which the system then
// releases.
func TestAButtonHeldInAWindowThatClosesIsNoClick(t *testing.T) {
	var window platform.Window
	isClosing := false
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil, makeManagerPlugin(func(manager *platform.WindowManager) {
		if isClosing {
			manager.Close(window)
		}
	}))
	h.OpenWindow(windowSize)
	// The one opened last has the focus, which its end loses.
	window = h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Window: window, Pivot: m.Vec2{X: -0.5, Y: -0.5}})
		tree.Add(0, declarePanel(tree, red, 20, 20).ID(1))
	})
	h.Step()
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 5})
	h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
	h.Step()
	if told := lastInteractions(h); len(told) != 1 {
		t.Fatalf("told of %+v, want the press", told)
	}

	isClosing = true
	h.Step()
	for range 3 {
		// The window is gone by the update after.
		isClosing = false
		h.Step()
		if told := lastInteractions(h); len(told) != 0 {
			t.Errorf("told of %+v, want nothing", told)
		}
	}
}

// v1's TestPluginProcessesAndClearsEveryUpdate: the release is told of though the element
// is gone, and is no click.
func TestAnElementGoneWhileItHoldsAButtonIsToldOfTheReleaseAndNotClicked(t *testing.T) {
	isDeclared := true
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil)
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		if isDeclared {
			tree.Add(0, declarePanel(tree, red, 20, 20).ID(1))
		}
	})
	h.Step()
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 5})
	h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
	isDeclared = false
	h.Step()

	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
	h.Step()

	want := []interaction{{ID: 1, Kind: ui.InteractionUp, Position: m.Vec2{X: 5, Y: 5}, Rect: m.Rect{Width: 20, Height: 20}}}
	if got := lastInteractions(h); !slices.Equal(got, want) {
		t.Errorf("told of %+v, want %+v", got, want)
	}
}

func TestAnElementLooksPressedFromTheUpdateOfThePressUntilThatOfTheRelease(t *testing.T) {
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil)
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Button(1, declareStatePanel(tree)).Width(40))
	})
	expectColor := func(situation string, want m.Color) {
		t.Helper()
		h.Step()
		if colors := frameColors(lastFrame(t, h)); !slices.Equal(colors, []m.Color{want}) {
			t.Errorf("%s, drew %v, want %v", situation, colors, want)
		}
	}
	expectColor("at first", red)

	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 5})
	h.KeyboardMouse().PressKey(window, input.KeyMouseRight)
	expectColor("pressed", green)

	h.KeyboardMouse().MovePointer(window, platform.Point{X: 200, Y: 200})
	expectColor("with the pointer off it", green)

	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseRight)
	expectColor("released", red)
}

// A cursor the game moves tells of no move, and is where it was moved to all the same.
func TestThePointerIsWhereTheGameMovedTheCursorTo(t *testing.T) {
	var window platform.Window
	isMoving := false
	isTaken := false
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil,
		makeManagerPlugin(func(manager *platform.WindowManager) {
			if isMoving {
				manager.SetCursorPosition(window, platform.Point{X: 5, Y: 5})
			}
		}),
		makeReadingPlugin(func(interactions interactions) { isTaken = interactions.IsPointerTaken(window) }),
	)
	window = h.OpenWindow(windowSize)
	h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, red, 20, 20).ID(1)) })
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 200, Y: 200})
	h.Step()
	h.Step()
	if isTaken {
		t.Error("over nothing, the pointer is taken")
	}

	isMoving = true
	h.Step()
	h.Step()
	if !isTaken {
		t.Error("the cursor moved over the panel, the pointer is not taken")
	}
}
