//go:build amd64 || arm64

package platformnative

import (
	"encoding/binary"
	"math"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// The device the driver makes the pointer's events of: the server's virtual
// core pointer, the master pointer every server has, switched to a
// touchpad as it scrolls, whose scroll valuators are its third and fourth,
// after X and Y, each changing by madeX11ScrollIncrement for a line; and the
// kinds of class, of scroll valuator and of change the XIDeviceChanged of
// the switch tells them by.
const (
	madeX11Device               = 2
	madeX11Touchpad             = 12
	madeX11HorizontalValuator   = 2
	madeX11VerticalValuator     = 3
	madeX11ValuatorCount        = 4
	madeX11ScrollIncrement      = 15
	madeX11ValuatorClass        = 2
	madeX11ScrollClass          = 3
	madeX11ScrollTypeVertical   = 1
	madeX11ScrollTypeHorizontal = 2
	madeX11SlaveSwitch          = 1
)

// madeX11Pointer is the server's pointer the driver makes events of, as the
// server follows it: the plugin it last made one for, the window the
// pointer is in, while inside, and where it is, in window space; the real
// modifiers in force after the last key the driver made, which the
// pointer's events carry, as the server's do; whether the plugin was told
// the touchpad's classes, and since then and since the last enter the
// scroll valuators' values, and those values. The server knows its pointer
// before the client decodes a thing, so the driver keeps it rather than
// read the plugin's, which waits for the pump. It also holds the event made
// last, its storage reused, so that making one allocates nothing.
var madeX11Pointer madeX11PointerState

// madeX11PointerState is what madeX11Pointer holds.
type madeX11PointerState struct {
	plugin               *Plugin
	window               platform.Window
	inside               bool
	position             platform.Point
	modifiers            uint32
	toldTouchpad         bool
	valued               bool
	horizontal, vertical float64
	packet               []byte
}

// MakeX11Cross feeds p's decoder the XIEnter the server sends as the
// pointer enters window, where it was last, or the XILeave as it leaves
// it: an enter first leaves the window the pointer was in, and a leave of
// a window the pointer is not in sends nothing. It answers whether window
// is open in p, and allocates nothing.
func MakeX11Cross(p *Plugin, window platform.Window, entered bool) bool {
	index := p.native.x11.findWindow(window)
	if index < 0 {
		return false
	}
	followMadeX11Pointer(p)
	in := madeX11Pointer.inside && madeX11Pointer.window == window
	switch {
	case entered && !in:
		enterMadeX11Pointer(p, index, madeX11Pointer.position)
	case !entered && in:
		leaveMadeX11Pointer(p)
	}
	return true
}

// MakeX11Motion feeds p's decoder the XIMotion the server sends as the
// pointer moves to position in window, or window's XIEnter there where the
// pointer is elsewhere. It answers whether window is open in p, and
// allocates nothing.
func MakeX11Motion(p *Plugin, window platform.Window, position platform.Point) bool {
	index := p.native.x11.findWindow(window)
	if index < 0 {
		return false
	}
	placeMadeX11Pointer(p, index, position, true)
	return true
}

// MakeX11Button feeds p's decoder the XIButtonPress the server sends as
// button goes down at position in window, or its XIButtonRelease, the
// pointer coming there first, as MakeX11Motion brings it, where it is
// elsewhere. It answers whether window is open in p, and allocates
// nothing.
func MakeX11Button(p *Plugin, window platform.Window, button input.Key, pressed bool, position platform.Point) bool {
	index := p.native.x11.findWindow(window)
	if index < 0 {
		return false
	}
	placeMadeX11Pointer(p, index, position, false)
	kind := uint16(x11.XIButtonRelease)
	if pressed {
		kind = x11.XIButtonPress
	}
	feedX11DeviceEvent(p, index, kind, madeX11Buttons[button-input.KeyMouseLeft], 0, false, false)
	return true
}

// madeX11Buttons are the core buttons of input's mouse keys, from
// KeyMouseLeft to KeyMouse5: left, right, middle, back and forward.
var madeX11Buttons = [...]uint32{1, 3, 2, 8, 9}

// MakeX11Wheel feeds p's decoder what the server sends as the wheel of a
// touchpad turns by lines, X to the right and Y toward the user, with the
// pointer at position in window, which comes there first as for a button:
// the virtual core pointer's XIDeviceChanged to the touchpad, where p was
// not told it, its first XIMotion carrying the scroll valuators' values,
// where p was not told them since, and the XIMotion carrying the values of
// those that turn, Y's alone where neither. It answers whether window is
// open in p, and allocates nothing.
func MakeX11Wheel(p *Plugin, window platform.Window, lines, position platform.Point) bool {
	index := p.native.x11.findWindow(window)
	if index < 0 {
		return false
	}
	placeMadeX11Pointer(p, index, position, false)
	if !madeX11Pointer.toldTouchpad {
		feedX11TouchpadSwitch(p)
		madeX11Pointer.toldTouchpad = true
		madeX11Pointer.valued = false
	}
	if !madeX11Pointer.valued {
		feedX11DeviceEvent(p, index, x11.XIMotion, 0, 0, true, true)
		madeX11Pointer.valued = true
	}
	madeX11Pointer.horizontal += float64(lines.X) * madeX11ScrollIncrement
	madeX11Pointer.vertical += float64(lines.Y) * madeX11ScrollIncrement
	feedX11DeviceEvent(p, index, x11.XIMotion, 0, 0, lines.X != 0, lines.Y != 0 || lines.X == 0)
	return true
}

// placeMadeX11Pointer feeds p's decoder what the server sends as the
// pointer comes to position in the window at index: its XIEnter there
// where it is elsewhere, the window it was in left first, and otherwise its
// XIMotion there where moved is true or it is elsewhere in the window.
func placeMadeX11Pointer(p *Plugin, index int, position platform.Point, moved bool) {
	followMadeX11Pointer(p)
	switch {
	case !madeX11Pointer.inside || madeX11Pointer.window != p.native.x11.windows[index].window:
		leaveMadeX11Pointer(p)
		enterMadeX11Pointer(p, index, position)
	case moved || madeX11Pointer.position != position:
		madeX11Pointer.position = position
		feedX11DeviceEvent(p, index, x11.XIMotion, 0, 0, false, false)
	}
}

// followMadeX11Pointer starts the pointer anew, in no window and at the
// origin, with no modifier in force and the virtual core pointer not
// switched, where the driver makes an event for another plugin than the
// last one, as the server has them for a client connecting.
func followMadeX11Pointer(p *Plugin) {
	if madeX11Pointer.plugin != p {
		madeX11Pointer = madeX11PointerState{plugin: p, packet: madeX11Pointer.packet}
	}
}

// enterMadeX11Pointer feeds p's decoder the XIEnter of the window at index,
// at position, the pointer then in it, whose scroll valuators' values are
// not told it since.
func enterMadeX11Pointer(p *Plugin, index int, position platform.Point) {
	madeX11Pointer.window = p.native.x11.windows[index].window
	madeX11Pointer.inside = true
	madeX11Pointer.position = position
	madeX11Pointer.valued = false
	feedX11Crossing(p, p.native.x11.windows[index].id, x11.XIEnter, x11.XINotifyNormal, makeX11Pixels(p, index, position))
}

// leaveMadeX11Pointer feeds p's decoder the XILeave of the window the
// pointer is in, where it is in one, of its XID, or of none where it closed
// since.
func leaveMadeX11Pointer(p *Plugin) {
	if !madeX11Pointer.inside {
		return
	}
	madeX11Pointer.inside = false
	index := p.native.x11.findWindow(madeX11Pointer.window)
	if index < 0 {
		feedX11Crossing(p, 0, x11.XILeave, x11.XINotifyNormal, [2]uint32{})
		return
	}
	feedX11Crossing(p, p.native.x11.windows[index].id, x11.XILeave, x11.XINotifyNormal, makeX11Pixels(p, index, madeX11Pointer.position))
}

// feedX11Crossing feeds p's decoder an XIEnter or XILeave, by kind, of the
// virtual core pointer, of the window whose XID is id, the pointer at
// pixels, as FP1616s, crossing it in mode, with a button mask of 32 buttons
// none held.
func feedX11Crossing(p *Plugin, id uint32, kind uint16, mode uint8, pixels [2]uint32) {
	le := binary.LittleEndian
	packet := beginX11Event(p, kind)
	packet = le.AppendUint16(packet, madeX11Touchpad) // sourceid
	packet = append(packet, mode, 0)                  // detail
	packet = le.AppendUint32(packet, p.native.x11.conn.Setup().Screen.Root)
	packet = le.AppendUint32(packet, id)
	packet = le.AppendUint32(packet, 0) // child
	packet = le.AppendUint32(packet, pixels[0])
	packet = le.AppendUint32(packet, pixels[1])
	packet = le.AppendUint32(packet, pixels[0])
	packet = le.AppendUint32(packet, pixels[1])
	packet = append(packet, 1, 0)       // same screen, no focus
	packet = le.AppendUint16(packet, 1) // the buttons' mask's length
	packet = appendX11Modifiers(packet)
	packet = le.AppendUint32(packet, 0) // the buttons held
	endX11Event(p, packet)
}

// feedX11DeviceEvent feeds p's decoder an XIButtonPress, XIButtonRelease
// or XIMotion, by kind, of the virtual core pointer from the touchpad, in
// the window at index, of button, with flags, the pointer where it is and
// the modifiers in force, carrying the values of the horizontal and the
// vertical scroll valuators where asked, with a button mask of 32 buttons
// none held.
func feedX11DeviceEvent(p *Plugin, index int, kind uint16, button, flags uint32, horizontal, vertical bool) {
	le := binary.LittleEndian
	pixels := makeX11Pixels(p, index, madeX11Pointer.position)
	packet := beginX11Event(p, kind)
	packet = le.AppendUint32(packet, button) // detail
	packet = le.AppendUint32(packet, p.native.x11.conn.Setup().Screen.Root)
	packet = le.AppendUint32(packet, p.native.x11.windows[index].id)
	packet = le.AppendUint32(packet, 0) // child
	packet = le.AppendUint32(packet, pixels[0])
	packet = le.AppendUint32(packet, pixels[1])
	packet = le.AppendUint32(packet, pixels[0])
	packet = le.AppendUint32(packet, pixels[1])
	packet = le.AppendUint16(packet, 1) // the buttons' mask's length
	packet = le.AppendUint16(packet, 1) // the valuators' mask's length
	packet = le.AppendUint16(packet, madeX11Touchpad)
	packet = le.AppendUint16(packet, 0)
	packet = le.AppendUint32(packet, flags)
	packet = appendX11Modifiers(packet)
	packet = le.AppendUint32(packet, 0) // the buttons held
	var mask uint32
	if horizontal {
		mask |= 1 << madeX11HorizontalValuator
	}
	if vertical {
		mask |= 1 << madeX11VerticalValuator
	}
	packet = le.AppendUint32(packet, mask)
	if horizontal {
		packet = appendFP3232(packet, madeX11Pointer.horizontal)
	}
	if vertical {
		packet = appendFP3232(packet, madeX11Pointer.vertical)
	}
	endX11Event(p, packet)
}

// feedX11TouchpadSwitch feeds p's decoder the XIDeviceChanged the server
// sends as the virtual core pointer switches to the touchpad, telling its
// classes: its four valuators, X, Y and the two scroll valuators, then the
// two scroll valuators' scroll classes.
func feedX11TouchpadSwitch(p *Plugin) {
	le := binary.LittleEndian
	packet := beginX11Event(p, x11.XIDeviceChanged)
	packet = le.AppendUint16(packet, madeX11ValuatorCount+2)
	packet = le.AppendUint16(packet, madeX11Touchpad)
	packet = append(packet, madeX11SlaveSwitch)
	packet = append(packet, 0, 0, 0)    // pad
	packet = le.AppendUint64(packet, 0) // pad
	for valuator := range uint16(madeX11ValuatorCount) {
		packet = le.AppendUint16(packet, madeX11ValuatorClass)
		packet = le.AppendUint16(packet, 11) // its length, in four bytes
		packet = le.AppendUint16(packet, madeX11Touchpad)
		packet = le.AppendUint16(packet, valuator)
		packet = le.AppendUint32(packet, 0) // no label
		packet = appendFP3232(packet, -1)   // min
		packet = appendFP3232(packet, -1)   // max, none
		packet = appendFP3232(packet, 0)    // value
		packet = le.AppendUint32(packet, 0) // resolution
		packet = append(packet, 0, 0, 0, 0) // relative
	}
	for _, scroll := range [...]struct {
		valuator, kind uint16
	}{{madeX11HorizontalValuator, madeX11ScrollTypeHorizontal}, {madeX11VerticalValuator, madeX11ScrollTypeVertical}} {
		packet = le.AppendUint16(packet, madeX11ScrollClass)
		packet = le.AppendUint16(packet, 6) // its length, in four bytes
		packet = le.AppendUint16(packet, madeX11Touchpad)
		packet = le.AppendUint16(packet, scroll.valuator)
		packet = le.AppendUint16(packet, scroll.kind)
		packet = le.AppendUint16(packet, 0)
		packet = le.AppendUint32(packet, 0) // flags
		packet = appendFP3232(packet, madeX11ScrollIncrement)
	}
	endX11Event(p, packet)
}

// beginX11Event starts an XInput 2 event of kind of the virtual core
// pointer, its length left for endX11Event to write, in the event's storage.
func beginX11Event(p *Plugin, kind uint16) []byte {
	le := binary.LittleEndian
	packet := append(madeX11Pointer.packet[:0], x11.KindGenericEvent, p.native.x11.conn.Extensions().XInput.Opcode)
	packet = le.AppendUint16(packet, 0) // the sequence number
	packet = le.AppendUint32(packet, 0) // the length
	packet = le.AppendUint16(packet, kind)
	packet = le.AppendUint16(packet, madeX11Device)
	return le.AppendUint32(packet, 0) // time
}

// endX11Event writes packet's length, in four bytes past the first 32, and
// feeds it to p's decoder as the connection's event handler is told it,
// keeping its storage for the next.
func endX11Event(p *Plugin, packet []byte) {
	binary.LittleEndian.PutUint32(packet[4:], uint32(len(packet)-32)/4)
	madeX11Pointer.packet = packet
	p.native.x11.receive(packet)
}

// appendX11Modifiers appends the modifiers in force, as base, latched,
// locked and effective modifiers, all the effective ones held, and the
// group, the first.
func appendX11Modifiers(packet []byte) []byte {
	le := binary.LittleEndian
	packet = le.AppendUint32(packet, madeX11Pointer.modifiers)
	packet = le.AppendUint32(packet, 0)
	packet = le.AppendUint32(packet, 0)
	packet = le.AppendUint32(packet, madeX11Pointer.modifiers)
	return append(packet, 0, 0, 0, 0)
}

// makeX11Pixels answers position, in the window at index's window space, in
// its pixels, as FP1616s.
func makeX11Pixels(p *Plugin, index int, position platform.Point) [2]uint32 {
	scale := float64(p.native.x11.windows[index].scale)
	return [2]uint32{
		uint32(int32(math.Round(float64(position.X) * scale * 65536))),
		uint32(int32(math.Round(float64(position.Y) * scale * 65536))),
	}
}

// appendFP3232 appends v as a signed number of 32 integral and 32
// fractional bits.
func appendFP3232(packet []byte, v float64) []byte {
	integral := math.Floor(v)
	packet = binary.LittleEndian.AppendUint32(packet, uint32(int32(integral)))
	return binary.LittleEndian.AppendUint32(packet, uint32((v-integral)*(1<<32)))
}
