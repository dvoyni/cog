package canvas_test

import (
	"image/color"
	"math"
	"slices"
	"testing"
	"testing/fstest"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

func TestCamerasOfAdjoiningViewportsEachClearOnlyTheirOwn(t *testing.T) {
	// Four cameras' viewports, a quarter of the window wide and tall each,
	// make a block about its centre, set in the order top left, top right,
	// bottom right, bottom left, so the top row's left one is set first and
	// the bottom row's right one: each clears its viewport, green or orange,
	// its neighbours apart, and draws its own layer's white fill, a left
	// one's 20 units left of its viewport's centre and a right one's 20
	// right. A camera clearing past its viewport would wipe the fills and
	// clears of those set before it, and one drawing its row neighbour's
	// layer would show its fill too.
	viewports := []struct {
		name   string
		camera canvas.Camera
		// centre is the viewport's centre, in the window's points from its
		// centre; side is -1 for a left viewport and 1 for a right one.
		centre m.Vec2
		side   float32
		shown  color.NRGBA
	}{
		{"the top left viewport", canvas.Camera{Layers: canvas.MakeLayer(0), Viewport: m.Rect{X: 0.25, Y: 0.25, Width: 0.25, Height: 0.25}, Clear: true, ClearColor: green}, m.Vec2{X: -40, Y: -30}, -1, greenShown},
		{"the top right viewport", canvas.Camera{Layers: canvas.MakeLayer(1), Viewport: m.Rect{X: 0.5, Y: 0.25, Width: 0.25, Height: 0.25}, Clear: true, ClearColor: orange}, m.Vec2{X: 40, Y: -30}, 1, orangeShown},
		{"the bottom right viewport", canvas.Camera{Layers: canvas.MakeLayer(2), Viewport: m.Rect{X: 0.5, Y: 0.5, Width: 0.25, Height: 0.25}, Clear: true, ClearColor: green}, m.Vec2{X: 40, Y: 30}, 1, greenShown},
		{"the bottom left viewport", canvas.Camera{Layers: canvas.MakeLayer(3), Viewport: m.Rect{X: 0.25, Y: 0.5, Width: 0.25, Height: 0.25}, Clear: true, ClearColor: orange}, m.Vec2{X: -40, Y: 30}, -1, orangeShown},
	}
	picture := captureDrawing(t, func(list canvas.CommandList) {
		for _, viewport := range viewports {
			list.SetCamera(viewport.camera)
		}
		for _, viewport := range viewports {
			list.DrawShape(canvas.Shape{Rect: m.Rect{X: 20*viewport.side - 5, Y: -5, Width: 10, Height: 10}, Tint: m.White, Layer: viewport.camera.Layers[0].From})
		}
	})

	// The probes are in the window's points from its centre: a viewport's
	// outer corner, and its pixels by the block's middle lines.
	for _, viewport := range viewports {
		up := float32(1)
		if viewport.centre.Y < 0 {
			up = -1
		}
		picture.expect(t, []probe{
			{viewport.name + "'s fill", viewport.centre.Add(m.Vec2{X: 20 * viewport.side}), opaqueWhite},
			{viewport.name + " where its neighbour's layer would show", viewport.centre.Add(m.Vec2{X: -20 * viewport.side}), viewport.shown},
			{viewport.name + "'s corner", m.Vec2{X: 78 * viewport.side, Y: 58 * up}, viewport.shown},
			{viewport.name + " by the vertical middle", m.Vec2{X: 2 * viewport.side, Y: 50 * up}, viewport.shown},
			{viewport.name + " by the horizontal middle", m.Vec2{X: 70 * viewport.side, Y: 2 * up}, viewport.shown},
		})
	}
}

func TestAnInscribedCamerasBarsShowItsClearColourAndItsEntriesDrawOnlyBetweenThem(t *testing.T) {
	// A logical size 100 units square inscribed: into the whole window of
	// 320×240 points, 240 points square between bars 40 wide left and right,
	// the viewport cleared green by the pass's load, its layer's white band
	// reaching across it far past the logical size; and, by a camera set
	// after it, into a viewport of 80×120 points at the window's left edge,
	// 80 points square between bars 20 tall above and below, cleared orange
	// by a clear drawn over the first camera's picture, its layer's band
	// reaching down it. The probes are in the window's points from its
	// centre, the whole window's in its right half.
	picture := captureDrawing(t, func(list canvas.CommandList) {
		list.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(0), Size: m.Vec2{X: 100, Y: 100}, Fit: canvas.FitInscribe, Clear: true, ClearColor: green})
		list.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(1), Viewport: m.Rect{Y: 0.25, Width: 0.25, Height: 0.5}, Size: m.Vec2{X: 100, Y: 100}, Fit: canvas.FitInscribe, Clear: true, ClearColor: orange})
		list.DrawShape(canvas.Shape{Rect: m.Rect{X: -1000, Y: -10, Width: 2000, Height: 20}, Tint: m.White})
		list.DrawShape(canvas.Shape{Rect: m.Rect{X: -10, Y: -1000, Width: 20, Height: 2000}, Tint: m.White, Layer: 1})
	})

	picture.expect(t, []probe{
		{"the whole window's band", m.Vec2{X: 40}, opaqueWhite},
		{"the whole window's band by the right bar", m.Vec2{X: 118}, opaqueWhite},
		{"the right bar by the band", m.Vec2{X: 122}, greenShown},
		{"the right bar across the band", m.Vec2{X: 150}, greenShown},
		{"the right bar below the band", m.Vec2{X: 150, Y: 100}, greenShown},
		{"the top bar", m.Vec2{X: -150, Y: -55}, orangeShown},
		{"the top bar across the left viewport's band", m.Vec2{X: -120, Y: -55}, orangeShown},
		{"the top bar by the band", m.Vec2{X: -120, Y: -42}, orangeShown},
		{"the left viewport's band by the top bar", m.Vec2{X: -120, Y: -38}, opaqueWhite},
		{"the left viewport's middle", m.Vec2{X: -120}, opaqueWhite},
		{"the left viewport's band by the bottom bar", m.Vec2{X: -120, Y: 38}, opaqueWhite},
		{"the bottom bar by the band", m.Vec2{X: -120, Y: 42}, orangeShown},
		{"the bottom bar", m.Vec2{X: -120, Y: 55}, orangeShown},
	})
}

