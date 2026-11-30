package ui_test

import (
	"math"
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

func TestAPanelShowsWithNoCameraOfTheGames(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(7, declarePanel(tree, red, 100, 20).ID(1).Left(30).Top(40))
	})

	h.Step()

	expectRect(t, h, 1, m.Rect{X: 30, Y: 40, Width: 100, Height: 20})
	frame := lastFrame(t, h)
	// canvas's default camera is kept for the layers below.
	if len(frame.Cameras) != 2 {
		t.Fatalf("the frame was seen through %d cameras, want canvas's default one and ui's", len(frame.Cameras))
	}
	camera := frame.Cameras[1]
	want := canvas.Camera{
		Pivot:             m.Vec2{X: -0.5, Y: -0.5},
		Layers:            canvas.MakeLayers(canvas.LayerRange{From: 7, To: math.MaxInt32}),
		Order:             math.MaxInt32 - 1,
		KeepDefaultCamera: true,
		ClaimLayers:       true,
	}
	if camera.Camera != want {
		t.Errorf("ui's camera is %+v, want %+v", camera.Camera, want)
	}
	if visible := (m.Rect{Width: 320, Height: 240}); camera.VisibleRect != visible || camera.Scale != (m.Vec2{X: 1, Y: 1}) {
		t.Errorf("ui's camera shows %+v at %v pixels a unit, want %+v at one", camera.VisibleRect, camera.Scale, visible)
	}
	shapes := shapesOf(camera)
	wantShape := canvas.Shape{Kind: canvas.Fill, Rect: m.Rect{X: 30, Y: 40, Width: 100, Height: 20}, Tint: red, Layer: 7}
	if !slices.Equal(shapes, []canvas.Shape{wantShape}) {
		t.Errorf("ui's camera drew %+v, want %+v alone", shapes, wantShape)
	}
}

func TestTheDefaultCameraTakesEveryLayerFromTheLowestDrawnOnAndLeavesTheRestToCanvas(t *testing.T) {
	h := newHarness(t,
		makeDeclaringPlugin(
			// What has no visual draws on no layer: the container's is the game's.
			func(tree tree) { tree.Add(-50, tree.Overlay(declarePanel(tree, red, 10, 10).Layer(70))) },
			func(tree tree) { tree.Add(5, declarePanel(tree, green, 10, 10)) },
		),
		makeCanvasPlugin(func(list canvas.CommandList) {
			// Around the interface and between two of its layers.
			for _, layer := range []int32{4, 6, 1000} {
				list.DrawShape(canvas.Shape{Rect: m.Rect{Width: 10, Height: 10}, Tint: blue, Layer: layer})
			}
		}),
	)

	h.Step()

	cameras := lastFrame(t, h).Cameras
	if len(cameras) != 2 {
		t.Fatalf("the frame was seen through %d cameras, want canvas's default one and ui's", len(cameras))
	}
	if colors := colorsOf(cameras[0]); !slices.Equal(colors, []m.Color{blue}) {
		t.Errorf("canvas's default camera drew %v, want the game's entry below the interface", colors)
	}
	if colors := colorsOf(cameras[1]); !slices.Equal(colors, []m.Color{green, blue, red, blue}) {
		t.Errorf("ui's camera drew %v, want the interface with the game's entries above its lowest layer", colors)
	}
}

// A game's camera that names no layers leaves ui's to ui's camera, which draws after
// it however high its order.
func TestAGamesPlainCameraDoesNotDrawTheInterfaceAgainAndIsDrawnBeforeIt(t *testing.T) {
	gameCamera := canvas.Camera{Clear: true, ClearColor: blue, Order: 1 << 20}
	h := newHarness(t, makeCanvasPlugin(func(list canvas.CommandList) {
		list.SetCamera(gameCamera)
		list.DrawShape(canvas.Shape{Rect: m.Rect{Width: 10, Height: 10}, Tint: blue})
	}))
	h.Declare(func(tree tree) { tree.Add(10, declarePanel(tree, red, 10, 10)) })

	h.Step()

	cameras := lastFrame(t, h).Cameras
	if len(cameras) != 2 || cameras[0].Camera != gameCamera {
		t.Fatalf("the frame was seen through %+v, want the game's camera and then ui's", cameras)
	}
	if colors := colorsOf(cameras[0]); !slices.Equal(colors, []m.Color{blue}) {
		t.Errorf("the game's camera drew %v, want its own entry alone", colors)
	}
	if colors := colorsOf(cameras[1]); !slices.Equal(colors, []m.Color{red}) {
		t.Errorf("ui's camera drew %v, want the panel", colors)
	}
}

