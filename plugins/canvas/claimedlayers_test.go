package canvas_test

import (
	"math"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/render"
)

func TestACameraThatNamesNoLayersDrawsThoseNoCameraClaimsTheLastLayerAmongThem(t *testing.T) {
	// Two cameras claim 1, 2 to 4 and 3 to 6 between them, out of order and
	// overlapping, set on either side of the plain one, of an empty range,
	// which draws the rest, math.MaxInt32 among it, which no half-open range
	// holds.
	first := canvas.Camera{Layers: canvas.MakeLayers(canvas.LayerRange{From: 3, To: 6}, canvas.LayerRange{From: 1, To: 2}), ClaimLayers: true}
	second := canvas.Camera{Layers: canvas.MakeLayers(canvas.LayerRange{From: 2, To: 4}), ClaimLayers: true}
	plain := canvas.Camera{Layers: canvas.MakeLayers(canvas.LayerRange{From: 2, To: 2})}

	cameras := drawLayersFrame(newLayersHarness(t), []int32{math.MaxInt32, 6, 5, 4, 3, 2, 1, 0, math.MinInt32}, first, plain, second)

	expectCameras(t, cameras, -1, []int32{1, 3, 4, 5}, []int32{math.MinInt32, 0, 6, math.MaxInt32}, []int32{2, 3})
}

func TestTakesLayerAnswersTheLayersACameraDrawsBesideTheOthers(t *testing.T) {
	claiming := canvas.Camera{Layers: canvas.MakeLayers(canvas.LayerRange{From: 10, To: 12}), ClaimLayers: true}
	alsoClaiming := canvas.Camera{Layers: canvas.MakeLayer(11), ClaimLayers: true}
	naming := canvas.Camera{Layers: canvas.MakeLayers(canvas.LayerRange{From: 0, To: 11})}
	everything := canvas.Camera{ClaimLayers: true}
	layers := []int32{math.MinInt32, 0, 10, 11, 12, math.MaxInt32}
	for _, frame := range []struct {
		name    string
		cameras []canvas.Camera
	}{
		{"one naming none beside one claiming", []canvas.Camera{{}, claiming}},
		{"one naming its layers beside two claiming them", []canvas.Camera{claiming, naming, alsoClaiming}},
		{"one claiming every layer beside one naming none and one claiming by name", []canvas.Camera{{}, everything, claiming}},
		{"two claiming every layer", []canvas.Camera{everything, everything}},
		{"one naming none beside one naming its layers and claiming none", []canvas.Camera{{}, naming}},
	} {
		t.Run(frame.name, func(t *testing.T) {
			inspected := drawLayersFrame(newLayersHarness(t), layers, frame.cameras...)

			if len(inspected) != len(frame.cameras) {
				t.Fatalf("the frame was seen through %d cameras, want %d: %+v", len(inspected), len(frame.cameras), inspected)
			}
			for index := range frame.cameras {
				drawn := findDrawnLayers(inspected[index])
				for _, layer := range layers {
					if takes, draws := frame.cameras[index].TakesLayer(layer, frame.cameras), slices.Contains(drawn, layer); takes != draws {
						t.Errorf("camera %d takes layer %d: %v, but drew it: %v", index, layer, takes, draws)
					}
				}
			}
		})
	}
}

func TestACameraThatNamesItsLayersDrawsThemWhoeverClaimsThem(t *testing.T) {
	claiming := canvas.Camera{Layers: canvas.MakeLayers(canvas.LayerRange{From: 10, To: 12}), ClaimLayers: true}
	naming := canvas.Camera{Layers: canvas.MakeLayers(canvas.LayerRange{From: 0, To: 11})}
	alsoClaiming := canvas.Camera{Layers: canvas.MakeLayer(11), ClaimLayers: true}

	cameras := drawLayersFrame(newLayersHarness(t), []int32{0, 10, 11}, claiming, naming, alsoClaiming)

	expectCameras(t, cameras, -1, []int32{10, 11}, []int32{0, 10}, []int32{11})
}

func TestACameraClaimingItsLayersThatDoesNotDrawClaimsThem(t *testing.T) {
	// The claiming camera's viewport lies wholly left of the window, so it is
	// skipped.
	skipped := canvas.Camera{Layers: canvas.MakeLayer(10), Viewport: m.Rect{X: -1, Width: 0.5, Height: 1}, ClaimLayers: true}

	cameras := drawLayersFrame(newLayersHarness(t), []int32{0, 10}, skipped, canvas.Camera{})

	expectCameras(t, cameras, -1, []int32{0})
}

func TestLayersAreClaimedWhateverTheTargets(t *testing.T) {
	// A camera into a texture draws before one into the window.
	claiming := canvas.Camera{Layers: canvas.MakeLayer(10), ClaimLayers: true}
	for _, target := range []struct {
		name                        string
		textureCamera, windowCamera canvas.Camera
		textureLayers, windowLayers []int32
	}{
		{"into a texture, from one into the window", claiming, canvas.Camera{}, []int32{10}, []int32{0, 11}},
		{"into the window, from one into a texture", canvas.Camera{}, claiming, []int32{0, 11}, []int32{10}},
	} {
		t.Run(target.name, func(t *testing.T) {
			plugin := &textureCamera{
				descriptor: render.TextureDescriptor{Label: "claimed layers", Width: 64, Height: 48, Format: render.TextureFormatRGBA8UnormSrgb},
				camera:     target.textureCamera,
			}

			cameras := drawLayersFrame(newLayersHarness(t, plugin), []int32{0, 10, 11}, target.windowCamera)

			expectCameras(t, cameras, -1, target.textureLayers, target.windowLayers)
		})
	}
}