func TestAHairlineIsOneTargetPixelWideAtTwoCameraZooms(t *testing.T) {
	// A camera at zoom 1, of the whole window cleared to black and centred
	// 80 points right of the world's origin, and one at zoom 3, of the right
	// half, set after it, each draw a hairline stroke 120 points square
	// about a centre, the window's left half's or the right half's, and two
	// hairlines 70.5 points from it, on a pixel's middle, each the same in
	// the window's points whatever the zoom: world units are points over the
	// zoom.
	halves := []struct {
		name   string
		camera canvas.Camera
		centre m.Vec2
	}{
		{"at zoom 1", canvas.Camera{Layers: canvas.MakeLayer(0), Position: m.Vec2{X: 80}, Zoom: 1, Clear: true, ClearColor: m.Color{A: 1}}, m.Vec2{X: -80}},
		{"at zoom 3", canvas.Camera{Layers: canvas.MakeLayer(1), Viewport: m.Rect{X: 0.5, Width: 0.5, Height: 1}, Zoom: 3}, m.Vec2{X: 80}},
	}
	picture := captureDrawing(t, func(list canvas.CommandList) {
		for _, half := range halves {
			list.SetCamera(half.camera)
			unit := 1 / half.camera.Zoom
			layer := half.camera.Layers[0].From
			list.DrawShape(canvas.Shape{Kind: canvas.Stroke, Rect: m.Rect{X: -60 * unit, Y: -60 * unit, Width: 120 * unit, Height: 120 * unit}, Tint: m.White, Layer: layer})
			list.DrawShape(canvas.Shape{Kind: canvas.Line, From: m.Vec2{X: -60 * unit, Y: 70.5 * unit}, To: m.Vec2{X: 60 * unit, Y: 70.5 * unit}, Tint: m.White, Layer: layer})
			list.DrawShape(canvas.Shape{Kind: canvas.Line, From: m.Vec2{X: 70.5 * unit, Y: -60 * unit}, To: m.Vec2{X: 70.5 * unit, Y: 60 * unit}, Tint: m.White, Layer: layer})
		}
	})

	for _, half := range halves {
		at := func(x, y float32) m.Vec2 { return half.centre.Add(m.Vec2{X: x, Y: y}) }
		for _, crossing := range []struct {
			name     string
			from, to m.Vec2
		}{
			{"the stroke's top side", at(0, -65), at(0, -55)},
			{"the stroke's bottom side", at(0, 55), at(0, 65)},
			{"the stroke's left side", at(-65, 0), at(-55, 0)},
			{"the stroke's right side", at(55, 0), at(65, 0)},
			{"the horizontal line", at(0, 66), at(0, 75)},
			{"the vertical line", at(66, 0), at(75, 0)},
		} {
			if lit := picture.countLit(crossing.from, crossing.to); lit != 1 {
				t.Errorf("%s, %s, is %d pixels wide from %v to %v, want 1", half.name, crossing.name, lit, crossing.from, crossing.to)
			}
		}
	}
}

func TestAPixelPerfectCamerasEntriesLandOnTheWorldUnitGridWholePixelsApart(t *testing.T) {
	// 80×60 art pixels expanded into the window of 320×240 points, four
	// points a unit, cleared to black: a fill at a fractional position, an
	// odd-sized one centred on a fractional position, and two odd-sized
	// ones centred on whole units one apart, each drawn where its first
	// corner rounds to, half up, on the world-unit grid.
	fills := []struct {
		name          string
		drawn, landed m.Rect
	}{
		{"a fill at a fractional position", m.Rect{X: 10.3, Y: -5.6, Width: 3, Height: 3}, m.Rect{X: 10, Y: -6, Width: 3, Height: 3}},
		{"an odd-sized fill centred on (-20.2, 10.3)", m.Rect{X: -20.2 - 2.5, Y: 10.3 - 2.5, Width: 5, Height: 5}, m.Rect{X: -23, Y: 8, Width: 5, Height: 5}},
		{"an odd-sized fill centred on x 20", m.Rect{X: 20 - 2.5, Y: -12, Width: 5, Height: 3}, m.Rect{X: 18, Y: -12, Width: 5, Height: 3}},
		{"an odd-sized fill centred on x 21", m.Rect{X: 21 - 2.5, Y: -7, Width: 5, Height: 3}, m.Rect{X: 19, Y: -7, Width: 5, Height: 3}},
	}
	picture := captureDrawing(t, func(list canvas.CommandList) {
		list.SetCamera(canvas.Camera{Size: m.Vec2{X: 80, Y: 60}, PixelPerfect: true, Clear: true, ClearColor: m.Color{A: 1}})
		for _, fill := range fills {
			list.DrawShape(canvas.Shape{Rect: fill.drawn, Tint: m.White})
		}
	})

	// Each edge is probed half a point either side, in the window's points
	// from its centre, four a unit.
	for _, fill := range fills {
		landed := fill.landed
		left, top := landed.X*4, landed.Y*4
		right, bottom := (landed.X+landed.Width)*4, (landed.Y+landed.Height)*4
		middle := m.Vec2{X: (left + right) / 2, Y: (top + bottom) / 2}
		picture.expect(t, []probe{
			{fill.name + ", inside its left edge", m.Vec2{X: left + 0.5, Y: middle.Y}, opaqueWhite},
			{fill.name + ", outside its left edge", m.Vec2{X: left - 0.5, Y: middle.Y}, opaqueBlack},
			{fill.name + ", inside its right edge", m.Vec2{X: right - 0.5, Y: middle.Y}, opaqueWhite},
			{fill.name + ", outside its right edge", m.Vec2{X: right + 0.5, Y: middle.Y}, opaqueBlack},
			{fill.name + ", inside its top edge", m.Vec2{X: middle.X, Y: top + 0.5}, opaqueWhite},
			{fill.name + ", outside its top edge", m.Vec2{X: middle.X, Y: top - 0.5}, opaqueBlack},
			{fill.name + ", inside its bottom edge", m.Vec2{X: middle.X, Y: bottom - 0.5}, opaqueWhite},
			{fill.name + ", outside its bottom edge", m.Vec2{X: middle.X, Y: bottom + 0.5}, opaqueBlack},
		})
	}
}

func TestAPixelPerfectCamerasStretchIsReportedOnce(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	h.ExpectReport(canvas.ReportKindPixelPerfectStretch)

	for range 3 {
		h.Record(func(list canvas.CommandList) {
			list.SetCamera(canvas.Camera{Size: m.Vec2{X: 16, Y: 16}, Fit: canvas.FitStretch, PixelPerfect: true, Clear: true})
		})
		h.Step()
	}

	if reports := h.Reports(); len(reports) != 1 || reports[0].Kind != canvas.ReportKindPixelPerfectStretch {
		t.Errorf("three frames of a pixel-perfect camera stretching reported %v, want one report of it", reports)
	}
	if frames := h.Frames(); len(frames[len(frames)-1].Cameras) != 1 {
		t.Errorf("the last frame was seen through %+v, want the camera drawn", frames[len(frames)-1].Cameras)
	}
}