func TestATreeGivenACameraIsLaidOutOnWhatItShowsAndDrawnThroughItAsWritten(t *testing.T) {
	camera := canvas.Camera{
		Position: m.Vec2{X: 100, Y: 50},
		Pivot:    m.Vec2{X: -0.5, Y: -0.5},
		Zoom:     2,
		Viewport: m.Rect{X: 0.5, Width: 0.5, Height: 1},
		Layers:   canvas.MakeLayer(3),
		Order:    4,
	}
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.SetCamera(camera)
		tree.Add(3, tree.ColorPanel(ui.ColorParams{}).ID(1).Fill())
	})

	h.Step()

	// Half the window of 320 by 240 pixels, two of them to a unit.
	expectRect(t, h, 1, m.Rect{X: 100, Y: 50, Width: 80, Height: 120})
	cameras := lastFrame(t, h).Cameras
	if len(cameras) != 1 || cameras[0].Camera != camera {
		t.Fatalf("the frame was seen through %+v, want the tree's camera alone", cameras)
	}
	if shapes := shapesOf(cameras[0]); len(shapes) != 1 || shapes[0].Tint != m.White {
		t.Errorf("the camera drew %+v, want the panel, white for want of a colour", shapes)
	}
}

func TestATreeIsSeenThroughTheLastCameraItIsGivenAndOnlyForThatUpdate(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Zoom: 2})
		tree.SetCamera(canvas.Camera{Zoom: 4})
		tree.Add(0, tree.NewElement().ID(1).WidthRel(1).HeightRel(1))
	})
	h.Step()
	expectRect(t, h, 1, m.Rect{X: -40, Y: -30, Width: 80, Height: 60})

	h.Declare(func(tree tree) { tree.Add(0, tree.NewElement().ID(1).WidthRel(1).HeightRel(1)) })
	h.Step()

	expectRect(t, h, 1, m.Rect{Width: 320, Height: 240})
}

func TestTreesGivingTheSameCameraShareItAndALaterTreeIsOnTop(t *testing.T) {
	camera := canvas.Camera{Layers: canvas.MakeLayer(3)}
	h := newHarness(t, makeDeclaringPlugin(
		func(tree tree) {
			tree.SetCamera(camera)
			tree.Add(3, declarePanel(tree, red, 10, 10))
		},
		func(tree tree) {
			tree.SetCamera(camera)
			tree.Add(3, declarePanel(tree, green, 10, 10))
		},
	))
	// Registered before the plugin's tasks, so under them.
	h.Declare(func(tree tree) {
		tree.SetCamera(camera)
		tree.Add(3, declarePanel(tree, blue, 10, 10))
	})

	h.Step()

	cameras := lastFrame(t, h).Cameras
	if len(cameras) != 1 || cameras[0].Camera != camera {
		t.Fatalf("the frame was seen through %+v, want the one camera, once", cameras)
	}
	if colors := colorsOf(cameras[0]); !slices.Equal(colors, []m.Color{blue, red, green}) {
		t.Errorf("drew %v, want the trees in the order their tasks were registered", colors)
	}
}

func TestAnElementOnALayerItsTreesCameraDoesNotTakeIsNotDrawnAndReportedOnce(t *testing.T) {
	for _, test := range []struct {
		name          string
		camera        canvas.Camera
		defaultsLayer int32
	}{
		{"a camera that names its layers", canvas.Camera{Layers: canvas.MakeLayer(3)}, 100},
		{"a camera that names none, beside ui's own claiming them", canvas.Camera{}, 4},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newHarness(t, makeDeclaringPlugin(
				func(tree tree) {
					tree.SetCamera(test.camera)
					tree.Add(3, declarePanel(tree, red, 10, 10).Children(
						declarePanel(tree, green, 10, 10).Layer(1),
						// With no visual there is nothing to take.
						tree.NewElement().Layer(2),
					))
				},
				func(tree tree) { tree.Add(test.defaultsLayer, declarePanel(tree, blue, 10, 10)) },
			))
			h.ExpectReport(ui.ReportKindLayerNotTaken)

			h.Step()
			h.Step()

			if reports := h.Reports(); len(reports) != 1 || reports[0].Kind != ui.ReportKindLayerNotTaken {
				t.Errorf("reported %v, want the one layer, once", reports)
			}
			colors := frameColors(lastFrame(t, h))
			if !slices.Equal(colors, []m.Color{red, blue}) {
				t.Errorf("drew %v, want the panel on the layer taken, and the other tree's", colors)
			}
		})
	}
}

