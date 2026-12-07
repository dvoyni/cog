package x11

import (
	"encoding/binary"
	"errors"
)

// The XInput 2 requests the plugin makes, each its minor opcode.
const (
	xiSelectEvents = 46
	xiQueryDevice  = 48
)

// xiAllMasterDevices is the device ID that stands for every master device,
// the pointers and keyboards clients see, in a selection and a query.
const xiAllMasterDevices = 1

// The kinds of XInput 2 event the plugin selects, an event's type as
// XInputEventKind answers it.
const (
	XIDeviceChanged = 1
	XIButtonPress   = 4
	XIButtonRelease = 5
	XIMotion        = 6
	XIEnter         = 7
	XILeave         = 8
)

// The modes of an XIEnter or an XILeave that are the pointer crossing a
// window: the others are a grab taking the pointer, or giving it back.
const (
	XINotifyNormal       = 0
	XINotifyWhileGrabbed = 3
)

// XIPointerEmulated is the flag of a device event the server emulated from
// another: a scroll's button from its scroll valuators' motion, or their
// motion from a wheel's button.
const XIPointerEmulated = 1 << 16

// The classes of a device's that are a valuator and a scroll valuator, and
// a scroll valuator's type that scrolls horizontally rather than
// vertically.
const (
	xiValuatorClass        = 2
	xiScrollClass          = 3
	xiScrollTypeHorizontal = 2
)

// ErrNoXInput is what an XInput 2 request answers where the server has no
// XInput 2, or refused its version.
var ErrNoXInput = errors.New("x11: the server has no XInput 2")

// SelectPointerEvents sends XISelectEvents, selecting on window every
// master pointer's crossings, motion and buttons, as XInput 2's events
// IsXInputEvent tells, and the changes of its classes, its scroll valuators
// among them, as the server switches it to another device. The window's
// core events of the same kinds stop for the connection.
func (c *Conn) SelectPointerEvents(window uint32) error {
	if !c.extensions.XInput.Present {
		return ErrNoXInput
	}
	e := c.Begin(c.extensions.XInput.Opcode, xiSelectEvents)
	e.Uint32(window)
	e.Uint16(1) // one mask
	e.Pad(2)
	e.Uint16(xiAllMasterDevices)
	e.Uint16(1) // the mask's length, in four bytes
	e.Uint32(1<<XIDeviceChanged | 1<<XIButtonPress | 1<<XIButtonRelease | 1<<XIMotion | 1<<XIEnter | 1<<XILeave)
	_, err := c.Send()
	return err
}

// QueryMasterDevices sends XIQueryDevice for every master device, whose
// reply, told to handler, given tag, DeviceListOf and AbsolutePointersOf
// read.
func (c *Conn) QueryMasterDevices(handler ReplyHandler, tag uint64) error {
	if !c.extensions.XInput.Present {
		return ErrNoXInput
	}
	e := c.Begin(c.extensions.XInput.Opcode, xiQueryDevice)
	e.Uint16(xiAllMasterDevices)
	e.Pad(2)
	_, err := c.Call(handler, tag)
	return err
}

// IsXInputEvent answers whether packet, an event, is one of XInput 2's, the
// extension present.
func (c *Conn) IsXInputEvent(packet []byte) bool {
	x := &c.extensions.XInput
	return x.Present && EventCode(packet) == KindGenericEvent && packet[1] == x.Opcode
}

// XInputEventKind answers the kind of XInput 2 event packet holds, one
// IsXInputEvent tells XInput 2's: XIMotion or XIEnter among them.
func XInputEventKind(packet []byte) uint16 { return binary.LittleEndian.Uint16(packet[8:]) }

// A DeviceEvent is an XIButtonPress, an XIButtonRelease or an XIMotion of a
// master pointer, in the window under the pointer or the one grabbing it.
type DeviceEvent struct {
	Device uint16
	// Button is a press's or a release's button, from 1, the left.
	Button uint32
	Window uint32
	// X and Y are where the pointer is, in Window's pixels.
	X, Y  float32
	Flags uint32
	// Modifiers are the effective modifiers in force, as a core event's
	// state's low byte holds the real ones.
	Modifiers uint32
}

// DeviceEventOf reads the DeviceEvent packet holds, an XInput 2 event of
// kind XIButtonPress, XIButtonRelease or XIMotion.
func DeviceEventOf(packet []byte) DeviceEvent {
	le := binary.LittleEndian
	return DeviceEvent{
		Device:    le.Uint16(packet[10:]),
		Button:    le.Uint32(packet[16:]),
		Window:    le.Uint32(packet[24:]),
		X:         readFP1616(le.Uint32(packet[40:])),
		Y:         readFP1616(le.Uint32(packet[44:])),
		Flags:     le.Uint32(packet[56:]),
		Modifiers: le.Uint32(packet[72:]),
	}
}

