//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// evdevButtonLeft is BTN_LEFT, the evdev code wl_pointer.button carries for
// the left button: BTN_RIGHT, BTN_MIDDLE, BTN_SIDE and BTN_EXTRA follow it,
// in the order of input's keys from KeyMouseLeft to KeyMouse5.
const evdevButtonLeft = 0x110

// waylandAxisUnitsPerLine is how many of wl_pointer.axis's units make a
// line, for a scroll the compositor tells in no steps, as a touchpad's, as
// SDL counts them.
const waylandAxisUnitsPerLine = 10

// waylandPointer is what the connection keeps of the seat's wl_pointer: the
// window it is in and where, the serial of its enter, the buttons held, the
// scroll of the frame being read, and where a warp moved it.
type waylandPointer struct {
	// proxy is the wl_pointer, 0 while the seat has none.
	proxy wayland.Proxy
	// unframed is whether the pointer is older than version 5, which groups
	// no events by frame, so that each axis is a scroll of its own.
	unframed bool
	// window is the window the pointer is in, while inside, at position, in
	// window space.
	window   platform.Window
	inside   bool
	position platform.Point
	// serial is the serial of its last enter, which its cursor is set and
	// it is warped with.
	serial uint32
	// warped is whether a warp moved it to warp since its last motion,
	// whose motion there is dropped.
	warped bool
	warp   platform.Point
	// held are the buttons held in window, a bit each from KeyMouseLeft's.
	held   uint8
	scroll waylandScroll
}

// waylandScroll is the scroll of the frame being read: its lines on each
// axis, whether the compositor told the axis in steps, axis_value120's or
// axis_discrete's, which then stand for its continuous value, and whether
// it told any axis.
type waylandScroll struct {
	lines   platform.Point
	stepped [2]bool
	told    bool
}

// decodePointer handles an event of the pointer's: it follows the window the
// pointer is in and where, the buttons held and the frame's scroll, and adds
// the changes they make to the input changes.
func (c *waylandConnection) decodePointer(event *wayland.Event) {
	switch event.Opcode {
	case wayland.PointerEnter:
		c.enterPointer(event.Uint(0), event.Object(1), readFixedPoint(event.Int(2), event.Int(3)))
	case wayland.PointerLeave:
		c.leavePointer()
	case wayland.PointerMotion:
		c.movePointer(readFixedPoint(event.Int(1), event.Int(2)))
	case wayland.PointerButton:
		c.pressButton(event.Uint(2), event.Uint(3) == wayland.ButtonPressed)
	case wayland.PointerAxis:
		c.pointer.scroll.add(event.Uint(1), readFixed(event.Int(2))/waylandAxisUnitsPerLine, false)
		if c.pointer.unframed {
			c.reportScroll()
		}
	case wayland.PointerAxisDiscrete:
		c.pointer.scroll.add(event.Uint(0), float32(event.Int(1)), true)
	case wayland.PointerAxisValue120:
		c.pointer.scroll.add(event.Uint(0), float32(event.Int(1))/120, true)
	case wayland.PointerFrame:
		c.reportScroll()
	}
}

// followPointer asks the seat for its pointer where capabilities says it has
// one and the connection holds none, with its cursor's devices, and
// releases the one it holds where the seat has none any more, the window it
// was in left and its constraints lifted.
func (c *waylandConnection) followPointer(capabilities uint32) {
	pointer := &c.pointer
	hasPointer := capabilities&wayland.SeatCapabilityPointer != 0
	switch {
	case hasPointer && pointer.proxy == 0:
		pointer.proxy = wayland.GetPointer(c.seat)
		pointer.unframed = wayland.Version(pointer.proxy) < 5
		wayland.Listen(pointer.proxy, waylandPointerTag)
		c.followCursorDevices()
	case !hasPointer && pointer.proxy != 0:
		c.leavePointer()
		c.releaseCursorDevices()
		wayland.ReleasePointer(pointer.proxy)
		pointer.proxy = 0
	}
}

// enterPointer puts the pointer in the window of surface at position, by
// the enter of serial, leaving the window it was in where the compositor
// sent no leave, reports both, and shows the window's cursor. A surface of
// no window open, as one destroyed since, puts it in none.
func (c *waylandConnection) enterPointer(serial uint32, surface wayland.Proxy, position platform.Point) {
	c.leavePointer()
	index := c.findWindowBySurface(surface)
	if index < 0 {
		return
	}
	pointer := &c.pointer
	pointer.window, pointer.inside, pointer.position = c.windows[index].window, true, position
	pointer.serial = serial
	c.keyboard.appendInput(input.Change{Kind: input.ChangePointerEnter, Window: pointer.window, Position: position})
	c.showCursor()
}