func TestAClippedEntryDrawsNothingOutsideItsClipInEachOfTwoViewports(t *testing.T) {
	// A white fill far larger than the window, clipped to 40×20 units about
	// the world's origin, seen by two cameras: the whole window's, cleared to
	// green, at (80, 0) and zoom 1, a unit a point, the world's origin 80
	// points left of the window's centre; and the right half's, set after
	// it, at (10, 5) and zoom 2, its viewport's centre 80 points right. The
	// clip lies from (-100, -10) to (-60, 10) in the window's points from its
	// centre through the first camera, and from (20, -30) to (100, 10)
	// through the right half's, which draws nothing outside it.
	clip := m.Rect{X: -20, Y: -10, Width: 40, Height: 20}
	picture := captureDrawing(t, func(list canvas.CommandList) {
		list.SetCamera(canvas.Camera{Position: m.Vec2{X: 80}, Clear: true, ClearColor: green})
		list.SetCamera(canvas.Camera{Viewport: m.Rect{X: 0.5, Width: 0.5, Height: 1}, Position: m.Vec2{X: 10, Y: 5}, Zoom: 2})
		list.DrawShape(canvas.Shape{Rect: m.Rect{X: -1000, Y: -1000, Width: 2000, Height: 2000}, Tint: m.White, Clip: clip})
	})

	picture.expect(t, []probe{
		{"the left clip's middle", m.Vec2{X: -80}, opaqueWhite},
		{"the left clip's top left corner", m.Vec2{X: -98, Y: -8}, opaqueWhite},
		{"the left clip's bottom right corner", m.Vec2{X: -62, Y: 8}, opaqueWhite},
		{"left of the left clip", m.Vec2{X: -102}, greenShown},
		{"right of the left clip", m.Vec2{X: -58}, greenShown},
		{"above the left clip", m.Vec2{X: -80, Y: -12}, greenShown},
		{"below the left clip", m.Vec2{X: -80, Y: 12}, greenShown},
		{"the right clip's middle", m.Vec2{X: 60, Y: -10}, opaqueWhite},
		{"the right clip's top left corner", m.Vec2{X: 22, Y: -28}, opaqueWhite},
		{"the right clip's bottom right corner", m.Vec2{X: 98, Y: 8}, opaqueWhite},
		{"left of the right clip", m.Vec2{X: 18, Y: -10}, greenShown},
		{"right of the right clip", m.Vec2{X: 102, Y: -10}, greenShown},
		{"above the right clip", m.Vec2{X: 60, Y: -32}, greenShown},
		{"below the right clip", m.Vec2{X: 60, Y: 12}, greenShown},
	})
}

func TestAnEntryOutsideOneCamerasViewIsCulledByItAndDrawnByAnother(t *testing.T) {
	// The window's halves, each a camera's that clears, the left at the
	// world's origin and the right at x 1000, and a camera of the whole
	// window at x -1000, at order 1, that does not clear: a fill at x 1000
	// only the right one sees.
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	fill := canvas.Shape{Rect: m.Rect{X: 995, Y: -5, Width: 10, Height: 10}, Tint: m.White}
	h.Record(func(list canvas.CommandList) {
		list.SetCamera(canvas.Camera{Viewport: m.Rect{Width: 0.5, Height: 1}, Clear: true})
		list.SetCamera(canvas.Camera{Viewport: m.Rect{X: 0.5, Width: 0.5, Height: 1}, Position: m.Vec2{X: 1000}, Clear: true})
		list.SetCamera(canvas.Camera{Position: m.Vec2{X: -1000}, Order: 1})
		list.DrawShape(fill)
	})

	h.Step()

	// The camera culling the fill and not clearing draws nothing, and is
	// inspected with no batches, the fill among what it culled.
	frame := h.Frames()[0]
	if len(frame.Cameras) != 3 {
		t.Fatalf("the frame was seen through %+v, want the two halves' cameras and the one culling the fill", frame.Cameras)
	}
	if culling := frame.Cameras[2]; len(culling.Batches) != 0 || len(culling.Culled) != 1 || culling.Culled[0].Shape != fill {
		t.Errorf("the camera at x -1000 drew %+v and culled %+v, want nothing drawn and the fill culled", culling.Batches, culling.Culled)
	}
	if batches := frame.Cameras[0].Batches; len(batches) != 0 {
		t.Errorf("the left camera, at the origin, drew %+v, want the fill culled", batches)
	}
	if batches := frame.Cameras[1].Batches; len(batches) != 1 || len(batches[0].Entries) != 1 || batches[0].Entries[0].Shape != fill {
		t.Errorf("the right camera, at x 1000, drew %+v, want one batch of the fill", batches)
	}
	lists := findCameraLists(frame.Render)
	if len(lists) != 1 || len(lists[0].Passes) != 2 {
		t.Fatalf("canvas began %+v, want one list at order 0 of the halves' two passes", lists)
	}
	if left, right := len(lists[0].Passes[0].Draws), len(lists[0].Passes[1].Draws); left != 1 || right != 2 {
		t.Errorf("the left pass made %d draws and the right %d, want the left's clear alone, and the right's clear and its fill", left, right)
	}
}

func TestCamerasAtTwoOrdersBeginAListAtEachAmongAnotherPluginsAndACameraAtATakenOrderIsReported(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, &orderTaker{order: 3})
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	h.Harness.ExpectReport(render.ReportKindOrderTaken)
	h.Record(func(list canvas.CommandList) {
		list.SetCamera(canvas.Camera{Order: 10, Clear: true})
		list.SetCamera(canvas.Camera{Order: 3, Clear: true})
		list.SetCamera(canvas.Camera{Order: -5, Clear: true})
	})

	h.Step()

	frame := h.Frames()[0]
	var orders []render.Order
	for _, camera := range frame.Cameras {
		orders = append(orders, camera.Camera.Order)
	}
	if want := []render.Order{-5, 3, 10}; !slices.Equal(orders, want) {
		t.Errorf("the cameras drew at orders %v, want %v, in order", orders, want)
	}
	var labels []string
	for _, list := range frame.Render.CommandLists {
		if list.Label == "canvas" || list.Label == "taken" {
			labels = append(labels, list.Label)
		}
	}
	if want := []string{"canvas", "taken", "canvas"}; !slices.Equal(labels, want) {
		t.Errorf("the frame's lists are %v, want canvas's at -5 and 10 about the order taker's at 3, %v, the camera at 3 refused", labels, want)
	}
	reports := h.Harness.Reports()
	if len(reports) != 1 || reports[0].Kind != render.ReportKindOrderTaken {
		t.Errorf("render reported %v, want the camera's list at the taken order 3 alone", reports)
	}
}

func TestAtEqualOrdersACameraIntoATextureDrawsBeforeOneIntoAWindowSetBeforeIt(t *testing.T) {
	h := canvastest.NewHarness(t)
	target := &textureCamera{descriptor: minimapDescriptor, camera: canvas.Camera{Clear: true}}
	h.Spawn(nil, nil, target)
	window := h.OpenWindow(platform.Size{Width: 64, Height: 48})
	// canvastest's command list comes before the texture camera's.
	h.Record(func(list canvas.CommandList) { list.SetCamera(canvas.Camera{Clear: true}) })

	h.Step()

	lists := findCameraLists(h.Frames()[0].Render)
	if len(lists) != 1 || len(lists[0].Passes) != 2 {
		t.Fatalf("canvas began %+v, want one list of two passes for the two cameras at order 0", lists)
	}
	passes := lists[0].Passes
	if passes[0].ColorTargets[0].Texture != target.madeTexture() || passes[1].ColorTargets[0].Window != window {
		t.Errorf("the passes draw into %+v then %+v, want the texture %v first, then the window %v", passes[0].ColorTargets, passes[1].ColorTargets, target.madeTexture(), window)
	}
}

