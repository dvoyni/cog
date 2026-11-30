package ui

import (
	"math"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// evenScaleTolerance is how far apart, as a share, a camera's pixels to a unit on X
// and Y may be and still be the same, as arithmetic leaves them.
const evenScaleTolerance = 1e-4

// screenView is the screen a tree is laid out on, as its camera shows it.
type screenView struct {
	// screen is what the camera shows, in its units, and pixelsPerUnit its target's
	// pixels to one of them along X. Where it shows nothing they are zero and 1.
	screen        m.Rect
	pixelsPerUnit float32
	// isUneven is whether whole pixels cannot be kept: the camera is turned,
	// mirrored, or shows different pixels to a unit on X and Y.
	isUneven bool
	// isVisible is whether the camera shows anything: not into no window, one of
	// no size, or a texture render does not hold.
	isVisible bool
	// window is the one the screen is seen in, the zero one for a texture's and where the
	// camera shows nothing, area the part of it that shows the screen, in its
	// points, and pointsToUnits what takes such a point to the screen's units.
	window        platform.Window
	area          m.Rect
	pointsToUnits m.Mat2x3
}

// findScreenView answers the screen camera shows, as large as its window is now in
// manager or its texture in inventory.
func findScreenView(camera canvas.Camera, manager *platform.WindowManager, inventory render.Inventory) screenView {
	var targetSize m.Vec2i
	var window platform.Window
	pixelsPerPoint := float32(1)
	if camera.Texture != (render.Texture{}) {
		descriptor, _ := inventory.TextureDescriptor(camera.Texture)
		targetSize = m.Vec2i{X: int(descriptor.Width), Y: int(descriptor.Height)}
	} else if window = findWindow(camera.Window, manager); window != (platform.Window{}) {
		framebufferSize := manager.FramebufferSize(window)
		targetSize = m.Vec2i{X: framebufferSize.Width, Y: framebufferSize.Height}
		pixelsPerPoint = manager.Scale(window)
	}
	view, isVisible := canvas.MakeCameraView(camera, targetSize, pixelsPerPoint)
	scale := view.PixelsPerUnit()
	pixelsPerUnit := float32(math.Abs(float64(scale.X)))
	// A camera of infinite or undefined numbers shows nothing either.
	if !isVisible || !(pixelsPerUnit > 0 && pixelsPerUnit <= math.MaxFloat32) {
		return screenView{pixelsPerUnit: 1}
	}
	isEven := math.Abs(float64(scale.X-scale.Y)) <= evenScaleTolerance*float64(pixelsPerUnit)
	area, pointsToUnits := findArea(camera, &view, targetSize, pixelsPerPoint)
	return screenView{
		screen:        view.VisibleRect(),
		pixelsPerUnit: pixelsPerUnit,
		isUneven:      !isEven || scale.X < 0 || camera.Rotation != 0,
		isVisible:     true,
		window:        window,
		area:          area,
		pointsToUnits: pointsToUnits,
	}
}

// findArea answers the part of its target that camera, of view, draws into, in the
// target's points, pixelsPerPoint of its targetSize pixels to one, and the transform from
// such a point to the camera's units.
func findArea(camera canvas.Camera, view *canvas.CameraView, targetSize m.Vec2i, pixelsPerPoint float32) (area m.Rect, pointsToUnits m.Mat2x3) {
	// A turned camera draws into the same part as it does straight, and a straight
	// one's is what it shows.
	camera.Rotation = 0
	straightView, _ := canvas.MakeCameraView(camera, targetSize, pixelsPerPoint)
	shown := straightView.VisibleRect()
	first, _ := straightView.WorldToScreen(shown.Min())
	second, _ := straightView.WorldToScreen(shown.Max())
	// Its edges are whole pixels, which arithmetic leaves by a hair.
	roundToPixel := func(point m.Vec2) m.Vec2 { return point.MulS(pixelsPerPoint).AddS(0.5).Floor().DivS(pixelsPerPoint) }
	first = roundToPixel(first)
	second = roundToPixel(second)
	area = m.Rect{X: first.X, Y: first.Y, Width: second.X - first.X, Height: second.Y - first.Y}.Normalize()
	// Found between corners, as far apart as they come, the transform loses least.
	origin, _ := view.ScreenToWorld(area.Min())
	right, _ := view.ScreenToWorld(area.Min().Add(m.Vec2{X: area.Width}))
	bottom, _ := view.ScreenToWorld(area.Min().Add(m.Vec2{Y: area.Height}))
	across := right.Sub(origin).DivS(area.Width)
	down := bottom.Sub(origin).DivS(area.Height)
	fromCorner := m.Mat2x3{across.X, across.Y, down.X, down.Y, origin.X, origin.Y}
	return area, fromCorner.Mul(m.Translation2x3(-area.X, -area.Y))
}

// findWindow answers window, or for the zero one the main window, as canvas draws
// into: the first opened of those open, the zero window where none is.
func findWindow(window platform.Window, manager *platform.WindowManager) platform.Window {
	if window != (platform.Window{}) {
		return window
	}
	var windowBuffer [8]platform.Window
	for _, opened := range manager.AppendWindows(windowBuffer[:0]) {
		if manager.IsOpen(opened) {
			return opened
		}
	}
	return platform.Window{}
}
