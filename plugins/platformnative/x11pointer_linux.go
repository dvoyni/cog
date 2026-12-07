//go:build amd64 || arm64

package platformnative

import (
	"slices"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// The core buttons a wheel turns a line by, one press each, as a mouse
// without scroll valuators sends them: up, down, left and right.
const (
	x11ButtonWheelUp    = 4
	x11ButtonWheelDown  = 5
	x11ButtonWheelLeft  = 6
	x11ButtonWheelRight = 7
)

// x11ButtonKeys are input's keys of the core buttons from 1, KeyUnknown for
// one that is none of the mouse's keys: left, middle and right, the
// wheel's, two unnamed, and back and forward, as SDL maps them.
var x11ButtonKeys = [...]input.Key{
	1: input.KeyMouseLeft,
	2: input.KeyMouseMiddle,
	3: input.KeyMouseRight,
	8: input.KeyMouse4,
	9: input.KeyMouse5,
}

// x11WheelLines are the lines each of the wheel's buttons scrolls by, from
// x11ButtonWheelUp's.
var x11WheelLines = [...]platform.Point{{Y: -1}, {Y: 1}, {X: -1}, {X: 1}}

// x11Pointer is what X11's connection keeps of the pointer: the window it
// last entered or moved in, and where, in window space, and each master
// pointer's scroll valuators.
type x11Pointer struct {
	window   platform.Window
	position platform.Point
	devices  []x11PointerDevice
}

// x11PointerDevice is a master pointer the server tells the plugin of: its
// device ID, and its scroll valuators, those of the device it was last
// switched to.
type x11PointerDevice struct {
	id              uint16
	scrollValuators []x11ScrollValuator
}

// x11ScrollValuator is a scroll valuator of a master pointer's, and its
// value as an event last carried it, while known: since the device was
// switched and since the pointer last entered a window, the first value an
// event carries is only where the next ones scroll from, as SDL takes it,
// since the valuator may have moved over another client's windows.
type x11ScrollValuator struct {
	class x11.ScrollClass
	value float64
	known bool
}

// startPointer reads, as the connection starts, waiting for the server's
// answer, the scroll valuators of each master pointer. A server with no
// XInput 2 reports no pointer.
func (c *x11Connection) startPointer() error {
	if !c.conn.Extensions().XInput.Present {
		return nil
	}
	if err := c.conn.QueryMasterDevices(func(_ uint64, reply []byte) {
		devices := x11.DeviceListOf(reply)
		for {
			id, classes, ok := devices.Next()
			if !ok {
				return
			}
			c.readScrollValuators(id, classes)
		}
	}, 0); err != nil {
		return err
	}
	return c.conn.Sync()
}

// receivePointerEvent handles packet, an XInput 2 event: the pointer's
// crossings, moves, buttons and scrolls in the windows open, and a master
// pointer's scroll valuators changing.
func (c *x11Connection) receivePointerEvent(packet []byte) {
	switch kind := x11.XInputEventKind(packet); kind {
	case x11.XIEnter, x11.XILeave:
		c.receiveCrossing(kind == x11.XIEnter, x11.CrossingOf(packet))
	case x11.XIMotion:
		c.receiveMotion(packet)
	case x11.XIButtonPress, x11.XIButtonRelease:
		c.receiveButton(kind == x11.XIButtonPress, x11.DeviceEventOf(packet))
	case x11.XIDeviceChanged:
		c.readScrollValuators(x11.DeviceChangedOf(packet))
	}
}

// receiveCrossing reports the pointer entering a window open, where
// entered is true, or leaving it, as crossing tells. A crossing made by a
// grab taking the pointer or giving it back is none, and is dropped, as SDL
// drops it. An enter makes every scroll valuator's next value only where
// the following ones scroll from.
func (c *x11Connection) receiveCrossing(entered bool, crossing x11.Crossing) {
	index := c.findWindowByID(crossing.Window)
	if index < 0 || crossing.Mode != x11.XINotifyNormal && crossing.Mode != x11.XINotifyWhileGrabbed {
		return
	}
	window := c.windows[index].window
	if !entered {
		c.inputChanges = append(c.inputChanges, input.Change{Kind: input.ChangePointerLeave, Window: window})
		return
	}
	pointer := &c.pointer
	pointer.window = window
	pointer.position = c.makeWindowPoint(index, crossing.X, crossing.Y)
	for device := range pointer.devices {
		for valuator := range pointer.devices[device].scrollValuators {
			pointer.devices[device].scrollValuators[valuator].known = false
		}
	}
	c.inputChanges = append(c.inputChanges, input.Change{Kind: input.ChangePointerEnter, Window: window, Position: pointer.position})
}

// receiveMotion reports packet, an XIMotion in a window open: the pointer's
// move, where it moved, with its motion from where it was in the window,
// then the scroll its scroll valuators made, in lines, unless the server
// emulated them from a wheel's buttons, which scroll themselves. No move is
// reported in the window the pointer is locked in, whose raw motion moves
// it, nor for the motion a warp made, which takes the pointer where the
// warp put it.
func (c *x11Connection) receiveMotion(packet []byte) {
	event := x11.DeviceEventOf(packet)
	index := c.findWindowByID(event.Window)
	if index < 0 {
		return
	}
	pointer := &c.pointer
	window := c.windows[index].window
	position := c.makeWindowPoint(index, event.X, event.Y)
	switch {
	case c.cursor.locked && event.Window == c.cursor.held:
		// Its raw motion moves it, the pointer kept in place.
	case c.dropsWarpMotion(event.Window, float64(event.X), float64(event.Y)):
		pointer.window = window
		pointer.position = position
	case window != pointer.window || position != pointer.position:
		var delta platform.Point
		if window == pointer.window {
			delta = platform.Point{X: position.X - pointer.position.X, Y: position.Y - pointer.position.Y}
		}
		pointer.window = window
		pointer.position = position
		c.inputChanges = append(c.inputChanges, input.Change{Kind: input.ChangePointerMove, Window: window, Position: position, PointerDelta: delta})
	}
	device := c.findPointerDevice(event.Device)
	if device < 0 {
		return
	}
	var lines platform.Point
	for valuator := range pointer.devices[device].scrollValuators {
		scroll := &pointer.devices[device].scrollValuators[valuator]
		value, carried := x11.ValuatorOf(packet, scroll.class.Valuator)
		if !carried {
			continue
		}
		if scroll.known && event.Flags&x11.XIPointerEmulated == 0 {
			turned := float32((value - scroll.value) / scroll.class.Increment)
			if scroll.class.Horizontal {
				lines.X += turned
			} else {
				lines.Y += turned
			}
		}
		scroll.value = value
		scroll.known = true
	}
	if lines != (platform.Point{}) {
		c.reportScroll(window, lines, position, event.Modifiers)
	}
}

// receiveButton reports event, a button of the mouse's going down in a
// window open, or up, where it went, with the modifiers in force, as a
// press of a wheel's button is a scroll by a line. A wheel's button the
// server emulated from scroll valuators, which scroll themselves, is
// dropped, as is a button that is none of the mouse's keys.
func (c *x11Connection) receiveButton(pressed bool, event x11.DeviceEvent) {
	index := c.findWindowByID(event.Window)
	if index < 0 {
		return
	}
	pointer := &c.pointer
	pointer.window = c.windows[index].window
	pointer.position = c.makeWindowPoint(index, event.X, event.Y)
	if event.Button >= x11ButtonWheelUp && event.Button <= x11ButtonWheelRight {
		if !pressed || event.Flags&x11.XIPointerEmulated != 0 {
			return
		}
		c.reportScroll(pointer.window, x11WheelLines[event.Button-x11ButtonWheelUp], pointer.position, event.Modifiers)
		return
	}
	if event.Button >= uint32(len(x11ButtonKeys)) || x11ButtonKeys[event.Button] == input.KeyUnknown {
		return
	}
	c.inputChanges = append(c.inputChanges, input.Change{
		Kind:      input.ChangeKey,
		Window:    pointer.window,
		Key:       x11ButtonKeys[event.Button],
		Pressed:   pressed,
		Position:  pointer.position,
		Modifiers: c.keyboard.modifiers(event.Modifiers),
	})
}

// reportScroll reports a scroll by lines over window at position, with the
// modifiers modifiers, an event's, hold in force.
func (c *x11Connection) reportScroll(window platform.Window, lines, position platform.Point, modifiers uint32) {
	c.inputChanges = append(c.inputChanges, input.Change{
		Kind:        input.ChangeScroll,
		Window:      window,
		ScrollDelta: lines,
		ScrollLines: true,
		Position:    position,
		Modifiers:   c.keyboard.modifiers(modifiers),
	})
}

// readScrollValuators keeps classes' scroll valuators as those of the
// master pointer whose ID is id, each value not known yet.
func (c *x11Connection) readScrollValuators(id uint16, classes x11.DeviceClasses) {
	pointer := &c.pointer
	index := c.findPointerDevice(id)
	if index < 0 {
		index = len(pointer.devices)
		pointer.devices = append(pointer.devices, x11PointerDevice{id: id})
	}
	device := &pointer.devices[index]
	device.scrollValuators = device.scrollValuators[:0]
	for {
		class, ok := classes.NextScrollClass()
		if !ok {
			return
		}
		if class.Increment != 0 {
			device.scrollValuators = append(device.scrollValuators, x11ScrollValuator{class: class})
		}
	}
}

// findPointerDevice answers the index in the pointer's devices of the
// master pointer whose ID is id, or -1.
func (c *x11Connection) findPointerDevice(id uint16) int {
	return slices.IndexFunc(c.pointer.devices, func(device x11PointerDevice) bool { return device.id == id })
}

// makeWindowPoint answers the point at x and y in the pixels of the window
// at index, in its window space.
func (c *x11Connection) makeWindowPoint(index int, x, y float32) platform.Point {
	scale := c.windows[index].scale
	return platform.Point{X: x / scale, Y: y / scale}
}