// What ui makes of which camera takes a layer is what canvas draws by.
func TestACameraThatNamesNoLayersTakesThoseNoOtherClaims(t *testing.T) {
	const ownLayer, otherLayer = 3, 8
	other := canvas.Camera{Layers: canvas.MakeLayer(otherLayer), Order: 1, ClaimLayers: true}
	claimsAll := canvas.Camera{ClaimLayers: true}
	otherClaimsAll := canvas.Camera{Order: 1, ClaimLayers: true}
	for _, test := range []struct {
		name          string
		camera, other canvas.Camera
		// colors are what each camera draws, the panel of the first tree red and of
		// the second green.
		colors     []m.Color
		isReported bool
	}{
		{"beside one claiming another layer", canvas.Camera{}, other, []m.Color{red, green}, false},
		{"claiming every layer, beside one claiming another", claimsAll, other, []m.Color{red, green}, false},
		{"beside one that names its layer and claims none", canvas.Camera{}, canvas.Camera{Layers: canvas.MakeLayers(canvas.LayerRange{From: ownLayer, To: otherLayer + 1}), Order: 1}, []m.Color{red, green, red, green}, false},
		{"beside one claiming every layer", canvas.Camera{}, otherClaimsAll, []m.Color{green}, true},
		{"each claiming every layer", claimsAll, otherClaimsAll, []m.Color{red, green, red, green}, false},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newHarness(t, makeDeclaringPlugin(
				func(tree tree) {
					tree.SetCamera(test.camera)
					tree.Add(ownLayer, declarePanel(tree, red, 10, 10))
				},
				func(tree tree) {
					tree.SetCamera(test.other)
					tree.Add(otherLayer, declarePanel(tree, green, 10, 10))
				},
			))
			if test.isReported {
				h.ExpectReport(ui.ReportKindLayerNotTaken)
			}

			h.Step()

			colors := frameColors(lastFrame(t, h))
			if !slices.Equal(colors, test.colors) || len(h.Reports()) > 0 != test.isReported {
				t.Errorf("drew %v with the reports %v, want %v, reported: %v", colors, h.Reports(), test.colors, test.isReported)
			}
		})
	}
}

// No half-open range of layers holds the last one, so ui's camera cannot take it.
func TestTheLastLayerIsTakenByNoDefaultCamera(t *testing.T) {
	h := newHarness(t)
	h.ExpectReport(ui.ReportKindLayerNotTaken)
	h.Declare(func(tree tree) { tree.Add(math.MaxInt32, declarePanel(tree, red, 10, 10)) })

	h.Step()

	if cameras := lastFrame(t, h).Cameras; len(cameras) != 0 || len(h.Reports()) != 1 {
		t.Errorf("the frame was seen through %+v with the reports %v, want no camera and the layer reported", cameras, h.Reports())
	}
}

// makeTextureMaker answers a plugin that makes texture, 64 by 32 pixels, as the first
// update reacts.
func makeTextureMaker(texture *render.Texture) kernel.Plugin {
	return testPlugin{name: "texture maker", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, inventory render.Inventory) kernel.NoResult {
			if *texture == (render.Texture{}) {
				*texture = inventory.MakeTexture[byte](render.TextureDescriptor{Label: "screen", Width: 64, Height: 32, Format: render.TextureFormatRGBA8UnormSrgb}, nil)
			}
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}}
}