func TestATextureTargetsViewportIsPlacedFromItsDescriptorAndItsOutputEncodedAsItsFormatAsks(t *testing.T) {
	clearColor := m.NewColorSrgb(0.5, 0.25, 1, 1)
	for _, format := range []struct {
		name   string
		format render.TextureFormat
		// loaded is the clear colour as the pass's load clears the texture to
		// it: encoded as sRGB for a format encoding nothing, and linear for
		// one that encodes.
		loaded render.Color
	}{
		{"of a format encoding nothing", render.TextureFormatRGBA8Unorm, render.Color{R: 0.5, G: 0.25, B: 1, A: 1}},
		{"of an sRGB format", render.TextureFormatRGBA8UnormSrgb, render.Color{R: float64(clearColor.R), G: float64(clearColor.G), B: float64(clearColor.B), A: 1}},
	} {
		t.Run(format.name, func(t *testing.T) {
			h := canvastest.NewHarness(t)
			target := &textureCamera{
				descriptor: render.TextureDescriptor{Label: "minimap", Width: 64, Height: 32, Format: format.format},
				camera:     canvas.Camera{Viewport: m.Rect{X: 0.25, Y: 0.5, Width: 0.5, Height: 0.5}, Clear: true},
			}
			h.Spawn(nil, nil, target)
			h.OpenWindow(platform.Size{Width: 64, Height: 48})

			h.Step()

			frame := h.Frames()[0]
			wantViewport := m.Recti{X: 16, Y: 16, Width: 32, Height: 16}
			if len(frame.Cameras) != 1 || frame.Cameras[0].Camera.Texture != target.madeTexture() || frame.Cameras[0].Viewport != wantViewport {
				t.Fatalf("the frame was seen through %+v, want the texture camera's alone, into %v over %v", frame.Cameras, target.madeTexture(), wantViewport)
			}
			lists := findCameraLists(frame.Render)
			if len(lists) != 1 || len(lists[0].Passes) != 1 || len(lists[0].Passes[0].Draws) != 1 {
				t.Fatalf("canvas began %+v, want one list of one pass with one draw, the viewport's clear", lists)
			}
			pass := lists[0].Passes[0]
			if pass.ColorTargets[0].Clear {
				t.Errorf("the pass clears its whole target by its load, want the viewport's clear drawn over it alone")
			}

			// Clearing the whole texture, the pass's load clears it.
			target.mutex.Lock()
			target.camera = canvas.Camera{Clear: true, ClearColor: clearColor}
			target.mutex.Unlock()
			h.Step()

			lists = findCameraLists(h.Frames()[1].Render)
			if len(lists) != 1 || len(lists[0].Passes) != 1 {
				t.Fatalf("canvas began %+v, want one list of one pass", lists)
			}
			loaded := lists[0].Passes[0].ColorTargets[0]
			got := []float64{loaded.ClearColor.R, loaded.ClearColor.G, loaded.ClearColor.B, loaded.ClearColor.A}
			want := []float64{format.loaded.R, format.loaded.G, format.loaded.B, format.loaded.A}
			for index := range want {
				if !loaded.Clear || math.Abs(got[index]-want[index]) > 1e-5 {
					t.Errorf("the pass's load is %+v, want the texture cleared to %v", loaded, format.loaded)
					break
				}
			}
		})
	}
}

func TestACameraThatClearsDrawsInAFrameWithNoEntriesItsClearEncodedAndOneThatDoesNotDrawsNothing(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil)
	window := h.OpenWindow(platform.Size{Width: 64, Height: 48})
	h.Record(func(list canvas.CommandList) {
		list.SetCamera(canvas.Camera{Clear: true, ClearColor: m.NewColorSrgb(0.5, 0.25, 1, 1)})
	})
	h.Step()
	h.Record(func(list canvas.CommandList) { list.SetCamera(canvas.Camera{}) })
	h.Step()

	frames := h.Frames()
	lists := findCameraLists(frames[0].Render)
	if len(lists) != 1 || len(lists[0].Passes) != 1 || len(lists[0].Passes[0].Draws) != 0 {
		t.Fatalf("a frame of a clearing camera alone began %+v, want one list of one pass drawing nothing", lists)
	}
	target := lists[0].Passes[0].ColorTargets[0]
	clearColor := []float64{target.ClearColor.R, target.ClearColor.G, target.ClearColor.B, target.ClearColor.A}
	for index, want := range []float64{0.5, 0.25, 1, 1} {
		if math.Abs(clearColor[index]-want) > 1e-5 {
			t.Errorf("the pass clears to %v, want the clear colour encoded as sRGB, as the window's format does not, %v", target.ClearColor, []float64{0.5, 0.25, 1, 1})
			break
		}
	}
	if target.Window != window || !target.Clear {
		t.Errorf("the pass targets %+v, want the main window, %v, cleared by its load", target, window)
	}
	// It is inspected all the same, with no batch and no cull.
	if lists := findCanvasLists(frames[1].Render); len(lists) != 0 {
		t.Errorf("a frame of a camera that does not clear, with no entries, began %+v, want nothing", lists)
	}
	if cameras := frames[1].Cameras; len(cameras) != 1 || len(cameras[0].Batches)+len(cameras[0].Culled) != 0 {
		t.Errorf("a frame of a camera that does not clear, with no entries, was seen through %+v, want the camera, drawing and culling nothing", cameras)
	}
}

func TestACameraWhoseTargetIsRefusedIsSkippedAndReportedOnce(t *testing.T) {
	for _, refusal := range []struct {
		name          string
		namesWindow   bool
		releasesFirst bool
	}{
		{"naming a window and a texture", true, false},
		{"into a texture render does not hold", false, true},
	} {
		t.Run(refusal.name, func(t *testing.T) {
			h := canvastest.NewHarness(t)
			target := &textureCamera{descriptor: minimapDescriptor, releases: refusal.releasesFirst}
			h.Spawn(nil, nil, target)
			window := h.OpenWindow(platform.Size{Width: 64, Height: 48})
			target.mutex.Lock()
			target.camera = canvas.Camera{Clear: true}
			if refusal.namesWindow {
				target.camera.Window = window
			}
			target.mutex.Unlock()
			h.ExpectReport(canvas.ReportKindCameraTargetRefused)

			// A texture released is held until the frame it was released
			// in ends.
			for range 3 {
				h.Step()
			}

			frames := h.Frames()
			if last := frames[len(frames)-1]; len(last.Cameras) != 0 || len(findCanvasLists(last.Render)) != 0 {
				t.Errorf("the last frame was seen through %+v, want the camera skipped", last.Cameras)
			}
			if reports := h.Reports(); len(reports) != 1 {
				t.Errorf("three frames of the camera reported %v, want one report", reports)
			}
		})
	}
}

