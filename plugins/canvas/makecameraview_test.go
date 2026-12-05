package canvas_test

import (
	"math"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/platform"
)

func TestACameraViewMadeBeforeAFrameSeesWhatTheFrameThenDraws(t *testing.T) {
	// A turned and zoomed camera, a pixel-perfect one inscribed into part of
	// the window, and a stretched one, into a window of 401×300 points. With
	// no entry and no clear they draw nothing, and are inspected all the same.
	cameras := []canvas.Camera{
		{Position: m.Vec2{X: 10, Y: -5}, Rotation: 0.5, Zoom: 1.5},
		{Position: m.Vec2{X: 0.3}, Viewport: m.Rect{X: 0.5, Width: 0.5, Height: 1}, Size: m.Vec2{X: 64, Y: 64}, Fit: canvas.FitInscribe, PixelPerfect: true},
		{Size: m.Vec2{X: 100, Y: 100}, Fit: canvas.FitStretch},
	}
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil)
	h.OpenWindow(platform.Size{Width: 401, Height: 300})
	var views []canvas.CameraView
	for _, camera := range cameras {
		view, ok := canvas.MakeCameraView(camera, m.Vec2i{X: 401, Y: 300}, 1)
		if !ok {
			t.Fatalf("the camera %+v has no view", camera)
		}
		views = append(views, view)
	}
	h.Record(func(list canvas.CommandList) {
		for _, camera := range cameras {
			list.SetCamera(camera)
		}
	})

	h.Step()

	frames := h.Frames()
	drawn := frames[len(frames)-1].Cameras
	if len(drawn) != len(cameras) {
		t.Fatalf("the frame was seen through %d cameras, want %d", len(drawn), len(cameras))
	}
	for index, view := range views {
		if got, want := view.VisibleRect(), drawn[index].VisibleRect; got != want {
			t.Errorf("camera %d's view sees %+v, want what it drew seeing, %+v", index, got, want)
		}
		if got, want := view.PixelsPerUnit(), drawn[index].Scale; got != want {
			t.Errorf("camera %d's view draws %v pixels a unit, want what it drew at, %v", index, got, want)
		}
	}
}

func TestACameraViewOfACameraNamingBothAWindowAndATextureIsRefused(t *testing.T) {
	h := canvastest.NewHarness(t)
	target := &textureCamera{descriptor: minimapDescriptor}
	h.Spawn(nil, nil, target)
	window := h.OpenWindow(platform.Size{Width: 64, Height: 48})
	// The texture is made as the first frame is recorded.
	h.Step()

	_, ok := canvas.MakeCameraView(canvas.Camera{Window: window, Texture: target.madeTexture()}, m.Vec2i{X: 64, Y: 48}, 1)

	if ok {
		t.Error("a camera naming a window and a texture has a view, want none, as it draws nothing")
	}
}

func TestAnEntryShowsWhereItsCamerasViewSaysItDoes(t *testing.T) {
	// A camera into the middle half of the window's right half, turned a
	// quarter and zoomed twice about (100, 50), cleared to green, and a
	// white fill 20×10 units about that point. Each edge is probed a unit,
	// two points, either side, where the view puts those points of the
	// world.
	camera := canvas.Camera{Position: m.Vec2{X: 100, Y: 50}, Zoom: 2, Rotation: math.Pi / 2, Viewport: m.Rect{X: 0.5, Y: 0.25, Width: 0.5, Height: 0.5}, Clear: true, ClearColor: green}

	picture := captureDrawing(t, func(list canvas.CommandList) {
		list.SetCamera(camera)
		list.DrawShape(canvas.Shape{Rect: m.Rect{X: 90, Y: 45, Width: 20, Height: 10}, Tint: m.White})
	})

	size := picture.picture.Bounds().Size()
	view, ok := canvas.MakeCameraView(camera, m.Vec2i{X: size.X, Y: size.Y}, picture.pixelsPerPoint)
	if !ok {
		t.Fatal("the camera has no view")
	}
	// findShownPoint answers where the view shows point of the world, as a probe
	// reads the picture: about the window's centre.
	findShownPoint := func(point m.Vec2) m.Vec2 {
		screen, inside := view.WorldToScreen(point)
		if !inside {
			t.Errorf("the view shows %v outside its viewport, at %v", point, screen)
		}
		return screen.Sub(m.Vec2{X: pictureWidth / 2, Y: pictureHeight / 2})
	}
	picture.expect(t, []probe{
		{"inside the fill's left edge", findShownPoint(m.Vec2{X: 91, Y: 50}), opaqueWhite},
		{"outside its left edge", findShownPoint(m.Vec2{X: 89, Y: 50}), greenShown},
		{"inside its right edge", findShownPoint(m.Vec2{X: 109, Y: 50}), opaqueWhite},
		{"outside its right edge", findShownPoint(m.Vec2{X: 111, Y: 50}), greenShown},
		{"inside its top edge", findShownPoint(m.Vec2{X: 100, Y: 46}), opaqueWhite},
		{"outside its top edge", findShownPoint(m.Vec2{X: 100, Y: 44}), greenShown},
		{"inside its bottom edge", findShownPoint(m.Vec2{X: 100, Y: 54}), opaqueWhite},
		{"outside its bottom edge", findShownPoint(m.Vec2{X: 100, Y: 56}), greenShown},
	})
}