func TestACameraClaimingThatNamesNoLayersClaimsEveryLayer(t *testing.T) {
	for _, claiming := range []struct {
		name   string
		layers [4]canvas.LayerRange
	}{
		{"four zero ranges", [4]canvas.LayerRange{}},
		{"an empty range", canvas.MakeLayers(canvas.LayerRange{From: 2, To: 2})},
	} {
		t.Run(claiming.name, func(t *testing.T) {
			everything := canvas.Camera{Layers: claiming.layers, ClaimLayers: true}

			cameras := drawLayersFrame(newLayersHarness(t), []int32{0, 10, math.MaxInt32}, canvas.Camera{}, everything, canvas.Camera{Layers: canvas.MakeLayer(10)})

			expectCameras(t, cameras, -1, nil, []int32{0, 10, math.MaxInt32}, []int32{10})
		})
	}
}

func TestCamerasClaimingThatNameNoLayersLeaveThoseAnotherClaimsByNameAndEachDrawTheRest(t *testing.T) {
	naming := canvas.Camera{Layers: canvas.MakeLayer(10), ClaimLayers: true}
	everything := canvas.Camera{ClaimLayers: true}

	cameras := drawLayersFrame(newLayersHarness(t), []int32{0, 10, 11}, everything, naming, everything)

	expectCameras(t, cameras, -1, []int32{0, 11}, []int32{10}, []int32{0, 11})
}

func TestTheDefaultCameraKeptDrawsTheLayersNoCameraTakesClaimedOrNot(t *testing.T) {
	claiming := canvas.Camera{Layers: canvas.MakeLayer(10), ClaimLayers: true, KeepDefaultCamera: true}
	taking := canvas.Camera{Layers: canvas.MakeLayer(11), KeepDefaultCamera: true}

	cameras := drawLayersFrame(newLayersHarness(t), []int32{0, 10, 11, 12}, claiming, taking)

	expectCameras(t, cameras, 0, []int32{0, 12}, []int32{10}, []int32{11})
}

func TestACameraThatNamesNoLayersLeavesTheDefaultCameraItKeepsNoneBesideOneThatClaims(t *testing.T) {
	claiming := canvas.Camera{Layers: canvas.MakeLayer(10), ClaimLayers: true, KeepDefaultCamera: true}
	plain := canvas.Camera{KeepDefaultCamera: true}

	cameras := drawLayersFrame(newLayersHarness(t), []int32{0, 10}, claiming, plain)

	expectCameras(t, cameras, 0, nil, []int32{10}, []int32{0})
}

func TestACameraClaimingItsLayersWithoutKeepDefaultCameraDropsTheDefaultCamera(t *testing.T) {
	claiming := canvas.Camera{Layers: canvas.MakeLayer(10), ClaimLayers: true}

	cameras := drawLayersFrame(newLayersHarness(t), []int32{0, 10}, claiming)

	expectCameras(t, cameras, -1, []int32{10})
}

func TestLayersClaimedInOneFrameAreGivenBackInTheNext(t *testing.T) {
	h := newLayersHarness(t)

	first := drawLayersFrame(h, []int32{0, 10, 11}, canvas.Camera{}, canvas.Camera{Layers: canvas.MakeLayer(10), ClaimLayers: true})
	second := drawLayersFrame(h, []int32{0, 10, 11}, canvas.Camera{}, canvas.Camera{Layers: canvas.MakeLayer(11), ClaimLayers: true})
	third := drawLayersFrame(h, []int32{0, 10, 11}, canvas.Camera{})

	expectCameras(t, first, -1, []int32{0, 11}, []int32{10})
	expectCameras(t, second, -1, []int32{0, 10}, []int32{11})
	expectCameras(t, third, -1, []int32{0, 10, 11})
}

func TestAnInspectedCameraIsAsSetAndItsTextSaysWhatItClaims(t *testing.T) {
	h := newLayersHarness(t)
	claiming := canvas.Camera{Layers: canvas.MakeLayer(10), ClaimLayers: true}
	everything := canvas.Camera{ClaimLayers: true}

	cameras := drawLayersFrame(h, []int32{0, 10}, canvas.Camera{}, claiming, everything)

	if len(cameras) != 3 || cameras[0].Camera != (canvas.Camera{}) || cameras[1].Camera != claiming || cameras[2].Camera != everything {
		t.Errorf("the frame's cameras are inspected as %+v, want each as set", cameras)
	}
	frames := h.Frames()
	text := frames[len(frames)-1].String()
	for _, line := range []string{"    claims its layers\n", "    claims every layer\n"} {
		if count := strings.Count(text, line); count != 1 {
			t.Errorf("the inspection's text says %q %d times, want once:\n%s", line, count, text)
		}
	}
}
