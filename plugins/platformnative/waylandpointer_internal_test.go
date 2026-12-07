//go:build linux && (amd64 || arm64)

package platformnative

import (
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// The evdev codes of the buttons the tests press, as wl_pointer.button
// carries them.
const (
	evdevButtonRight   = 0x111
	evdevButtonExtra   = 0x114
	evdevButtonForward = 0x115
)

// pointerArguments holds the arguments of the wl_pointer event a test
// sends.
var pointerArguments [4]uint64

// newPointerConnection answers a connection with two windows open, holding
// no compositor, whose pointer is in neither, and whose input source has
// collected its changes once. It skips where libwayland does not load,
// whose wl_pointer table the events are sent by.
func newPointerConnection(t *testing.T) *waylandConnection {
	t.Helper()
	if err := wayland.Load(); err != nil {
		t.Skip(err)
	}
	c := &waylandConnection{windows: []waylandWindow{
		{window: firstWindow, id: 1, surface: firstSurface},
		{window: secondWindow, id: 2, surface: secondSurface},
	}}
	c.keyboard.collected = true
	return c
}

// sendPointer feeds the dispatcher the wl_pointer event opcode with
// arguments, as libwayland calls it as the compositor sends it, and decodes
// it, as the pump does.
func sendPointer(c *waylandConnection, opcode uint32, arguments ...uint64) {
	copy(pointerArguments[:], arguments)
	wayland.Dispatch(waylandPointerTag, uintptr(c.pointer.proxy), uintptr(opcode), wayland.PointerInterface.Event(opcode), uintptr(unsafe.Pointer(&pointerArguments)))
	c.decode()
}

// fixed answers v as a wl_fixed_t argument.
func fixed(v float32) uint64 { return uint64(uint32(int32(v * 256))) }

// integer answers v as an int argument.
func integer(v int32) uint64 { return uint64(uint32(v)) }

// pointerChange answers the change of kind in window at position.
func pointerChange(kind input.ChangeKind, window platform.Window, position platform.Point) input.Change {
	return input.Change{Kind: kind, Window: window, Position: position}
}

// buttonChange answers the change of button going down in the first window
// at position, or up, with modifiers in force.
func buttonChange(button input.Key, pressed bool, position platform.Point, modifiers input.Modifiers) input.Change {
	return input.Change{Kind: input.ChangeKey, Window: firstWindow, Key: button, Pressed: pressed, Position: position, Modifiers: modifiers}
}

// scrollChange answers the change of a scroll by lines in the first window
// at position, with modifiers in force.
func scrollChange(lines, position platform.Point, modifiers input.Modifiers) input.Change {
	return input.Change{Kind: input.ChangeScroll, Window: firstWindow, ScrollDelta: lines, ScrollLines: true, Position: position, Modifiers: modifiers}
}

func TestThePointerEntersMovesInAndLeavesTheWindowsUnderIt(t *testing.T) {
	c := newPointerConnection(t)

	sendPointer(c, wayland.PointerEnter, 0, uint64(firstSurface), fixed(1.5), fixed(2))
	sendPointer(c, wayland.PointerFrame)
	sendPointer(c, wayland.PointerMotion, 0, fixed(3), fixed(4.25))
	sendPointer(c, wayland.PointerFrame)
	sendPointer(c, wayland.PointerLeave, 0, uint64(firstSurface))
	sendPointer(c, wayland.PointerEnter, 0, uint64(secondSurface), fixed(5), fixed(6))
	sendPointer(c, wayland.PointerFrame)

	move := pointerChange(input.ChangePointerMove, firstWindow, platform.Point{X: 3, Y: 4.25})
	move.PointerDelta = platform.Point{X: 1.5, Y: 2.25}
	checkChanges(t, c, "the pointer crossing from the first window to the second",
		pointerChange(input.ChangePointerEnter, firstWindow, platform.Point{X: 1.5, Y: 2}),
		move,
		input.Change{Kind: input.ChangePointerLeave, Window: firstWindow},
		pointerChange(input.ChangePointerEnter, secondWindow, platform.Point{X: 5, Y: 6}))
}

func TestAnEnterWithoutTheLeaveBeforeItLeavesTheWindowThePointerWasIn(t *testing.T) {
	c := newPointerConnection(t)
	sendPointer(c, wayland.PointerEnter, 0, uint64(firstSurface), fixed(1), fixed(2))
	takeKeyboardChanges(c)

	sendPointer(c, wayland.PointerEnter, 0, uint64(secondSurface), fixed(3), fixed(4))
	sendPointer(c, wayland.PointerEnter, 0, 0, 0, 0)
	sendPointer(c, wayland.PointerMotion, 0, fixed(5), fixed(6))

	checkChanges(t, c, "an enter of the second window, then of a surface destroyed since, and a motion",
		input.Change{Kind: input.ChangePointerLeave, Window: firstWindow},
		pointerChange(input.ChangePointerEnter, secondWindow, platform.Point{X: 3, Y: 4}),
		input.Change{Kind: input.ChangePointerLeave, Window: secondWindow})
}

func TestEachButtonIsReportedWhereThePointerIsWithTheModifiersInForce(t *testing.T) {
	c := newPointerConnection(t)
	c.keyboard.effective = xkbShift
	sendPointer(c, wayland.PointerEnter, 0, uint64(firstSurface), fixed(10), fixed(20))
	takeKeyboardChanges(c)
	at := platform.Point{X: 10, Y: 20}

	for code := uint32(evdevButtonLeft); code <= evdevButtonForward; code++ {
		sendPointer(c, wayland.PointerButton, 0, 0, uint64(code), wayland.ButtonPressed)
		sendPointer(c, wayland.PointerFrame)
	}
	sendPointer(c, wayland.PointerButton, 0, 0, evdevButtonRight, wayland.ButtonReleased)

	checkChanges(t, c, "each button pressed, BTN_FORWARD's too, and the right released",
		buttonChange(input.KeyMouseLeft, true, at, input.ModifierShift),
		buttonChange(input.KeyMouseRight, true, at, input.ModifierShift),
		buttonChange(input.KeyMouseMiddle, true, at, input.ModifierShift),
		buttonChange(input.KeyMouse4, true, at, input.ModifierShift),
		buttonChange(input.KeyMouse5, true, at, input.ModifierShift),
		buttonChange(input.KeyMouseRight, false, at, input.ModifierShift))
}

func TestTheLeaveReleasesTheButtonsHeld(t *testing.T) {
	c := newPointerConnection(t)
	sendPointer(c, wayland.PointerEnter, 0, uint64(firstSurface), fixed(1), fixed(2))
	sendPointer(c, wayland.PointerButton, 0, 0, evdevButtonRight, wayland.ButtonPressed)
	sendPointer(c, wayland.PointerButton, 0, 0, evdevButtonExtra, wayland.ButtonPressed)
	sendPointer(c, wayland.PointerButton, 0, 0, evdevButtonRight, wayland.ButtonReleased)
	takeKeyboardChanges(c)

	sendPointer(c, wayland.PointerLeave, 0, uint64(firstSurface))

	checkChanges(t, c, "a leave with KeyMouse5 held",
		buttonChange(input.KeyMouse5, false, platform.Point{X: 1, Y: 2}, 0),
		input.Change{Kind: input.ChangePointerLeave, Window: firstWindow})
}

func TestAPointerInNoWindowReportsNothing(t *testing.T) {
	c := newPointerConnection(t)

	sendPointer(c, wayland.PointerMotion, 0, fixed(3), fixed(4))
	sendPointer(c, wayland.PointerButton, 0, 0, evdevButtonRight, wayland.ButtonPressed)
	sendPointer(c, wayland.PointerAxisValue120, wayland.AxisVerticalScroll, integer(120))
	sendPointer(c, wayland.PointerFrame)
	sendPointer(c, wayland.PointerLeave, 0, uint64(firstSurface))

	checkChanges(t, c, "a motion, a button, a scroll and a leave outside every window")
}

func TestAFramesScrollIsOneInLinesFromItsValue120OrSteps(t *testing.T) {
	c := newPointerConnection(t)
	c.keyboard.effective, c.keyboard.locked = xkbControl|xkbLock, xkbLock
	sendPointer(c, wayland.PointerEnter, 0, uint64(firstSurface), fixed(10), fixed(20))
	takeKeyboardChanges(c)
	at := platform.Point{X: 10, Y: 20}
	modifiers := input.ModifierControl | input.ModifierCapsLock

	sendPointer(c, wayland.PointerAxisSource, 0)
	sendPointer(c, wayland.PointerAxisValue120, wayland.AxisVerticalScroll, integer(60))
	sendPointer(c, wayland.PointerAxis, 0, wayland.AxisVerticalScroll, fixed(7.5))
	sendPointer(c, wayland.PointerAxisValue120, wayland.AxisHorizontalScroll, integer(-240))
	sendPointer(c, wayland.PointerAxis, 0, wayland.AxisHorizontalScroll, fixed(-30))
	sendPointer(c, wayland.PointerFrame)
	sendPointer(c, wayland.PointerAxisDiscrete, wayland.AxisVerticalScroll, integer(-3))
	sendPointer(c, wayland.PointerAxis, 0, wayland.AxisVerticalScroll, fixed(-45))
	sendPointer(c, wayland.PointerFrame)
	sendPointer(c, wayland.PointerFrame)

	checkChanges(t, c, "a diagonal turn in 120ths of a line, one in steps, and an empty frame",
		scrollChange(platform.Point{X: -2, Y: 0.5}, at, modifiers),
		scrollChange(platform.Point{Y: -3}, at, modifiers))
}

func TestAContinuousScrollIsATenthOfALineAUnit(t *testing.T) {
	c := newPointerConnection(t)
	sendPointer(c, wayland.PointerEnter, 0, uint64(firstSurface), 0, 0)
	takeKeyboardChanges(c)

	sendPointer(c, wayland.PointerAxis, 0, wayland.AxisVerticalScroll, fixed(25))
	sendPointer(c, wayland.PointerAxisStop, 0, wayland.AxisHorizontalScroll)
	sendPointer(c, wayland.PointerFrame)

	checkChanges(t, c, "a touchpad's scroll of 25 units", scrollChange(platform.Point{Y: 2.5}, platform.Point{}, 0))
}

func TestAPointerWithoutFramesScrollsAtEachAxis(t *testing.T) {
	c := newPointerConnection(t)
	c.pointer.unframed = true
	sendPointer(c, wayland.PointerEnter, 0, uint64(firstSurface), 0, 0)
	takeKeyboardChanges(c)

	sendPointer(c, wayland.PointerAxis, 0, wayland.AxisVerticalScroll, fixed(10))
	sendPointer(c, wayland.PointerAxis, 0, wayland.AxisHorizontalScroll, fixed(-5))

	checkChanges(t, c, "two axes of a pointer older than version 5",
		scrollChange(platform.Point{Y: 1}, platform.Point{}, 0),
		scrollChange(platform.Point{X: -0.5}, platform.Point{}, 0))
}

func TestClosingTheWindowUnderThePointerDropsItsChanges(t *testing.T) {
	c := newPointerConnection(t)
	sendPointer(c, wayland.PointerEnter, 0, uint64(firstSurface), 0, 0)
	sendPointer(c, wayland.PointerButton, 0, 0, evdevButtonRight, wayland.ButtonPressed)

	c.pointer.forget(firstWindow)
	c.keyboard.forget(firstWindow)
	sendPointer(c, wayland.PointerMotion, 0, fixed(3), fixed(4))
	sendPointer(c, wayland.PointerLeave, 0, 0)

	checkChanges(t, c, "the close of the window under the pointer, and a motion and a leave after it")
}
