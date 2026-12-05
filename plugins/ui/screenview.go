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
	// screen is what the camera shows, in its units, safeArea what of it the window's
	// safe area shows, all of it for a texture's, and pixelsPerUnit its target's pixels
	// to one of them along X. Where it shows nothing they are zero, zero and 1.
	screen        m.Rect
	safeArea      m.Rect
	pixelsPerUnit float32
	// isUneven is whether whole pixels cannot be kept: the camera is turned,
	// mirrored, or shows different pixels to a unit on X and Y.
	isUneven bool
	// isVisible is whether the camera shows anything: not into no window, one of
	// no size, or a texture render does not hold.
	isVisible bool
	// window is the open one the screen is seen in, the zero one for a texture's and where
	// there is none, area the part of it that shows the screen, in its points, and
	// pointsToUnits what takes such a point to the screen's units, both zero where the
	// camera shows nothing.
	window        platform.Window
	area          m.Rect
	pointsToUnits m.Mat2x3
}

// findScreenView answers the screen camera shows, as large as its window is now in
// manager or its texture in inventory.
func findScreenView(camera canvas.Camera, manager *platform.WindowManager, inventory render.Inventory) screenView {
	var targetSize m.Vec2i
	window := camera.FindWindow(manager)
	pixelsPerPoint := float32(1)
	if camera.Texture != (render.Texture{}) {
		descriptor, _ := inventory.TextureDescriptor(camera.Texture)
		targetSize = m.Vec2i{X: int(descriptor.Width), Y: int(descriptor.Height)}
	} else if window != (platform.Window{}) {
		framebufferSize := manager.FramebufferSize(window)
		targetSize = m.Vec2i{X: framebufferSize.Width, Y: framebufferSize.Height}
		pixelsPerPoint = manager.Scale(window)
	}
	view, isVisible := canvas.MakeCameraView(camera, targetSize, pixelsPerPoint)
	scale := view.PixelsPerUnit()
	pixelsPerUnit := float32(math.Abs(float64(scale.X)))
	// A camera of infinite or undefined numbers shows nothing either.
	if !isVisible || !(pixelsPerUnit > 0 && pixelsPerUnit <= math.MaxFloat32) {
		return screenView{pixelsPerUnit: 1, window: window}
	}
	isEven := math.Abs(float64(scale.X-scale.Y)) <= evenScaleTolerance*float64(pixelsPerUnit)
	shownScreen := screenView{
		screen:        view.VisibleRect(),
		pixelsPerUnit: pixelsPerUnit,
		isUneven:      !isEven || scale.X < 0 || camera.Rotation != 0,
		isVisible:     true,
		window:        window,
		area:          view.DrawnRect(),
		pointsToUnits: view.ScreenToWorldTransform(),
	}
	shownScreen.safeArea = shownScreen.screen
	if window != (platform.Window{}) {
		shownScreen.safeArea = shownScreen.findSafeArea(manager.SafeArea(window))
	}
	return shownScreen
}

// findWindowRect answers where rect, of the screen, is seen in its window, in the window's
// points, as the rectangle around it; it is absent where the screen is seen in none.
func (v *screenView) findWindowRect(rect m.Rect) m.Maybe[m.Rect] {
	if !v.takesPointer() {
		return m.Maybe[m.Rect]{}
	}
	// A camera that shows anything has a transform to invert.
	unitsToPoints, _ := v.pointsToUnits.Inverse()
	return m.Some(unitsToPoints.TransformRect(rect))
}

// findSafeArea answers what of the screen windowSafeArea, the window's, shows, in the
// screen's units, as the rectangle around it: the whole screen where it holds all the area
// that shows the screen, and a place of no size where it holds none of it.
func (v *screenView) findSafeArea(windowSafeArea platform.Rect) m.Rect {
	shown, _ := m.Rect(windowSafeArea).Intersection(v.area)
	if shown == v.area {
		return v.screen
	}
	return v.pointsToUnits.TransformRect(shown)
}

// takesPointer is whether the pointer reaches what the view shows, as it does not reach a
// texture's, nor one that shows nothing.
func (v *screenView) takesPointer() bool { return v.isVisible && v.takesFocus() }

// takesFocus is whether what the view shows has a window, whose focus it can have.
func (v *screenView) takesFocus() bool { return v.window != (platform.Window{}) }
