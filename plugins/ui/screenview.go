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
	// camera shows nothing, and cameraView what converts the screen's units to its points.
	window     platform.Window
	cameraView canvas.CameraView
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
	return screenView{
		screen:        view.VisibleRect(),
		pixelsPerUnit: pixelsPerUnit,
		isUneven:      !isEven || scale.X < 0 || camera.Rotation != 0,
		isVisible:     true,
		window:        window,
		cameraView:    view,
	}
}

// findWindowRect answers where rect, of the screen, is seen in its window, in the window's
// points, as the rectangle around it; it is absent where the screen is seen in none.
func (v *screenView) findWindowRect(rect m.Rect) m.Maybe[m.Rect] {
	if v.window == (platform.Window{}) {
		return m.Maybe[m.Rect]{}
	}
	lowest, _ := v.cameraView.WorldToScreen(rect.Min())
	highest := lowest
	for _, corner := range [...]m.Vec2{{X: rect.X + rect.Width, Y: rect.Y}, {X: rect.X, Y: rect.Y + rect.Height}, rect.Max()} {
		point, _ := v.cameraView.WorldToScreen(corner)
		lowest = m.Vec2{X: min(lowest.X, point.X), Y: min(lowest.Y, point.Y)}
		highest = m.Vec2{X: max(highest.X, point.X), Y: max(highest.Y, point.Y)}
	}
	return m.Some(m.Rect{X: lowest.X, Y: lowest.Y, Width: highest.X - lowest.X, Height: highest.Y - lowest.Y})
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
