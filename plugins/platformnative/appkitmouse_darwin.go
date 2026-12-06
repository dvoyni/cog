//go:build amd64 || arm64

package platformnative

import (
	"math"
	"slices"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// mouseButtonCount is how many of the mouse's buttons input names, from
// KeyMouseLeft to KeyMouse5, in the order of AppKit's button numbers.
const mouseButtonCount = int(input.KeyMouse5-input.KeyMouseLeft) + 1

// readMouse reports event, which the pump dequeued before handing it on,
// from the next AppendChanges where it is the mouse's in a window open and
// AppendChanges has run once, as SDL reads it:
//   - the pointer's crossings of the window's content, which its tracking
//     area queues, the pointer entering where the event is;
//   - a move inside the content, and any drag, which stays with the window
//     the button went down in, with the mouse's delta;
//   - a button pressed inside the content, never on the title bar, and its
//     release wherever it is, with the modifiers in force;
//   - a scroll inside the content, in lines with the modifiers in force: a
//     precise scroll's points a tenth of a line each, and another scroll's
//     lines rounded away from zero, so a wheel's notch is a line.
//
// Positions are in window space, the content's points from its top left.
// A button AppKit numbers past KeyMouse5 reports nothing.
func (state *nativeState) readMouse(event uintptr) {
	if !state.inputCollected {
		return
	}
	eventType := appkit.TypeOf(event)
	if !eventType.IsMouse() {
		return
	}
	window := appkit.WindowOf(event)
	index := slices.IndexFunc(state.windows, func(open appKitWindow) bool { return open.native.Is(window) })
	if index < 0 {
		return
	}
	open := &state.windows[index]
	position, inside := contentPoint(open.native, event)
	change := input.Change{Window: open.window, Position: position}
	switch eventType {
	case appkit.EventMouseEntered:
		change.Kind = input.ChangePointerEnter
	case appkit.EventMouseExited:
		change = input.Change{Kind: input.ChangePointerLeave, Window: open.window}
	case appkit.EventMouseMoved, appkit.EventLeftMouseDragged, appkit.EventRightMouseDragged, appkit.EventOtherMouseDragged:
		if !inside && eventType == appkit.EventMouseMoved {
			return
		}
		dx, dy := appkit.MouseDelta(event)
		change.Kind, change.PointerDelta = input.ChangePointerMove, platform.Point{X: float32(dx), Y: float32(dy)}
	case appkit.EventScrollWheel:
		if !inside {
			return
		}
		change.Kind, change.ScrollDelta, change.ScrollLines = input.ChangeScroll, scrollLines(event), true
		change.Modifiers = modifiers(appkit.ModifierFlagsOf(event))
	default:
		button := appkit.ButtonNumber(event)
		if button >= mouseButtonCount {
			return
		}
		held := uint8(1) << button
		pressed := eventType == appkit.EventLeftMouseDown || eventType == appkit.EventRightMouseDown || eventType == appkit.EventOtherMouseDown
		if pressed {
			if !inside {
				return
			}
			open.buttons |= held
		} else {
			if open.buttons&held == 0 {
				return
			}
			open.buttons &^= held
		}
		change.Kind, change.Key, change.Pressed = input.ChangeKey, input.KeyMouseLeft+input.Key(button), pressed
		change.Modifiers = modifiers(appkit.ModifierFlagsOf(event))
	}
	state.inputChanges = append(state.inputChanges, change)
}

// contentPoint answers where event is in window's content, in window space,
// and whether it is inside the content, as NSMouseInRect tells it.
func contentPoint(window appkit.Window, event uintptr) (position platform.Point, inside bool) {
	x, y := appkit.LocationInWindow(event)
	width, height := window.ContentSize()
	y = height - y
	return platform.Point{X: float32(x), Y: float32(y)}, x >= 0 && x < width && y >= 0 && y < height
}

// scrollLines answers the lines of the scroll event, X to the right and Y
// toward the user, as SDL counts them: a precise scroll's points a tenth of
// a line each, and another scroll's lines rounded away from zero.
func scrollLines(event uintptr) platform.Point {
	if appkit.HasPreciseScrollingDeltas(event) {
		dx, dy := appkit.ScrollingDelta(event)
		return platform.Point{X: float32(-dx / appkit.PointsPerLine), Y: float32(-dy / appkit.PointsPerLine)}
	}
	dx, dy := appkit.MouseDelta(event)
	return platform.Point{X: float32(awayFromZero(-dx)), Y: float32(awayFromZero(-dy))}
}

// awayFromZero answers v rounded to the whole number away from zero.
func awayFromZero(v float64) float64 {
	if v < 0 {
		return math.Floor(v)
	}
	return math.Ceil(v)
}

// modifiers answers the input.Modifiers of AppKit's flags. macOS has no Num
// Lock.
func modifiers(flags appkit.ModifierFlags) input.Modifiers {
	var modifiers input.Modifiers
	for _, pair := range modifierFlags {
		if flags&pair.flag != 0 {
			modifiers |= pair.modifier
		}
	}
	return modifiers
}

// modifierFlags pairs each of AppKit's modifier flags with the
// input.Modifiers it is.
var modifierFlags = [...]struct {
	flag     appkit.ModifierFlags
	modifier input.Modifiers
}{
	{appkit.FlagShift, input.ModifierShift},
	{appkit.FlagControl, input.ModifierControl},
	{appkit.FlagOption, input.ModifierAlt},
	{appkit.FlagCommand, input.ModifierSuper},
	{appkit.FlagCapsLock, input.ModifierCapsLock},
}