func TestAMultisampledCameraDrawsIntoAFourSampleTextureOfItsViewportResolvedIntoOneOfOneAndDrawnOnceOverIt(t *testing.T) {
	// The window's halves, each a 4-sample camera's over a fill across the
	// window: the left clears to white, and the right does not.
	h := canvastest.NewHarness(t)
	describer := &textureDescriber{}
	h.Spawn(nil, nil, describer)
	window := h.OpenWindow(platform.Size{Width: 64, Height: 48})
	record := func(list canvas.CommandList) {
		list.SetCamera(canvas.Camera{Viewport: m.Rect{Width: 0.5, Height: 1}, Clear: true, ClearColor: m.White, SampleCount: 4})
		list.SetCamera(canvas.Camera{Viewport: m.Rect{X: 0.5, Width: 0.5, Height: 1}, SampleCount: 4})
		list.DrawShape(canvas.Shape{Rect: m.Rect{X: -100, Y: -100, Width: 200, Height: 200}, Tint: green})
	}
	h.Record(record)

	h.Step()

	lists := findCameraLists(h.Frames()[0].Render)
	if len(lists) != 1 || len(lists[0].Passes) != 4 {
		t.Fatalf("canvas began %+v, want one list of four passes, each camera's entries and then what they resolved into drawn over its viewport", lists)
	}
	// The inspection spells each factor at its default, One as a source,
	// zero.
	over := render.BlendComponent{DestinationFactor: render.BlendFactorOneMinusSourceAlpha}
	var textures []render.Texture
	for index, half := range []struct {
		name       string
		clearColor render.Color
		blend      render.BlendState
	}{
		{"the left camera, which clears", render.Color{R: 1, G: 1, B: 1, A: 1}, render.BlendState{}},
		{"the right camera, which does not", render.Color{}, render.BlendState{Color: over, Alpha: over}},
	} {
		entriesPass := lists[0].Passes[2*index]
		drawnPass := lists[0].Passes[2*index+1]
		if len(entriesPass.ColorTargets) != 1 || len(entriesPass.Draws) != 1 || len(drawnPass.Draws) != 1 {
			t.Fatalf("%s drew its entries in %+v and then %+v, want one target and the fill's batch, then one draw", half.name, entriesPass, drawnPass)
		}
		multisampled := entriesPass.ColorTargets[0]
		resolved := multisampled.Resolve.Texture
		if multisampled.Texture == (render.Texture{}) || multisampled.Window != (platform.Window{}) || !multisampled.Clear || multisampled.ClearColor != half.clearColor || !multisampled.Discard || resolved == (render.Texture{}) {
			t.Errorf("%s drew its entries into %+v, want a texture cleared to %v by its load, discarded, and resolved into another", half.name, multisampled, half.clearColor)
		}
		if want := []render.ColorTarget{{Window: window}}; !slices.Equal(drawnPass.ColorTargets, want) {
			t.Errorf("%s drew what it resolved into %+v, want %+v, the window as it holds it", half.name, drawnPass.ColorTargets, want)
		}
		draw := drawnPass.Draws[0]
		if draw.Material.VertexEntryPoint != "canvas_viewport_vertex" || draw.VertexCount != 6 || draw.InstanceCount != 1 {
			t.Errorf("%s drew what it resolved through %q, %d vertices of %d instances, want canvas_viewport_vertex, 6 of 1", half.name, draw.Material.VertexEntryPoint, draw.VertexCount, draw.InstanceCount)
		}
		if blend := draw.Material.State.ColorTargets[0].Blend; blend != half.blend {
			t.Errorf("%s drew what it resolved blended by %+v, want %+v", half.name, blend, half.blend)
		}
		if atlas := findParameter(t, draw.DrawParameters, "canvas_atlas"); atlas.TextureView.Texture != resolved {
			t.Errorf("%s drew %v over its viewport, want %v, what it resolved into", half.name, atlas.TextureView.Texture, resolved)
		}
		textures = append(textures, multisampled.Texture, resolved)
	}

	describer.describe(textures...)
	h.Record(record)
	h.Step()

	multisampled := render.TextureDescriptor{Label: "canvas multisampled camera", Width: 32, Height: 48, LayerCount: 1, MipLevelCount: 1, SampleCount: 4, Format: render.TextureFormatBGRA8Unorm}
	resolved := multisampled
	resolved.Label = "canvas resolved camera"
	resolved.SampleCount = 1
	if got, want := describer.describedTextures(), []render.TextureDescriptor{multisampled, resolved, multisampled, resolved}; !slices.Equal(got, want) {
		t.Errorf("the cameras' textures are %+v, want %+v, each of its viewport's size in the window's format", got, want)
	}
}

func TestAWindowCameraDrawsInItsFramebuffersFormatEncodingWhereItEncodesNothing(t *testing.T) {
	gray := m.Color{R: 0.5, G: 0.5, B: 0.5, A: 1}
	red, green, blue, _ := gray.Srgb()
	encodedGray := render.Color{R: float64(red), G: float64(green), B: float64(blue), A: 1}
	for _, test := range []struct {
		name       string
		request    render.TextureFormat
		format     render.TextureFormat
		clearColor render.Color
	}{
		{"BGRA8Unorm, asked for by none", render.TextureFormatUndefined, render.TextureFormatBGRA8Unorm, encodedGray},
		{"RGBA8Unorm, as on Android", render.TextureFormatRGBA8Unorm, render.TextureFormatRGBA8Unorm, encodedGray},
		{"BGRA8UnormSrgb, which encodes itself", render.TextureFormatBGRA8UnormSrgb, render.TextureFormatBGRA8UnormSrgb, render.Color{R: 0.5, G: 0.5, B: 0.5, A: 1}},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := canvastest.NewHarness(t)
			describer := &textureDescriber{}
			h.Spawn(nil, nil, describer, &surfaceRequester{request: render.SurfaceRequest{Format: test.request}})
			h.OpenWindow(platform.Size{Width: 64, Height: 48})
			record := func(list canvas.CommandList) {
				list.SetCamera(canvas.Camera{Clear: true, ClearColor: gray, SampleCount: 4})
			}
			// The request is made in the first frame, and configured before
			// the second.
			for range 2 {
				h.Record(record)
				h.Step()
			}

			lists := findCameraLists(h.Frames()[1].Render)
			if len(lists) != 1 || len(lists[0].Passes) == 0 || len(lists[0].Passes[0].ColorTargets) != 1 {
				t.Fatalf("canvas began %+v, want one list whose first pass draws the camera into its texture", lists)
			}
			multisampled := lists[0].Passes[0].ColorTargets[0]
			if multisampled.ClearColor != test.clearColor {
				t.Errorf("the camera's texture is cleared to %+v, want %+v", multisampled.ClearColor, test.clearColor)
			}
			describer.describe(multisampled.Texture)
			h.Record(record)
			h.Step()
			if described := describer.describedTextures(); len(described) != 1 || described[0].Format != test.format {
				t.Errorf("the camera's texture is %+v, want one of format %v, the window's", described, test.format)
			}
		})
	}
}

