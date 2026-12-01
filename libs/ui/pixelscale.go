package ui

import (
	"math"

	"github.com/dvoyni/cog/libs/m"
)

// roundingTolerance is how far from a whole number arithmetic may leave a
// length in pixels that still counts as that number.
const roundingTolerance = 0.001

// stickOutTolerance is how far past what holds it, in pixels, arithmetic may
// leave an element that still counts as fitting there. It is the wider of the
// two, a place being the sum of many lengths.
const stickOutTolerance = 0.01

// pixelScale is how layout, which works in the screen's framebuffer pixels, comes
// by them from units and makes them whole. It is small, being passed to every
// length layout resolves.
type pixelScale struct {
	pixelsPerUnit float32
	// floatingPoint is whether lengths and places stay as arithmetic leaves
	// them, none made whole.
	floatingPoint bool
}

// roundUp makes a length in pixels whole, rounding it up, as what the author or
// the content gives is.
func (scale pixelScale) roundUp(length float32) float32 {
	if scale.floatingPoint {
		return length
	}
	return float32(math.Ceil(float64(length) - roundingTolerance))
}

// roundDown makes a length in pixels whole, rounding it down.
func (scale pixelScale) roundDown[L float32 | float64](length L) L {
	if scale.floatingPoint {
		return length
	}
	return L(math.Floor(float64(length) + roundingTolerance))
}

// roundUpToPixels answers a length given in units, by the author or a visual, as
// layout holds it: in pixels, rounded up.
func (scale pixelScale) roundUpToPixels(length float32) float32 {
	return scale.roundUp(length * scale.pixelsPerUnit)
}

// roundDownToPixels answers the length of a screen, given in units, in the whole
// pixels it has, so that what it gives splits into them.
func (scale pixelScale) roundDownToPixels(length float32) float32 {
	return scale.roundDown(length * scale.pixelsPerUnit)
}

// scaleLengthToUnits answers a length of layout's in units, as a visual is told
// it. The thousandth of a pixel roundUp may have taken off is given back, so
// that a visual is never told less than it asked for, which text wrapped at its
// own width could not bear.
func (scale pixelScale) scaleLengthToUnits(pixels float32) float32 {
	if pixels == 0 {
		return 0
	}
	return float32((float64(pixels) + roundingTolerance) / float64(scale.pixelsPerUnit))
}

// roundRectToPixels answers a rectangle given in units in pixels, each of its sides rounded to the
// nearest, so that those that meet still do.
func (scale pixelScale) roundRectToPixels(rect m.Rect) m.Rect {
	left := scale.roundToNearestPixel(rect.X)
	top := scale.roundToNearestPixel(rect.Y)
	return m.Rect{
		X:      left,
		Y:      top,
		Width:  scale.roundToNearestPixel(rect.X+rect.Width) - left,
		Height: scale.roundToNearestPixel(rect.Y+rect.Height) - top,
	}
}

// roundToNearestPixel answers a length given in units, as how far content is scrolled is, in
// pixels, rounded to the nearest.
func (scale pixelScale) roundToNearestPixel(length float32) float32 {
	length *= scale.pixelsPerUnit
	if scale.floatingPoint {
		return length
	}
	return float32(math.Round(float64(length)))
}
