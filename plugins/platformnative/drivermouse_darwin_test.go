//go:build amd64 || arm64

package platformnative_test

import (
	"math"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// errFractionalPoints is what Wheel answers for lines a precise scroll
// cannot carry, and errFractionalDelta what Motion answers for a delta the
// window server's fields cannot.
var (
	errFractionalPoints = platformtest.Unsupported("a precise scroll on macOS moves whole points, a tenth of a line each, so only lines in tenths can be made")
	errFractionalDelta  = platformtest.Unsupported("the mouse's delta on macOS is made in whole points")
)

// wholeTolerance is how far from a whole number a float32 asked may be to
// count as one.
const wholeTolerance = 1e-4

// Cross posts the pointer's crossing of the window's content, as its
// tracking area queues it.
func (d *driver) Cross(window platform.Window, entered bool) error {
	native, err := d.native(window)
	if err != nil {
		return err
	}
	return appkit.PostCrossing(native, entered)
}

// Motion posts the mouse's move to position by delta, and answers
// errFractionalDelta for a delta not in whole points.
func (d *driver) Motion(window platform.Window, position, delta platform.Point) error {
	native, err := d.native(window)
	if err != nil {
		return err
	}
	dx, dxWhole := whole(float64(delta.X))
	dy, dyWhole := whole(float64(delta.Y))
	if !dxWhole || !dyWhole {
		return errFractionalDelta
	}
	x, y := locationInWindow(native, position)
	return appkit.PostMouseMove(native, x, y, dx, dy, 0)
}

// Button posts the button's down or up at position, numbered as AppKit
// numbers it from the left button.
func (d *driver) Button(window platform.Window, button input.Key, pressed bool, position platform.Point) error {
	native, err := d.native(window)
	if err != nil {
		return err
	}
	x, y := locationInWindow(native, position)
	return appkit.PostMouseButton(native, int(button-input.KeyMouseLeft), pressed, x, y, 0)
}

// Wheel posts a trackpad's precise scroll of lines at position, Y up as
// AppKit counts it, and answers errFractionalPoints for lines not in
// tenths.
func (d *driver) Wheel(window platform.Window, lines, position platform.Point) error {
	native, err := d.native(window)
	if err != nil {
		return err
	}
	pointsX, xWhole := whole(-appkit.PointsPerLine * float64(lines.X))
	pointsY, yWhole := whole(-appkit.PointsPerLine * float64(lines.Y))
	if !xWhole || !yWhole {
		return errFractionalPoints
	}
	x, y := locationInWindow(native, position)
	return appkit.PostScroll(native, x, y, pointsX, pointsY, 0)
}

// native answers window's NSWindow, or errNotOpen.
func (d *driver) native(window platform.Window) (appkit.Window, error) {
	native, open := platformnative.Native(d.plugin, window)
	if !open {
		return appkit.Window{}, errNotOpen
	}
	return native, nil
}

// whole answers v rounded, and whether v is that whole number, a float32's
// error aside.
func whole(v float64) (int, bool) {
	rounded := math.Round(v)
	return int(rounded), math.Abs(v-rounded) <= wholeTolerance
}

// locationInWindow answers position, in window's window space, as AppKit
// locates it in window: from the content's bottom left.
func locationInWindow(window appkit.Window, position platform.Point) (x, y float64) {
	_, height := window.ContentSize()
	return float64(position.X), height - float64(position.Y)
}