func TestACameraOfASampleCountOtherThanOneOrFourPanicsAsItIsSet(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	var recovered any
	h.Record(func(list canvas.CommandList) {
		defer func() { recovered = recover() }()
		list.SetCamera(canvas.Camera{SampleCount: 2})
	})

	h.Step()

	if recovered == nil {
		t.Error("setting a camera of 2 samples did not panic")
	}
}

func TestCheckSampleCountRefusesTheSampleCountsSetCameraPanicsAt(t *testing.T) {
	for _, count := range []uint32{0, 1, 2, 3, 4, 8} {
		err := (&canvas.Camera{SampleCount: count}).CheckSampleCount()
		if refused := count != 0 && count != 1 && count != 4; (err != nil) != refused {
			t.Errorf("a camera of %d samples is refused: %v, want %v", count, err, refused)
		}
	}
}

func TestAFourSampleCameraOfPartOfTheWindowSmoothsADiagonalEdgeAndLeavesTheRestAsAnotherCameraDrewIt(t *testing.T) {
	// The whole window is a camera of one sample's, cleared to green under
	// its layer's white fill, centred 80 points right of the world's origin
	// so the fill lies in the window's left half; the middle half of the
	// right half, 160×120 points, a 4-sample camera's, set after it, cleared
	// to orange under its layer's white square turned 45° about its
	// viewport's centre, 80 points right of the window's. A row across a
	// 45° edge holds one pixel the edge crosses, whatever the display's
	// scale, which 4 samples blend between the square and the clear, and
	// one sample draws as one or the other. The probes are in the window's
	// points from its centre.
	picture := captureDrawing(t, func(list canvas.CommandList) {
		list.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(0), Position: m.Vec2{X: 80}, Clear: true, ClearColor: green})
		list.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(1), Viewport: m.Rect{X: 0.5, Y: 0.25, Width: 0.5, Height: 0.5}, Clear: true, ClearColor: orange, SampleCount: 4})
		list.DrawShape(canvas.Shape{Rect: m.Rect{X: -40, Y: -10, Width: 20, Height: 20}, Tint: m.White})
		list.DrawShape(canvas.Shape{Rect: m.Rect{X: -40, Y: -40, Width: 80, Height: 80}, Transform: m.Rotation2x3(math.Pi / 4), Tint: m.White, Layer: 1})
	})

	picture.expect(t, []probe{
		{"the left half's fill", m.Vec2{X: -110}, opaqueWhite},
		{"the left half's clear", m.Vec2{X: -50}, greenShown},
		{"the left half's corner", m.Vec2{X: -155, Y: -115}, greenShown},
		{"the left half by the middle", m.Vec2{X: -2, Y: 100}, greenShown},
		{"the 4-sample camera's square", m.Vec2{X: 80}, opaqueWhite},
		{"the 4-sample camera's corner", m.Vec2{X: 155, Y: 55}, orangeShown},
		{"the 4-sample camera's viewport by the middle", m.Vec2{X: 2, Y: -50}, orangeShown},
		{"below the 4-sample camera's viewport", m.Vec2{X: 155, Y: 65}, greenShown},
		{"above the 4-sample camera's viewport", m.Vec2{X: 2, Y: -65}, greenShown},
	})
	// 20 points above the square's centre, its edges cross the row 36.6
	// points either side of it.
	blends := picture.collectOtherColours(m.Vec2{X: 10, Y: -20}, m.Vec2{X: 150, Y: -20}, opaqueWhite, orangeShown)
	if len(blends) != 2 {
		t.Fatalf("the row across the square holds %v between the square and the clear, want one pixel at each edge", blends)
	}
	for _, blend := range blends {
		betweenWhiteAndOrange := orangeShown.G < blend.G && blend.G < 255 && 0 < blend.B && blend.B < 255
		if blend.R != 255 || !betweenWhiteAndOrange || blend.A != 255 {
			t.Errorf("a pixel the square's edge crosses is %v, want the square's white blended with the orange clear", blend)
		}
	}
}

func TestAFourSampleCameraThatDoesNotClearDrawsOverWhatTheWindowAlreadyHolds(t *testing.T) {
	// A camera of one sample clears the window to green under its layer's
	// white fill left of the middle; a 4-sample camera of the window's
	// bottom half, set after it, centred on the same point of the world,
	// clears nothing and draws its layer's orange fill right of the middle,
	// and below both a translucent orange band across the white fill and
	// the green. The probes are in the window's points from its centre.
	picture := captureDrawing(t, func(list canvas.CommandList) {
		list.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(0), Clear: true, ClearColor: green})
		list.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(1), Viewport: m.Rect{Y: 0.5, Width: 1, Height: 0.5}, Position: m.Vec2{Y: 60}, SampleCount: 4})
		list.DrawShape(canvas.Shape{Rect: m.Rect{X: -120, Y: -40, Width: 80, Height: 120}, Tint: m.White})
		list.DrawShape(canvas.Shape{Rect: m.Rect{X: 40, Y: 5, Width: 80, Height: 40}, Tint: orange, Layer: 1})
		list.DrawShape(canvas.Shape{Rect: m.Rect{X: -100, Y: 50, Width: 200, Height: 40}, Tint: translucentOrange, Layer: 1})
	})

	picture.expect(t, []probe{
		{"the green", m.Vec2{Y: -100}, greenShown},
		{"the white fill", m.Vec2{X: -80, Y: -20}, opaqueWhite},
		{"the white fill under the 4-sample camera", m.Vec2{X: -80, Y: 20}, opaqueWhite},
		{"the green under the 4-sample camera", m.Vec2{Y: 20}, greenShown},
		{"the orange fill", m.Vec2{X: 80, Y: 25}, orangeShown},
		{"the green beside the band", m.Vec2{X: 140, Y: 70}, greenShown},
		// 0.6 of the encoded (255, 85, 0) over 0.4 of what lies under it.
		{"the band over the white fill", m.Vec2{X: -70, Y: 70}, color.NRGBA{R: 255, G: 153, B: 102, A: 255}},
		{"the band over the green", m.Vec2{X: 40, Y: 70}, translucentOverGreen},
	})
}

// minimapDescriptor is a small texture a camera draws into.
var minimapDescriptor = render.TextureDescriptor{Label: "minimap", Width: 16, Height: 16, Format: render.TextureFormatRGBA8Unorm}