func TestATreeOnATextureIsLaidOutOnAllOfIt(t *testing.T) {
	var texture render.Texture
	h := newHarness(t, makeTextureMaker(&texture))
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Texture: texture, Pivot: m.Vec2{X: -0.5, Y: -0.5}})
		tree.Add(0, tree.ColorPanel(ui.ColorParams{Color: red}).ID(1).Fill())
	})

	h.Step()

	expectRect(t, h, 1, m.Rect{Width: 64, Height: 32})
	cameras := lastFrame(t, h).Cameras
	if len(cameras) != 1 || cameras[0].TargetSize != (m.Vec2i{X: 64, Y: 32}) || len(shapesOf(cameras[0])) != 1 {
		t.Errorf("the frame was seen through %+v, want the panel in the texture", cameras)
	}
}

func TestACameraTurnedOrOfUnevenScalesIsReportedOnceAndItsTreeLaidOutInFloatingPoint(t *testing.T) {
	for _, test := range []struct {
		name   string
		camera canvas.Camera
	}{
		{"turned", canvas.Camera{Rotation: 0.5}},
		{"mirrored", canvas.Camera{Zoom: -1}},
		{"stretched", canvas.Camera{Pivot: m.Vec2{X: -0.5, Y: -0.5}, Size: m.Vec2{X: 320, Y: 120}, Fit: canvas.FitStretch}},
	} {
		t.Run(test.name, func(t *testing.T) {
			size := m.Vec2{X: 10.3, Y: 10.3}
			// Two trees share the camera.
			h := newHarness(t, makeDeclaringPlugin(func(tree tree) {
				tree.SetCamera(test.camera)
				tree.Add(0, declarePanel(tree, green, size.X, size.Y).ID(2))
			}))
			h.ExpectReport(ui.ReportKindCameraUneven)
			h.Declare(func(tree tree) {
				tree.SetCamera(test.camera)
				panel := declarePanel(tree, red, size.X, size.Y).ID(1)
				// Measure goes by the same pixels.
				if measured := tree.Measure(panel, m.Vec2{X: 100, Y: 100}); measured != size {
					t.Errorf("measured %v, want %v", measured, size)
				}
				tree.Add(0, panel)
			})

			h.Step()
			h.Step()

			if reports := h.Reports(); len(reports) != 1 || reports[0].Kind != ui.ReportKindCameraUneven {
				t.Errorf("reported %v, want the camera, once", reports)
			}
			for id := gameID(1); id <= 2; id++ {
				if rect, _ := h.Rect(id); rect.Size() != size {
					t.Errorf("panel %d is %v, want %v, on no whole pixels", id, rect.Size(), size)
				}
			}
		})
	}
}

func TestAnEvenStretchIsNotReported(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		// 25 pixels to a unit on X, and on Y 25 but for arithmetic.
		tree.SetCamera(canvas.Camera{Size: m.Vec2{X: 320.0 / 25, Y: 240.0 / 25}, Fit: canvas.FitStretch})
		tree.Add(0, declarePanel(tree, red, 1, 1).ID(1))
	})

	h.Step()

	if _, found := h.Rect(1); !found {
		t.Error("the panel was not laid out")
	}
}

func TestPlacesAreWholePixelsOfTheCamerasTarget(t *testing.T) {
	topLeft := m.Vec2{X: -0.5, Y: -0.5}
	for _, test := range []struct {
		name   string
		config *ui.Config
		want   m.Vec2
	}{
		{"by default", nil, m.Vec2{X: 8, Y: 8}},
		{"with floating point positions", &ui.Config{FloatingPointPosition: true}, m.Vec2{X: 7.5, Y: 7.5}},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := uitest.NewHarness[gameID](t)
			h.Spawn(nil, nil, test.config)
			h.OpenWindow(windowSize)
			h.Declare(func(tree tree) {
				tree.SetCamera(canvas.Camera{Pivot: topLeft, Zoom: 1.5})
				panel := declarePanel(tree, red, 5, 5).ID(1)
				if size := tree.Measure(panel, m.Vec2{X: 100, Y: 100}); size != test.want.DivS(1.5) {
					t.Errorf("measured %v, want %v pixels", size, test.want)
				}
				tree.Add(0, panel)
			})

			h.Step()

			if rect, _ := h.Rect(1); rect.Size() != test.want.DivS(1.5) {
				t.Errorf("the panel is %v, want %v pixels", rect.Size().MulS(1.5), test.want)
			}
		})
	}
}

