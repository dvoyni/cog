//go:build amd64 || arm64

package platformnative

import (
	"math"
	"unsafe"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// fixedTolerance is how far from a whole number of 256ths, wl_fixed_t's
// unit, a float32 asked may be to count as one.
const fixedTolerance = 1e-3

// madePointer is the compositor's pointer the driver makes events of, as
// the compositor follows it: the plugin it last made one for, the window
// the pointer is in, while inside, and where it is, in window space. The
// compositor knows where its pointer is before the client decodes a
// thing, so the driver keeps it rather than read the plugin's, which waits
// for the pump. It also holds the arguments of the event made last, made
// once, so that making one allocates nothing.
var madePointer struct {
	plugin    *Plugin
	window    platform.Window
	inside    bool
	position  platform.Point
	arguments [6]uint64
}

// MakeWaylandCross feeds p's dispatcher what the compositor sends as the
// pointer enters window, where it was last, or leaves it, each with its
// frame: an enter first leaves the window the pointer was in, and a leave
// of a window the pointer is not in sends nothing. It answers whether
// window is open in p, and allocates nothing.
func MakeWaylandCross(p *Plugin, window platform.Window, entered bool) bool {
	index := p.native.wayland.findWindow(window)
	if index < 0 {
		return false
	}
	followMadePointer(p)
	in := madePointer.inside && madePointer.window == window
	switch {
	case entered && !in:
		x, _ := makeFixed(madePointer.position.X)
		y, _ := makeFixed(madePointer.position.Y)
		leaveMadePointer(p)
		dispatchPointerEvent(p, wayland.PointerEnter, 0, uint64(p.native.wayland.windows[index].surface), x, y)
		madePointer.window, madePointer.inside = window, true
	case !entered && in:
		leaveMadePointer(p)
	default:
		return true
	}
	endMadePointerFrame(p)
	return true
}

// MakeWaylandMotion feeds p's dispatcher what the compositor sends as the
// mouse moves by delta, the pointer to position in window: the relative
// pointer's motion by delta, unaccelerated and accelerated alike, where
// delta is not zero and the compositor offers relative-pointer, then
// window's enter there where the pointer is elsewhere, and otherwise the
// motion, with its frame. It answers whether window is open in p, and
// whether position and delta are in whole 256ths of a point, wl_fixed_t's
// unit, having made nothing where not. It allocates nothing.
func MakeWaylandMotion(p *Plugin, window platform.Window, position, delta platform.Point) (open, exact bool) {
	open = p.native.wayland.findWindow(window) >= 0
	dx, exactX := makeFixed(delta.X)
	dy, exactY := makeFixed(delta.Y)
	if !exactX || !exactY {
		return open, false
	}
	if open && delta != (platform.Point{}) && p.native.wayland.cursor.relativeManager != 0 {
		madePointer.arguments = [6]uint64{0, 0, dx, dy, dx, dy}
		wayland.Dispatch(waylandRelativePointerTag, uintptr(p.native.wayland.cursor.relative), uintptr(wayland.RelativePointerMotion),
			wayland.RelativePointerInterface.Event(wayland.RelativePointerMotion), uintptr(unsafe.Pointer(&madePointer.arguments)))
	}
	return placeMadePointer(p, window, position, true)
}

// WaylandShownCursor answers the cursor p last gave the pointer, as it
// entered a window or as the window it is in asked another: its shape, and
// whether it is visible. No client can read the cursor back from the
// compositor.
func WaylandShownCursor(p *Plugin) (platform.CursorShape, bool) {
	shown := p.native.wayland.cursor.shown
	return shown.shape, shown.visible
}

// MakeWaylandButton feeds p's dispatcher what the compositor sends as
// button goes down at position in window, or up: wl_pointer.button carries
// no position, so the pointer comes there first, as MakeWaylandMotion
// brings it, where it is elsewhere, then the button, with its frame. It
// answers what MakeWaylandMotion does, and allocates nothing.
func MakeWaylandButton(p *Plugin, window platform.Window, button input.Key, pressed bool, position platform.Point) (open, exact bool) {
	if open, exact = placeMadePointer(p, window, position, false); !open || !exact {
		return open, exact
	}
	state := uint64(wayland.ButtonReleased)
	if pressed {
		state = wayland.ButtonPressed
	}
	dispatchPointerEvent(p, wayland.PointerButton, 0, 0, evdevButtonLeft+uint64(button-input.KeyMouseLeft), state)
	endMadePointerFrame(p)
	return true, true
}

// MakeWaylandWheel feeds p's dispatcher what the compositor sends as the
// wheel turns by lines, X to the right and Y toward the user, with the
// pointer at position in window, which comes there first as for a button:
// for each axis it turns, Y alone where neither, its turn in 120ths of a
// line from the pointer's version 8, in steps from 5 where the lines are
// whole, and as the continuous value, 10 to a line, then the frame. It
// answers whether window is open in p, and whether the turn and position
// are what the pointer's version can carry, having made nothing where not.
// It allocates nothing.
func MakeWaylandWheel(p *Plugin, window platform.Window, lines, position platform.Point) (open, exact bool) {
	version := madePointerVersion(p)
	turns := [...]struct {
		axis  uint64
		lines float32
	}{{wayland.AxisVerticalScroll, lines.Y}, {wayland.AxisHorizontalScroll, lines.X}}
	for _, turn := range turns {
		_, exact := makeFixed(turn.lines * waylandAxisUnitsPerLine)
		_, whole120 := makeWhole(turn.lines * 120)
		if !exact || version >= 8 && !whole120 {
			return p.native.wayland.findWindow(window) >= 0, false
		}
	}
	if open, exact = placeMadePointer(p, window, position, false); !open || !exact {
		return open, exact
	}
	for index, turn := range turns {
		if turn.lines == 0 && (index > 0 || lines.X != 0) {
			continue
		}
		value120, _ := makeWhole(turn.lines * 120)
		steps, whole := makeWhole(turn.lines)
		switch {
		case version >= 8:
			dispatchPointerEvent(p, wayland.PointerAxisValue120, turn.axis, uint64(uint32(value120)))
		case version >= 5 && whole:
			dispatchPointerEvent(p, wayland.PointerAxisDiscrete, turn.axis, uint64(uint32(steps)))
		}
		continuous, _ := makeFixed(turn.lines * waylandAxisUnitsPerLine)
		dispatchPointerEvent(p, wayland.PointerAxis, 0, turn.axis, continuous)
	}
	endMadePointerFrame(p)
	return true, true
}

// placeMadePointer feeds p's dispatcher what the compositor sends as the
// pointer comes to position in window: window's enter there where it is
// elsewhere, the window it was in left first, and otherwise its motion
// there where moved is true or it is elsewhere in window, each with its
// frame. It answers whether window is open in p, and whether position is
// in whole 256ths of a point, having made nothing where not.
func placeMadePointer(p *Plugin, window platform.Window, position platform.Point, moved bool) (open, exact bool) {
	index := p.native.wayland.findWindow(window)
	x, exactX := makeFixed(position.X)
	y, exactY := makeFixed(position.Y)
	if index < 0 || !exactX || !exactY {
		return index >= 0, false
	}
	followMadePointer(p)
	switch {
	case !madePointer.inside || madePointer.window != window:
		leaveMadePointer(p)
		dispatchPointerEvent(p, wayland.PointerEnter, 0, uint64(p.native.wayland.windows[index].surface), x, y)
		madePointer.window, madePointer.inside = window, true
	case moved || madePointer.position != position:
		dispatchPointerEvent(p, wayland.PointerMotion, 0, x, y)
	default:
		return true, true
	}
	madePointer.position = position
	endMadePointerFrame(p)
	return true, true
}

// followMadePointer starts the pointer anew, in no window and at the
// origin, where the driver makes an event for another plugin than the last
// one, as a compositor would have its pointer for a client connecting.
func followMadePointer(p *Plugin) {
	if madePointer.plugin != p {
		madePointer.plugin, madePointer.inside, madePointer.position = p, false, platform.Point{}
	}
}

// leaveMadePointer feeds p's dispatcher the leave of the window the pointer
// is in, where it is in one: of its surface, or of none where it closed
// since, as libwayland gives an object destroyed.
func leaveMadePointer(p *Plugin) {
	if !madePointer.inside {
		return
	}
	var surface wayland.Proxy
	if index := p.native.wayland.findWindow(madePointer.window); index >= 0 {
		surface = p.native.wayland.windows[index].surface
	}
	dispatchPointerEvent(p, wayland.PointerLeave, 0, uint64(surface))
	madePointer.inside = false
}

// endMadePointerFrame feeds p's dispatcher the frame that ends the events
// made since the last, where the pointer's version sends one.
func endMadePointerFrame(p *Plugin) {
	if madePointerVersion(p) >= 5 {
		dispatchPointerEvent(p, wayland.PointerFrame)
	}
}

// madePointerVersion answers the version of p's pointer, as the compositor
// sends it events: its own, or where the seat has none, as weston's
// headless backend, that of libwayland's wl_pointer.
func madePointerVersion(p *Plugin) uint32 {
	if proxy := p.native.wayland.pointer.proxy; proxy != 0 {
		return wayland.Version(proxy)
	}
	return wayland.PointerInterface.Version()
}

// dispatchPointerEvent feeds p's dispatcher the wl_pointer event opcode
// with arguments, as libwayland calls it as the compositor sends it to the
// pointer: no client can make the compositor send it, and weston's
// headless backend has no seat.
func dispatchPointerEvent(p *Plugin, opcode uint32, arguments ...uint64) {
	copy(madePointer.arguments[:], arguments)
	wayland.Dispatch(waylandPointerTag, uintptr(p.native.wayland.pointer.proxy), uintptr(opcode),
		wayland.PointerInterface.Event(opcode), uintptr(unsafe.Pointer(&madePointer.arguments)))
}

// makeFixed answers v as a wl_fixed_t argument, and whether v is in whole
// 256ths, a float32's error aside.
func makeFixed(v float32) (uint64, bool) {
	whole, exact := makeWhole(v * 256)
	return uint64(uint32(whole)), exact
}

// makeWhole answers v rounded, and whether v is that whole number, a
// float32's error aside.
func makeWhole(v float32) (int32, bool) {
	rounded := math.Round(float64(v))
	return int32(rounded), math.Abs(float64(v)-rounded) <= fixedTolerance
}
