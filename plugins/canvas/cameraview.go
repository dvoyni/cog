package canvas

import (
	"math"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// CameraView is a camera's projection into a target of one size, from
// MakeCameraView: what the camera shows there, and its conversions between
// the target and the world. canvas builds it alike to draw and to convert,
// so what it answers is what is drawn of a target of that size.
type CameraView struct {
	// viewport is the camera's viewport in the target's pixels, and
	// drawnRect the part of it its entries draw into, all of it but under
	// FitInscribe, whose bars are the rest.
	viewport, drawnRect m.Recti
	// scale is the target's pixels to a world unit along each of the view's
	// axes, fit and zoom together, and worldToPixel and pixelToWorld the
	// transforms between the world and the target's pixels.
	scale                      m.Vec2
	worldToPixel, pixelToWorld m.Mat2x3
	// pixelsPerPoint is the target's pixels to a point of the conversions'.
	pixelsPerPoint float32
	// snap is the grid in world units the entries snap to, one unit for a
	// pixel-perfect camera and zero for any other.
	snap float32
}

// MakeCameraView answers what camera will show of a target of targetSize
// pixels, a window's framebuffer or a texture, pixelsPerPoint of them to a
// point, the window's scale or 1 for a texture, before anything is drawn
// into it, as a layout made for the size a window has now needs, such as a
// UI's: platform.WindowManager's FramebufferSize and Scale answer both. It
// reads nothing of the camera's target, so a window resized before the frame
// is drawn is drawn at its new size, not the view's.
//
// It answers false, and the zero view, for a camera that would draw nothing
// there: one naming both a window and a texture, a targetSize or
// pixelsPerPoint not above zero, as of a window not open, an empty viewport,
// or a projection that collapses, as a logical size of an infinite axis
// does. A pixel-perfect camera's FitStretch is viewed as the FitInscribe it
// is drawn as.
func MakeCameraView(camera Camera, targetSize m.Vec2i, pixelsPerPoint float32) (CameraView, bool) {
	namesBothTargets := camera.Window != (platform.Window{}) && camera.Texture != (render.Texture{})
	if namesBothTargets || targetSize.X <= 0 || targetSize.Y <= 0 || !(pixelsPerPoint > 0) {
		return CameraView{}, false
	}
	view := CameraView{viewport: camera.placeViewport(targetSize.X, targetSize.Y), pixelsPerPoint: pixelsPerPoint}
	if view.viewport.Width == 0 || view.viewport.Height == 0 {
		return CameraView{}, false
	}
	viewportWidth := float32(view.viewport.Width)
	viewportHeight := float32(view.viewport.Height)
	logicalSize := camera.Size
	switch {
	case logicalSize.X == 0 && logicalSize.Y == 0:
		logicalSize = m.Vec2{X: viewportWidth / pixelsPerPoint, Y: viewportHeight / pixelsPerPoint}
	case logicalSize.X == 0:
		logicalSize.X = logicalSize.Y * viewportWidth / viewportHeight
	case logicalSize.Y == 0:
		logicalSize.Y = logicalSize.X * viewportHeight / viewportWidth
	}
	// fitScale is the pixels to a unit that fit the logical size into the
	// viewport, along each axis.
	across := viewportWidth / logicalSize.X
	down := viewportHeight / logicalSize.Y
	fit := camera.Fit
	if camera.PixelPerfect && fit == FitStretch {
		fit = FitInscribe
	}
	uniformScale := min(across, down)
	if fit == FitOverlap {
		uniformScale = max(across, down)
	}
	if camera.PixelPerfect {
		uniformScale = makeWholeScale(uniformScale, fit == FitOverlap)
	}
	fitScale := m.Vec2{X: uniformScale, Y: uniformScale}
	if fit == FitStretch {
		fitScale = m.Vec2{X: across, Y: down}
	}
	view.drawnRect = view.viewport
	if fit == FitInscribe {
		// The logical size at the fit's scale, centred, each bar rounded
		// to pixels alike.
		barWidth := max(int(math.Round(float64(viewportWidth-logicalSize.X*fitScale.X)/2)), 0)
		barHeight := max(int(math.Round(float64(viewportHeight-logicalSize.Y*fitScale.Y)/2)), 0)
		view.drawnRect = m.Recti{
			X:      view.viewport.X + barWidth,
			Y:      view.viewport.Y + barHeight,
			Width:  max(view.viewport.Width-2*barWidth, 0),
			Height: max(view.viewport.Height-2*barHeight, 0),
		}
	}
	zoom := camera.Zoom
	if zoom == 0 {
		zoom = 1
	}
	if camera.PixelPerfect {
		// The scale, fit and zoom together, is whole; the bars stay those
		// of the fit alone, as zoom leaves them.
		whole := makeWholeScale(uniformScale*zoom, fit == FitOverlap)
		view.scale = m.Vec2{X: whole, Y: whole}
		view.snap = 1
	} else {
		view.scale = fitScale.MulS(zoom)
	}
	pivot := m.Vec2{
		X: float32(view.drawnRect.X) + (0.5+camera.Pivot.X)*float32(view.drawnRect.Width),
		Y: float32(view.drawnRect.Y) + (0.5+camera.Pivot.Y)*float32(view.drawnRect.Height),
	}
	// The world turns against the camera, about Position, is scaled along
	// the view's axes, and Position lands on the pivot.
	view.worldToPixel = m.Translation2x3(pivot.X, pivot.Y).
		Mul(m.Scaling2x3(view.scale.X, view.scale.Y)).
		Mul(m.Rotation2x3(-camera.Rotation)).
		Mul(m.Translation2x3(-camera.Position.X, -camera.Position.Y))
	if camera.PixelPerfect {
		// The world's origin lands on a whole pixel, rounded half up, so
		// the world keeps its grid on the target's pixels as the view
		// scrolls a pixel at a time.
		origin := m.Vec2{X: view.worldToPixel[4], Y: view.worldToPixel[5]}.AddS(0.5).Floor()
		view.worldToPixel[4] = origin.X
		view.worldToPixel[5] = origin.Y
	}
	pixelToWorld, invertible := view.worldToPixel.Inverse()
	if !invertible {
		return CameraView{}, false
	}
	view.pixelToWorld = pixelToWorld
	return view, true
}

// VisibleRect answers the world rectangle the camera's entries draw into,
// its bounding box when the camera turns: its viewport, but FitInscribe's
// bars.
func (v *CameraView) VisibleRect() m.Rect {
	return v.pixelToWorld.TransformRect(v.drawnRect.Float())
}

// ScreenToWorld answers the world point point shows, a point of the
// camera's target in a window's points or a texture's pixels, as platform's
// pointer events give a window's, and whether the camera's entries draw
// there: in its viewport, but FitInscribe's bars. A point outside converts
// all the same.
func (v *CameraView) ScreenToWorld(point m.Vec2) (m.Vec2, bool) {
	pixel := point.MulS(v.pixelsPerPoint)
	// The camera's entries draw in its viewport, but its bars, their far
	// edges outside, so an edge two viewports share is one camera's.
	drawnRect := v.drawnRect.Float()
	inside := pixel.X >= drawnRect.X && pixel.X < drawnRect.X+drawnRect.Width && pixel.Y >= drawnRect.Y && pixel.Y < drawnRect.Y+drawnRect.Height
	return v.pixelToWorld.TransformPoint(pixel), inside
}

// WorldToScreen answers where point, a point of the world, shows in the
// camera's target, in a window's points or a texture's pixels, and whether
// the camera's entries draw there, as ScreenToWorld does.
func (v *CameraView) WorldToScreen(point m.Vec2) (m.Vec2, bool) {
	pixel := v.worldToPixel.TransformPoint(point)
	drawnRect := v.drawnRect.Float()
	inside := pixel.X >= drawnRect.X && pixel.X < drawnRect.X+drawnRect.Width && pixel.Y >= drawnRect.Y && pixel.Y < drawnRect.Y+drawnRect.Height
	return pixel.DivS(v.pixelsPerPoint), inside
}

// DrawnRect answers the part of the camera's target its entries draw into, in
// a window's points or a texture's pixels: its viewport, but FitInscribe's
// bars, where ScreenToWorld answers that they do.
func (v *CameraView) DrawnRect() m.Rect {
	pixels := v.drawnRect.Float()
	return m.Rect{
		X:      pixels.X / v.pixelsPerPoint,
		Y:      pixels.Y / v.pixelsPerPoint,
		Width:  pixels.Width / v.pixelsPerPoint,
		Height: pixels.Height / v.pixelsPerPoint,
	}
}

// ScreenToWorldTransform answers the transform ScreenToWorld converts by, for
// a caller that converts points later, as one hit-testing a UI does.
func (v *CameraView) ScreenToWorldTransform() m.Mat2x3 {
	return v.pixelToWorld.Mul(m.Scaling2x3(v.pixelsPerPoint, v.pixelsPerPoint))
}

// PixelsPerUnit answers the target's pixels to a world unit along each of
// the view's axes, fit and zoom together, the two apart under FitStretch
// alone.
func (v *CameraView) PixelsPerUnit() m.Vec2 {
	return v.scale
}

// makeWholeScale answers scale, pixels a unit, as a pixel-perfect camera
// draws it: a whole number, at least 1, rounded up when up is set, as
// FitOverlap's is so that it still covers the viewport, and down otherwise.
// A scale a float32's rounding short of a whole number is that number.
func makeWholeScale(scale float32, up bool) float32 {
	if up {
		return max(float32(math.Ceil(float64(scale)-1e-3)), 1)
	}
	return max(float32(math.Floor(float64(scale)+1e-3)), 1)
}

// appendVisibleEntries appends to visible the entries of layerRun, each its
// drawn entry of drawn at its index, holding its bounds and its batch key's
// clip, in order, that the view does not cull, and answers visible: those
// whose bounds meet its visible rectangle, or the part of it their clip
// holds where they have one, grown by half its snap, the most a snapped
// entry moves. A clip holding no area of the visible rectangle, as one of no
// area holds none, culls its entry.
func (v *CameraView) appendVisibleEntries(visible, layerRun []sortedEntry, drawn []drawnEntry) []sortedEntry {
	visibleRect := v.VisibleRect()
	margin := m.Vec2{X: -v.snap / 2, Y: -v.snap / 2}
	grownVisibleRect := visibleRect.Inset(margin)
	for _, entry := range layerRun {
		cullRect := grownVisibleRect
		entryDrawn := &drawn[entry.entryIndex]
		if clip := entryDrawn.key.clip; clip != (m.Rect{}) {
			// Rectangles that miss intersect in the zero one, which has no
			// area either.
			clipVisibleRect, _ := visibleRect.Intersection(clip)
			if clipVisibleRect.Width == 0 || clipVisibleRect.Height == 0 {
				continue
			}
			cullRect = clipVisibleRect.Inset(margin)
		}
		if entryDrawn.bounds.Intersects(cullRect) {
			visible = append(visible, entry)
		}
	}
	return visible
}

// placeClip answers clip, a rectangle of the world, as the scissor of the
// entries it clips: the bounding box of its corners in the target's pixels
// within drawnRect, each edge rounded half up to a pixel's, so a pixel is
// drawn where its centre lies inside, drawnRect itself for no clip; and
// whether it holds a pixel.
func (v *CameraView) placeClip(clip m.Rect) (m.Recti, bool) {
	if clip == (m.Rect{}) {
		return v.drawnRect, true
	}
	// Rectangles that miss intersect in the zero one, which holds no pixel.
	pixels, _ := v.worldToPixel.TransformRect(clip).Intersection(v.drawnRect.Float())
	low := pixels.Min().AddS(0.5).Floor()
	high := pixels.Max().AddS(0.5).Floor()
	scissor := m.Recti{X: int(low.X), Y: int(low.Y), Width: int(high.X - low.X), Height: int(high.Y - low.Y)}
	if scissor.Width <= 0 || scissor.Height <= 0 {
		return m.Recti{}, false
	}
	return scissor, true
}
