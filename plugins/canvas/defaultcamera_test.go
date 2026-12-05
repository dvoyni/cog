package canvas_test

import (
	"math"
	"reflect"
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

func TestAFrameOfFillsReachesRenderAsOneListAtOrderZeroOfOnePassAndOneInstancedDraw(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, listBracketer{})
	window := h.OpenWindow(platform.Size{Width: 64, Height: 48})
	h.Record(func(list canvas.CommandList) {
		for index := range 3 {
			list.DrawShape(canvas.Shape{Kind: canvas.Fill, Rect: m.Rect{X: float32(index) * 8, Width: 4, Height: 4}, Tint: m.White})
		}
	})

	h.Step()

	frames := h.Frames()
	lists := slices.DeleteFunc(frames[len(frames)-1].Render.CommandLists, func(list render.InspectedCommandList) bool {
		return list.Label != "before" && list.Label != "canvas" && list.Label != "after"
	})
	var labels []string
	for _, list := range lists {
		labels = append(labels, list.Label)
	}
	if want := []string{"before", "canvas", "after"}; !slices.Equal(labels, want) {
		t.Fatalf("the frame's lists are %v, want canvas's one between orders -1 and 1: %v", labels, want)
	}
	passes := dropMipPasses(lists[1]).Passes
	if len(passes) != 1 {
		t.Fatalf("canvas's list holds %d passes, want the default camera's one", len(passes))
	}
	if want := []render.ColorTarget{{Window: window, Clear: true, ClearColor: render.Color{A: 1}}}; !reflect.DeepEqual(passes[0].ColorTargets, want) {
		t.Errorf("the default camera's pass targets %+v, want the window cleared to opaque black, %+v", passes[0].ColorTargets, want)
	}
	draws := passes[0].Draws
	if len(draws) != 1 {
		t.Fatalf("the default camera's pass holds %d draws, want one for the three fills", len(draws))
	}
	if draws[0].VertexCount != 6 || draws[0].InstanceCount != 3 || draws[0].FirstInstance != 0 {
		t.Errorf("the draw is of %d vertices, %d instances from instance %d, want 6 vertices, 3 instances from 0", draws[0].VertexCount, draws[0].InstanceCount, draws[0].FirstInstance)
	}
}

// newLayersHarness answers a harness spawned with plugins and a window of
// 64×48 points, for frames of cameras that take layers from one another.
func newLayersHarness(t *testing.T, plugins ...kernel.Plugin) *canvastest.Harness {
	t.Helper()
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, plugins...)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	return h
}

// drawLayersFrame draws one frame of cameras and a fill in each of
// layers on h, and answers the cameras it was seen through, as inspected.
func drawLayersFrame(h *canvastest.Harness, layers []int32, cameras ...canvas.Camera) []canvas.InspectedCamera {
	h.Record(func(list canvas.CommandList) {
		for _, camera := range cameras {
			list.SetCamera(camera)
		}
		for _, layer := range layers {
			list.DrawShape(canvas.Shape{Rect: m.Rect{Width: 4, Height: 4}, Tint: m.White, Layer: layer})
		}
	})

	h.Step()

	frames := h.Frames()
	return frames[len(frames)-1].Cameras
}

// findDrawnLayers answers the layers of the entries camera drew, in the
// order drawn.
func findDrawnLayers(camera canvas.InspectedCamera) []int32 {
	var layers []int32
	for _, entry := range findDrawnEntries(canvas.Inspection{Cameras: []canvas.InspectedCamera{camera}}) {
		layers = append(layers, entry.Layer)
	}
	return layers
}

// expectCameras fails t unless the frame was seen through as many cameras as
// layers, each drawing its layers and culling nothing, and the one at
// defaultIndex is the default camera, cleared to opaque black, none of them
// for a defaultIndex of -1.
func expectCameras(t *testing.T, cameras []canvas.InspectedCamera, defaultIndex int, layers ...[]int32) {
	t.Helper()
	if len(cameras) != len(layers) {
		t.Fatalf("the frame was seen through %d cameras, want %d: %+v", len(cameras), len(layers), cameras)
	}
	defaultCamera := canvas.Camera{Clear: true, ClearColor: m.Color{A: 1}}
	for index, camera := range cameras {
		if isDefault := camera.Camera == defaultCamera; isDefault != (index == defaultIndex) {
			t.Errorf("camera %d is the default camera: %v, want %v: %+v", index, isDefault, index == defaultIndex, camera.Camera)
		}
		if got := findDrawnLayers(camera); !slices.Equal(got, layers[index]) {
			t.Errorf("camera %d drew the layers %v, want %v", index, got, layers[index])
		}
		if len(camera.Culled) != 0 {
			t.Errorf("camera %d culled %+v, want nothing: the layers another camera takes are not its own", index, camera.Culled)
		}
	}
}

func TestWhereEveryCameraSetKeepsTheDefaultCameraItDrawsTheLayersNoneOfThemTake(t *testing.T) {
	ui := canvas.Camera{Layers: canvas.MakeLayer(10), KeepDefaultCamera: true}

	cameras := drawLayersFrame(newLayersHarness(t), []int32{10, 0, 11}, ui)

	expectCameras(t, cameras, 0, []int32{0, 11}, []int32{10})
}