// ValuatorOf answers the value of the valuator numbered number that packet,
// a DeviceEvent's, carries, and whether it carries it: an event carries the
// valuators that changed.
func ValuatorOf(packet []byte, number uint16) (float64, bool) {
	le := binary.LittleEndian
	buttonsLength := int(le.Uint16(packet[48:]))
	valuatorsLength := int(le.Uint16(packet[50:]))
	mask := packet[80+4*buttonsLength:][:4*valuatorsLength]
	if int(number) >= 8*len(mask) || mask[number/8]&(1<<(number%8)) == 0 {
		return 0, false
	}
	// The values follow the mask, one for each valuator it holds, in order.
	before := 0
	for bit := range int(number) {
		if mask[bit/8]&(1<<(bit%8)) != 0 {
			before++
		}
	}
	return readFP3232(packet[80+4*buttonsLength+4*valuatorsLength+8*before:]), true
}

// A Crossing is an XIEnter or an XILeave of a master pointer.
type Crossing struct {
	Window uint32
	// Mode is XINotifyNormal or XINotifyWhileGrabbed where the pointer
	// crossed the window, and another where a grab took it or gave it back.
	Mode uint8
	// X and Y are where the pointer is, in Window's pixels.
	X, Y float32
}

// CrossingOf reads the Crossing packet holds, an XInput 2 event of kind
// XIEnter or XILeave.
func CrossingOf(packet []byte) Crossing {
	le := binary.LittleEndian
	return Crossing{
		Window: le.Uint32(packet[24:]),
		Mode:   packet[18],
		X:      readFP1616(le.Uint32(packet[40:])),
		Y:      readFP1616(le.Uint32(packet[44:])),
	}
}

// A ScrollClass is a scroll valuator of a device: its number among the
// device's valuators, whether it scrolls horizontally rather than
// vertically, and how much its value changes by for one line, positive
// where it grows scrolling down or right.
type ScrollClass struct {
	Valuator   uint16
	Horizontal bool
	Increment  float64
}

// DeviceClasses are a device's classes, as XIQueryDevice's reply and an
// XIDeviceChanged tell them, read in order by NextScrollClass.
type DeviceClasses struct {
	data  []byte
	count int
}

// NextScrollClass answers the next of the classes that is a scroll
// valuator, and false where none is left.
func (d *DeviceClasses) NextScrollClass() (ScrollClass, bool) {
	le := binary.LittleEndian
	for ; d.count > 0; d.count-- {
		size := classSize(d.data)
		if size == 0 {
			break
		}
		class := d.data[:size]
		d.data = d.data[size:]
		if le.Uint16(class) == xiScrollClass && size >= 24 {
			d.count--
			return ScrollClass{
				Valuator:   le.Uint16(class[6:]),
				Horizontal: le.Uint16(class[8:]) == xiScrollTypeHorizontal,
				Increment:  readFP3232(class[16:]),
			}, true
		}
	}
	d.count = 0
	return ScrollClass{}, false
}

// DeviceChangedOf answers the device the XIDeviceChanged packet holds tells
// changed, and its classes now.
func DeviceChangedOf(packet []byte) (device uint16, classes DeviceClasses) {
	le := binary.LittleEndian
	return le.Uint16(packet[10:]), DeviceClasses{data: packet[32:], count: int(le.Uint16(packet[16:]))}
}

// DeviceList is the devices XIQueryDevice's reply tells, read in order by
// Next.
type DeviceList struct {
	data  []byte
	count int
}

// DeviceListOf answers the devices reply, QueryMasterDevices', tells, none
// where it is an error.
func DeviceListOf(reply []byte) DeviceList {
	if reply[0] != KindReply {
		return DeviceList{}
	}
	return DeviceList{data: reply[32:], count: int(binary.LittleEndian.Uint16(reply[8:]))}
}

// Next answers the next device's ID and classes, and false where none is
// left.
func (l *DeviceList) Next() (device uint16, classes DeviceClasses, ok bool) {
	le := binary.LittleEndian
	if l.count == 0 || len(l.data) < 12 {
		return 0, DeviceClasses{}, false
	}
	l.count--
	device = le.Uint16(l.data)
	classCount := int(le.Uint16(l.data[6:]))
	// The name follows the device's info, padded to four bytes, and the
	// classes the name.
	start := 12 + (int(le.Uint16(l.data[8:]))+3)&^3
	if start > len(l.data) {
		l.count = 0
		return 0, DeviceClasses{}, false
	}
	l.data = l.data[start:]
	classes = DeviceClasses{data: l.data, count: classCount}
	for range classCount {
		size := classSize(l.data)
		if size == 0 {
			l.count = 0
			break
		}
		l.data = l.data[size:]
	}
	return device, classes, true
}

// classSize answers the size of the class data starts with, or 0 where data
// holds too little of it.
func classSize(data []byte) int {
	if len(data) < 8 {
		return 0
	}
	size := 4 * int(binary.LittleEndian.Uint16(data[2:]))
	if size < 8 || size > len(data) {
		return 0
	}
	return size
}

// readFP1616 answers v, a signed number of 16 integral and 16 fractional
// bits.
func readFP1616(v uint32) float32 { return float32(int32(v)) / 65536 }

// readFP3232 answers the signed number of 32 integral and 32 fractional
// bits b starts with.
func readFP3232(b []byte) float64 {
	le := binary.LittleEndian
	return float64(int32(le.Uint32(b))) + float64(le.Uint32(b[4:]))/(1<<32)
}