// findPass answers the pass of list labelled label, failing t when there is
// not one alone.
func findPass(t *testing.T, list render.InspectedCommandList, label string) render.InspectedPass {
	t.Helper()
	var found []render.InspectedPass
	for _, pass := range list.Passes {
		if pass.Label == label {
			found = append(found, pass)
		}
	}
	if len(found) != 1 {
		t.Fatalf("the list holds %d passes labelled %q, want one: %+v", len(found), label, list.Passes)
	}
	return found[0]
}

// findParameter answers the parameter of parameters, a draw's pass or draw
// parameters, named name, failing t when there is none.
func findParameter(t *testing.T, parameters []render.InspectedParameter, name string) render.InspectedParameter {
	t.Helper()
	index := slices.IndexFunc(parameters, func(parameter render.InspectedParameter) bool { return parameter.Name == name })
	if index < 0 {
		t.Fatalf("the draw bound no parameter %q: %+v", name, parameters)
	}
	return parameters[index]
}

func TestASpriteDrawsItsImageAtItsTransformSizeAndPivotMirroredTurnedTintedAndCropped(t *testing.T) {
	// Sprites of the quadrants, read at their nearest texel through the
	// default camera, cleared to black, each 40 units square in the world,
	// a quadrant 20: its red, translucent green, blue and white quadrants,
	// probed at their middles, show where each texel landed. The green,
	// of alpha 128, shows as 128 of green over black only once
	// premultiplied.
	quadrants := canvas.ImageFromFile(quadrantsPath)
	pivoted := canvas.ImageFromFile(quadrantsPath, canvas.ImageOptions{Pivot: canvas.Pivot{Fraction: m.Vec2{X: -0.5, Y: -0.5}, Texels: m.Vec2{X: 2}}})
	red := color.NRGBA{R: 255, A: 255}
	greenOverBlack := color.NRGBA{G: 128, A: 255}
	blue := color.NRGBA{B: 255, A: 255}
	magenta := color.NRGBA{R: 255, B: 255, A: 255}
	picture := captureHarnessDrawing(t, canvastest.NewHarness(t), nil, func(list canvas.CommandList) {
		list.DrawSprites([]canvas.Sprite{
			// At its image's 4 texels, scaled by its transform.
			{Image: quadrants, Transform: m.Translation2x3(-120, -70).Mul(m.Scaling2x3(10, 10)), Filter: canvas.FilterNearest},
			// 40 wide, its height keeping the aspect, its pivot 2 texels right
			// of the top left corner, 20 units at this size.
			{Image: pivoted, Transform: m.Translation2x3(-40, -90), Size: m.Vec2{X: 40}, Filter: canvas.FilterNearest},
			{Image: quadrants, Transform: m.Translation2x3(0, -70).Mul(m.Scaling2x3(-1, 1)), Size: m.Vec2{X: 40, Y: 40}, Filter: canvas.FilterNearest},
			{Image: quadrants, Transform: m.Translation2x3(60, -70).Mul(m.Rotation2x3(math.Pi / 2)), Size: m.Vec2{X: 40, Y: 40}, Filter: canvas.FilterNearest},
			{Image: quadrants, Transform: m.Translation2x3(120, -70), Size: m.Vec2{X: 40, Y: 40}, Tint: m.Color{R: 1, B: 1, A: 1}, Filter: canvas.FilterNearest},
		})
		list.DrawSprite(canvas.Sprite{Image: quadrants, Transform: m.Translation2x3(-120, 50), Size: m.Vec2{X: 40, Y: 40}, Crop: canvas.Crop{Top: 0.25, Right: 0.5}, Filter: canvas.FilterNearest})
		list.DrawSprite(canvas.Sprite{Image: quadrants, Transform: m.Translation2x3(-60, 50).Mul(m.Scaling2x3(-1, 1)), Size: m.Vec2{X: 40, Y: 40}, Crop: canvas.Crop{Right: 0.5}, Filter: canvas.FilterNearest})
	}, &fileMounter{files: makeQuadrantsFiles(t)})

	picture.expect(t, []probe{
		{"the scaled sprite's top left", m.Vec2{X: -130, Y: -80}, red},
		{"the scaled sprite's top right", m.Vec2{X: -110, Y: -80}, greenOverBlack},
		{"the scaled sprite's bottom left", m.Vec2{X: -130, Y: -60}, blue},
		{"the scaled sprite's bottom right", m.Vec2{X: -110, Y: -60}, opaqueWhite},
		{"left of the pivoted sprite", m.Vec2{X: -62, Y: -70}, opaqueBlack},
		{"the pivoted sprite's top left", m.Vec2{X: -50, Y: -80}, red},
		{"the pivoted sprite's bottom right", m.Vec2{X: -30, Y: -60}, opaqueWhite},
		{"below the pivoted sprite", m.Vec2{X: -50, Y: -48}, opaqueBlack},
		{"the mirrored sprite's top left", m.Vec2{X: -10, Y: -80}, greenOverBlack},
		{"the mirrored sprite's top right", m.Vec2{X: 10, Y: -80}, red},
		{"the mirrored sprite's bottom left", m.Vec2{X: -10, Y: -60}, opaqueWhite},
		{"the mirrored sprite's bottom right", m.Vec2{X: 10, Y: -60}, blue},
		{"the turned sprite's top left", m.Vec2{X: 50, Y: -80}, blue},
		{"the turned sprite's top right", m.Vec2{X: 70, Y: -80}, red},
		{"the turned sprite's bottom left", m.Vec2{X: 50, Y: -60}, opaqueWhite},
		{"the turned sprite's bottom right", m.Vec2{X: 70, Y: -60}, greenOverBlack},
		{"the tinted sprite's top left", m.Vec2{X: 110, Y: -80}, red},
		{"the tinted sprite's top right", m.Vec2{X: 130, Y: -80}, opaqueBlack},
		{"the tinted sprite's bottom left", m.Vec2{X: 110, Y: -60}, blue},
		{"the tinted sprite's bottom right", m.Vec2{X: 130, Y: -60}, magenta},
		{"the cropped sprite's top, cropped", m.Vec2{X: -130, Y: 35}, opaqueBlack},
		{"the cropped sprite's top left, below its crop", m.Vec2{X: -130, Y: 45}, red},
		{"the cropped sprite's bottom left", m.Vec2{X: -130, Y: 60}, blue},
		{"the cropped sprite's right, cropped", m.Vec2{X: -110, Y: 60}, opaqueBlack},
		{"the mirrored cropped sprite's left, cropped", m.Vec2{X: -70, Y: 40}, opaqueBlack},
		{"the mirrored cropped sprite's right, its image's left", m.Vec2{X: -50, Y: 40}, red},
	})
}