func TestTheDefaultCameraKeptDrawsWhatNoRangeOfAnyCameraHoldsTheLastLayerAmongIt(t *testing.T) {
	// Two cameras take 1, 2 to 4 and 3 to 6 between them, out of order and
	// overlapping, leaving the layers below, 5's neighbours 0 and 6, and
	// math.MaxInt32, which no half-open range holds.
	first := canvas.Camera{Layers: canvas.MakeLayers(canvas.LayerRange{From: 3, To: 6}, canvas.LayerRange{From: 1, To: 2}), KeepDefaultCamera: true}
	second := canvas.Camera{Layers: canvas.MakeLayers(canvas.LayerRange{From: 2, To: 4}), KeepDefaultCamera: true}

	cameras := drawLayersFrame(newLayersHarness(t), []int32{math.MaxInt32, 6, 5, 4, 3, 2, 1, 0, math.MinInt32}, first, second)

	expectCameras(t, cameras, 0, []int32{math.MinInt32, 0, 6, math.MaxInt32}, []int32{1, 3, 4, 5}, []int32{2, 3})
}

func TestACameraWithoutKeepDefaultCameraDropsTheDefaultCameraHoweverManyKeepIt(t *testing.T) {
	kept := canvas.Camera{Layers: canvas.MakeLayer(10), KeepDefaultCamera: true}
	plain := canvas.Camera{Layers: canvas.MakeLayer(11)}

	cameras := drawLayersFrame(newLayersHarness(t), []int32{0, 10, 11}, kept, plain)

	expectCameras(t, cameras, -1, []int32{10}, []int32{11})
}

func TestLayersTakenFromTheDefaultCameraInOneFrameAreGivenBackInTheNext(t *testing.T) {
	h := newLayersHarness(t)

	first := drawLayersFrame(h, []int32{0, 10, 11}, canvas.Camera{Layers: canvas.MakeLayer(10), KeepDefaultCamera: true})
	second := drawLayersFrame(h, []int32{0, 10, 11}, canvas.Camera{Layers: canvas.MakeLayer(11), KeepDefaultCamera: true})

	expectCameras(t, first, 0, []int32{0, 11}, []int32{10})
	expectCameras(t, second, 0, []int32{0, 10}, []int32{11})
}

func TestACameraOfEveryLayerLeavesTheDefaultCameraItKeepsNoneToDrawOnlyToClear(t *testing.T) {
	everything := canvas.Camera{KeepDefaultCamera: true}

	cameras := drawLayersFrame(newLayersHarness(t), []int32{0, 10}, everything)

	expectCameras(t, cameras, 0, nil, []int32{0, 10})
}

func TestAFrameOfNoEntriesIsNotSeenThroughTheDefaultCameraItsCamerasKeep(t *testing.T) {
	clearing := canvas.Camera{Clear: true, KeepDefaultCamera: true}

	cameras := drawLayersFrame(newLayersHarness(t), nil, clearing)

	expectCameras(t, cameras, -1, nil)
}

func TestTheDefaultCameraKeptDrawsAtOrderZeroBeforeTheWindowsCamerasOfThatOrder(t *testing.T) {
	// Cameras of layers 1 to 3 set in the order 3, 1, 2: layer 1's at order
	// -1, layer 2's and 3's at order 0, none clearing. The default camera,
	// at order 0, clears over what the one at order -1 drew into the window,
	// which render reports.
	lower := canvas.Camera{Layers: canvas.MakeLayer(1), Order: -1, KeepDefaultCamera: true}
	level := canvas.Camera{Layers: canvas.MakeLayer(2), KeepDefaultCamera: true}
	above := canvas.Camera{Layers: canvas.MakeLayer(3), Order: 1, KeepDefaultCamera: true}
	h := newLayersHarness(t)
	h.Harness.ExpectReport(render.ReportKindClearAfterDraw)

	cameras := drawLayersFrame(h, []int32{0, 1, 2, 3}, above, lower, level)

	expectCameras(t, cameras, 1, []int32{1}, []int32{0}, []int32{2}, []int32{3})
}

func TestAFillShowsItsTintPremultipliedAndEncodedAsSRGBInTheWindowThroughTheDefaultCamera(t *testing.T) {
	// The default camera centres the world's origin in the window, a world
	// unit to a point and y down: the opaque fill covers the centre, the
	// translucent one, recorded before it but drawn after it, a layer up,
	// most of the top-left quarter and the opaque fill's top-left corner,
	// and nothing the bottom half.
	probes := []probe{
		{"the opaque fill's middle", m.Vec2{}, greenShown},
		{"the translucent fill's middle", m.Vec2{X: -80, Y: -60}, translucentOverBlack},
		// 0.6 of the encoded (255, 85, 0) over 0.4 of the opaque fill.
		{"the overlap", m.Vec2{X: -12, Y: -12}, translucentOverGreen},
		{"the bottom left", m.Vec2{X: -80, Y: 60}, opaqueBlack},
		{"the bottom right", m.Vec2{X: 80, Y: 60}, opaqueBlack},
	}

	// Each fill is drawn clipped to each region a probe lies in.
	regions := findProbeRegions(probes)
	picture := captureDrawing(t, func(list canvas.CommandList) {
		for _, region := range regions {
			list.DrawShape(canvas.Shape{Kind: canvas.Fill, Rect: m.Rect{X: -150, Y: -110, Width: 145, Height: 105}, Tint: translucentOrange, Layer: 1, Clip: region})
			list.DrawShape(canvas.Shape{Kind: canvas.Fill, Rect: m.Rect{X: -20, Y: -20, Width: 40, Height: 40}, Tint: green, Clip: region})
		}
	})

	picture.expect(t, probes)
}