func TestBetweenUpdatesMeasureGoesByThePixelsOfTheLastLayout(t *testing.T) {
	var measured m.Vec2
	h := newHarness(t, testPlugin{name: "game", init: func(configurator *kernel.Configurator) {
		// The one task, with one tree, declares and then measures off the next
		// update's ReactEvent.
		task := configurator.RegisterTask1(func(_ *kernel.Kernel, isDeclaring bool, tree tree) kernel.NoResult {
			if !isDeclaring {
				measured = tree.Measure(declarePanel(tree, red, 5, 5), m.Vec2{X: 100, Y: 100})
			} else {
				tree.SetCamera(canvas.Camera{Zoom: 1.5})
			}
			return kernel.NoResult{}
		})
		joinReacting(configurator, task, false)
		joinDeclaring(configurator, task, true)
	}})

	h.Step()
	h.Step()

	if want := (m.Vec2{X: 8, Y: 8}).DivS(1.5); measured != want {
		t.Errorf("measured %v pixels, want 8 by 8", measured.MulS(1.5))
	}
}

// countingVisual counts how often it is drawn, in the count its params point to.
type countingVisual struct{}

func (countingVisual) DefaultSize(ui.Measurer, *int) m.Vec2 { return m.Vec2{X: 10, Y: 10} }

func (countingVisual) Draw(_ canvas.CommandList, _ ui.DrawnElement, drawCount *int) { *drawCount++ }

func TestWithNoWindowOrOneOfNoSizeDeclaringAndLayingOutGoOnAndNothingIsDrawn(t *testing.T) {
	for _, test := range []struct {
		name string
		open func(h *uitest.Harness[gameID])
	}{
		{"no window", func(*uitest.Harness[gameID]) {}},
		{"a window of no size", func(h *uitest.Harness[gameID]) { h.OpenWindow(platform.Size{}) }},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := uitest.NewHarness[gameID](t)
			h.Spawn(nil, nil, nil)
			test.open(h)
			declareCount := 0
			drawCount := 0
			h.Declare(func(tree tree) {
				declareCount++
				tree.Add(0, tree.Visual(countingVisual{}, &drawCount).ID(1).ShrinkX(0).ShrinkY(0))
			})

			h.Step()
			h.Step()

			if declareCount != 2 {
				t.Errorf("%d updates declared, want both", declareCount)
			}
			expectRect(t, h, 1, m.Rect{Width: 10, Height: 10})
			if cameras := lastFrame(t, h).Cameras; len(cameras) != 0 || drawCount != 0 {
				t.Errorf("the frame was seen through %+v, its panel drawn %d times, want neither", cameras, drawCount)
			}
		})
	}
}

// ui sets a camera as it is written, so a mistake in it is canvas's to report.
func TestACameraOfAWindowAndATextureBothIsCanvassReport(t *testing.T) {
	var texture render.Texture
	h := newHarness(t, makeTextureMaker(&texture))
	h.Harness.ExpectReport(canvas.ReportKindCameraTargetRefused)
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Window: window, Texture: texture, Clear: true})
		tree.Add(0, declarePanel(tree, red, 10, 10).ID(1))
	})

	h.Step()

	if reports := h.Harness.Reports(); len(reports) != 1 || reports[0].Kind != canvas.ReportKindCameraTargetRefused {
		t.Errorf("canvas reported %v, want the camera refused", reports)
	}
	if _, found := h.Rect(1); !found {
		t.Error("the tree was not laid out")
	}
}

func TestASampleCountCanvasDoesNotTakePanicsInSetCamera(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		defer func() {
			if recover() == nil {
				t.Error("a camera of 2 samples was taken")
			}
		}()
		tree.SetCamera(canvas.Camera{SampleCount: 2})
	})

	h.Step()
}

// The second window is the main one once the first has closed.
func TestTheDefaultCamerasScreenIsTheMainWindow(t *testing.T) {
	closing := false
	var first platform.Window
	closer := testPlugin{name: "closer", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
			if closing {
				manager.Get().Close(first)
			}
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}}
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil, closer)
	first = h.OpenWindow(windowSize)
	h.OpenWindow(platform.Size{Width: 100, Height: 50})
	h.Declare(func(tree tree) { tree.Add(0, tree.NewElement().ID(1).Fill()) })
	h.Step()
	expectRect(t, h, 1, m.Rect{Width: 320, Height: 240})

	closing = true
	h.Step()
	h.Step()

	expectRect(t, h, 1, m.Rect{Width: 100, Height: 50})
}