func TestASpriteWhoseImageFailsToLoadPlainOrConvertedIsPackedFromRendersMagentaTextureReportedOnce(t *testing.T) {
	// render loads a file that is missing as a magenta texture, as its own
	// pixel tests show, and reports it once: an image of it, plain or
	// converted, which reaches render's load either way, is packed from that
	// texture into the sprite atlas, which the sprite draws from.
	for _, test := range []struct {
		name  string
		image canvas.Image
	}{
		{"plain", canvas.ImageFromFile("missing.png")},
		{"converted to a distance field", canvas.ImageFromFile("missing.png", canvas.ImageOptions{Convert: canvas.DistanceField{}})},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := canvastest.NewHarness(t)
			h.Harness.ExpectReport(render.ReportKindLoadFailed)
			h.Spawn(nil, nil, &fileMounter{files: fstest.MapFS{}})
			h.OpenWindow(platform.Size{Width: 64, Height: 48})
			for range 3 {
				h.Record(func(list canvas.CommandList) {
					list.DrawSprite(canvas.Sprite{Image: test.image, Size: m.Vec2{X: 40, Y: 40}})
				})
				h.Step()
			}

			frames := h.Frames()
			labels := findTextureLabels(findRenderFrames(frames)...)
			if packings := findPackings(t, frames[0].Render, labels); len(packings) != 1 || packings[0].source != "missing.png" || labels[packings[0].atlas] != spriteAtlasLabel {
				t.Errorf("the first frame packed %+v, want the missing file's texture into the sprite atlas", packings)
			}
			for index, frame := range frames {
				if batches := frame.Cameras[0].Batches; len(batches) != 1 || batches[0].TextureLabel != spriteAtlasLabel || batches[0].InstanceCount != 1 {
					t.Errorf("frame %d drew the batches %+v, want the sprite drawn from the sprite atlas", index, batches)
				}
			}
			if reports := h.Harness.Reports(); len(reports) != 1 || reports[0].Kind != render.ReportKindLoadFailed {
				t.Errorf("the frames drawing the missing file's image reported %v, want render's one report of its load failing", reports)
			}
		})
	}
}

func TestADefaultFilterOfTheConfigReadsSpritesNamingNone(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.Spawn(nil, &canvas.Config{DefaultFilter: canvas.FilterNearest}, &fileMounter{files: makeQuadrantsFiles(t)})
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	quadrants := canvas.ImageFromFile(quadrantsPath)
	h.Record(func(list canvas.CommandList) {
		list.DrawShape(canvas.Shape{Rect: m.Rect{Width: 4, Height: 4}, Tint: m.White})
		list.DrawSprite(canvas.Sprite{Image: quadrants, Order: 1})
		list.DrawSprite(canvas.Sprite{Image: quadrants, Order: 2, Filter: canvas.FilterLinear})
	})

	h.Step()

	var filters []canvas.Filter
	for _, inspectedBatch := range h.Frames()[0].Cameras[0].Batches {
		filters = append(filters, inspectedBatch.Filter)
	}
	if want := []canvas.Filter{canvas.FilterNearest, canvas.FilterLinear}; !slices.Equal(filters, want) {
		t.Errorf("the shape, the sprite naming no filter and the linear one were read through %v, want %v, the shape's white texel taking the sprite's batch's", filters, want)
	}
}

func TestAnImageGivenTwoSetsOfOptionsIsDrawnWithTheFirstAndReportedOnce(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, &fileMounter{files: makeQuadrantsFiles(t)})
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	h.ExpectReport(canvas.ReportKindImageOptionsIgnored)
	twice := canvas.ImageFromFile(quadrantsPath, canvas.ImageOptions{Pivot: canvas.PivotTopLeft}, canvas.ImageOptions{Pivot: canvas.PivotBottomRight})

	for range 3 {
		h.Record(func(list canvas.CommandList) {
			list.DrawSprite(canvas.Sprite{Image: twice})
		})
		h.Step()
	}

	if reports := h.Reports(); len(reports) != 1 || reports[0].Kind != canvas.ReportKindImageOptionsIgnored {
		t.Errorf("three frames drawing an image given two sets of options reported %v, want one report of it", reports)
	}
	if twice == canvas.ImageFromFile(quadrantsPath, canvas.ImageOptions{Pivot: canvas.PivotTopLeft}) {
		t.Errorf("the image given two sets of options is the one given its first alone, which reports nothing")
	}
}

func TestAnImagesColourSpaceIsTheFormatOfTheAtlasItIsPackedInto(t *testing.T) {
	h := canvastest.NewHarness(t)
	describer := &textureDescriber{}
	h.Spawn(nil, nil, &fileMounter{files: makeQuadrantsFiles(t)}, describer)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	record := func(list canvas.CommandList) {
		list.DrawSprite(canvas.Sprite{Image: canvas.ImageFromFile(quadrantsPath)})
		list.DrawSprite(canvas.Sprite{Image: canvas.ImageFromFile(quadrantsPath, canvas.ImageOptions{ColorSpace: canvas.ColorSpaceLinear}), Order: 1})
	}
	h.Record(record)
	h.Step()
	var textures []render.Texture
	for _, draw := range findPass(t, findCanvasLists(h.Frames()[0].Render)[0], "canvas camera").Draws {
		textures = append(textures, findParameter(t, draw.DrawParameters, "canvas_atlas").TextureView.Texture)
	}

	describer.describe(textures...)
	h.Record(record)
	h.Step()

	var formats []render.TextureFormat
	for _, descriptor := range describer.describedTextures() {
		formats = append(formats, descriptor.Format)
	}
	if want := []render.TextureFormat{render.TextureFormatRGBA8UnormSrgb, render.TextureFormatRGBA8Unorm}; !slices.Equal(formats, want) {
		t.Errorf("the sRGB and linear images' atlases are of %v, want %v", formats, want)
	}
}

func TestARegroupedLayersEntriesOfEqualKeysDrawGroupedByTheirBatch(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.Spawn(nil, &canvas.Config{RegroupedLayers: []int32{1}}, &fileMounter{files: makeQuadrantsFiles(t)})
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	quadrants := canvas.ImageFromFile(quadrantsPath)
	h.Record(func(list canvas.CommandList) {
		// Linear and nearest sprites alternate, at equal keys, in a layer
		// regrouped and in one that is not.
		for _, layer := range []int32{0, 1} {
			for _, filter := range []canvas.Filter{canvas.FilterLinear, canvas.FilterNearest, canvas.FilterLinear, canvas.FilterNearest} {
				list.DrawSprite(canvas.Sprite{Image: quadrants, Filter: filter, Layer: layer})
			}
		}
	})

	h.Step()

	var filters []canvas.Filter
	for _, inspectedBatch := range h.Frames()[0].Cameras[0].Batches {
		filters = append(filters, inspectedBatch.Filter)
	}
	linear := canvas.FilterLinear
	nearest := canvas.FilterNearest
	if want := []canvas.Filter{linear, nearest, linear, nearest, linear, nearest}; !slices.Equal(filters, want) {
		t.Errorf("the sprites drew as batches of %v, want %v: the first layer's in the order recorded, the regrouped layer's a batch of each filter", filters, want)
	}
}