// leavePointer takes the pointer from the window it is in, releasing the
// buttons held there, as SDL does, since the compositor sends their
// releases to no window the pointer left, and reports it.
func (c *waylandConnection) leavePointer() {
	pointer := &c.pointer
	if !pointer.inside {
		return
	}
	for bit := range input.KeyMouse5 - input.KeyMouseLeft + 1 {
		if pointer.held&(1<<bit) != 0 {
			c.reportButton(input.KeyMouseLeft+bit, false)
		}
	}
	pointer.held, pointer.inside = 0, false
	c.keyboard.appendInput(input.Change{Kind: input.ChangePointerLeave, Window: pointer.window})
}

// movePointer moves the pointer in the window it is in to position, and
// reports the move, with its motion from where it was. A motion to where a
// warp moved it is the warp's, and moves it with nothing reported, and a
// motion where the window's lock is in force, which moves no pointer, is
// dropped: the lock's moves are the mouse's relative motion.
func (c *waylandConnection) movePointer(position platform.Point) {
	pointer := &c.pointer
	warped := pointer.warped && pointer.warp == position
	pointer.warped = false
	if !pointer.inside || c.pointerLocked() {
		return
	}
	if warped {
		pointer.position = position
		return
	}
	delta := platform.Point{X: position.X - pointer.position.X, Y: position.Y - pointer.position.Y}
	pointer.position = position
	c.keyboard.appendInput(input.Change{Kind: input.ChangePointerMove, Window: pointer.window, Position: position, PointerDelta: delta})
}

// pressButton reports the button of evdev code going down, or up, where
// the pointer is, with the modifiers in force. A button cog names none, and
// one with the pointer in no window, reports nothing.
func (c *waylandConnection) pressButton(code uint32, pressed bool) {
	pointer := &c.pointer
	bit := code - evdevButtonLeft
	if !pointer.inside || bit > uint32(input.KeyMouse5-input.KeyMouseLeft) {
		return
	}
	if pressed {
		pointer.held |= 1 << bit
	} else {
		pointer.held &^= 1 << bit
	}
	c.reportButton(input.KeyMouseLeft+input.Key(bit), pressed)
}

// reportButton reports button going down, or up, where the pointer is,
// with the modifiers in force.
func (c *waylandConnection) reportButton(button input.Key, pressed bool) {
	pointer := &c.pointer
	c.keyboard.appendInput(input.Change{Kind: input.ChangeKey, Window: pointer.window, Key: button, Pressed: pressed, Position: pointer.position, Modifiers: c.keyboard.modifiers()})
}

// reportScroll reports the frame's scroll where the pointer is, with the
// modifiers in force, where the compositor told one and the pointer is in a
// window, and starts the next frame's.
func (c *waylandConnection) reportScroll() {
	pointer := &c.pointer
	if pointer.scroll.told && pointer.inside {
		c.keyboard.appendInput(input.Change{
			Kind:        input.ChangeScroll,
			Window:      pointer.window,
			ScrollDelta: pointer.scroll.lines,
			ScrollLines: true,
			Position:    pointer.position,
			Modifiers:   c.keyboard.modifiers(),
		})
	}
	pointer.scroll = waylandScroll{}
}

// forget forgets window, closed: where the pointer is in it, it is in none,
// with nothing reported. The keyboard's forget drops the changes window had
// yet to report.
func (p *waylandPointer) forget(window platform.Window) {
	if p.inside && p.window == window {
		p.inside, p.held, p.scroll = false, 0, waylandScroll{}
		p.warped = false
	}
}

// add adds lines on axis, an axis of wl_pointer.axis, to the frame's
// scroll, told in steps where stepped is true. A continuous value of an
// axis told in steps is left out: the steps stand for it.
func (s *waylandScroll) add(axis uint32, lines float32, stepped bool) {
	if axis > wayland.AxisHorizontalScroll || !stepped && s.stepped[axis] {
		return
	}
	s.told, s.stepped[axis] = true, s.stepped[axis] || stepped
	if axis == wayland.AxisVerticalScroll {
		s.lines.Y += lines
	} else {
		s.lines.X += lines
	}
}

// readFixed answers v, a wl_fixed_t, of 8 fractional bits.
func readFixed(v int32) float32 { return float32(v) / 256 }

// readFixedPoint answers the point of x and y, wl_fixed_t's.
func readFixedPoint(x, y int32) platform.Point {
	return platform.Point{X: readFixed(x), Y: readFixed(y)}
}
