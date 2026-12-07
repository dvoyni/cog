package x11

import (
	"encoding/binary"
	"math/bits"
)

// The XInput 2 requests a locked pointer's raw motion takes, each its minor
// opcode.
const (
	opcodeXISelectEvents = 46
	opcodeXIQueryDevice  = 48
)

// xiDeviceAllMasters is the device ID that stands for every master device,
// the pointers and keyboards clients see.
const xiDeviceAllMasters = 1

// xiRawMotion is the kind of XInput 2 event of a device's motion as it
// reports it, before the server moves the pointer by it.
const xiRawMotion = 17

// The parts of an XIQueryDevice reply's devices, and of their valuators.
const (
	xiMasterPointer    = 1 // a device's use
	xiValuatorClass    = 2 // a class's type
	xiDeviceInfoSize   = 12
	xiValuatorAbsolute = 1 // a valuator's mode
)

// SelectRawMotion sends XISelectEvents, selecting on root, the screen's
// root, every master pointer's raw motion, which IsRawMotion tells, or none
// where selected is false. The server sends it at every motion of the
// mouse, wherever the pointer is and whoever grabs it, so a client selects
// it only while it needs it.
func (c *Conn) SelectRawMotion(root uint32, selected bool) error {
	e := c.Begin(c.extensions.XInput.Opcode, opcodeXISelectEvents)
	e.Uint32(root)
	e.Uint16(1) // one mask
	e.Pad(2)
	e.Uint16(xiDeviceAllMasters)
	e.Uint16(1) // the mask's length, in four bytes
	if selected {
		e.Uint32(1 << xiRawMotion)
	} else {
		e.Uint32(0)
	}
	_, err := c.Send()
	return err
}

// IsRawMotion answers whether packet, an event, is an XInput 2 raw motion,
// the extension present.
func (c *Conn) IsRawMotion(packet []byte) bool {
	x := &c.extensions.XInput
	return x.Present && EventCode(packet) == KindGenericEvent && packet[1] == x.Opcode &&
		binary.LittleEndian.Uint16(packet[8:]) == xiRawMotion
}

// A RawMotion is an XInput 2 raw motion of a master pointer: the values its
// device reported of its first two valuators, X and Y, before the server's
// acceleration, each zero where it did not report it. They are a move by
// that much where the device reports its motion, and a place where it
// reports where it is, as a tablet does.
type RawMotion struct {
	Device uint16
	X, Y   float64
}

// RawMotionOf reads the RawMotion packet holds, an event IsRawMotion tells
// one.
func RawMotionOf(packet []byte) RawMotion {
	le := binary.LittleEndian
	motion := RawMotion{Device: le.Uint16(packet[10:])}
	maskSize := 4 * int(le.Uint16(packet[22:]))
	mask := packet[32 : 32+maskSize]
	valued := 0
	for _, b := range mask {
		valued += bits.OnesCount8(b)
	}
	// The values follow the mask, the accelerated ones first, then the raw.
	raw := packet[32+maskSize+8*valued:]
	for valuator := 0; valuator < 2 && valuator < 8*maskSize; valuator++ {
		if mask[valuator/8]&(1<<(valuator%8)) == 0 {
			continue
		}
		value := float64(int32(le.Uint32(raw))) + float64(le.Uint32(raw[4:]))/(1<<32)
		raw = raw[8:]
		if valuator == 0 {
			motion.X = value
		} else {
			motion.Y = value
		}
	}
	return motion
}

// QueryPointerAxes sends XIQueryDevice for every master device, whose reply,
// told to handler, given tag, AbsolutePointersOf reads.
func (c *Conn) QueryPointerAxes(handler ReplyHandler, tag uint64) error {
	e := c.Begin(c.extensions.XInput.Opcode, opcodeXIQueryDevice)
	e.Uint16(xiDeviceAllMasters)
	e.Pad(2)
	_, err := c.Call(handler, tag)
	return err
}

// AbsolutePointersOf appends to devices the ID of each master pointer that
// reply, QueryPointerAxes', tells reports where it is rather than how it
// moved, its X or Y valuator absolute, as the device it was last switched
// to reports, and answers it. It appends none where reply is an error.
func AbsolutePointersOf(reply []byte, devices []uint16) []uint16 {
	if reply[0] != KindReply {
		return devices
	}
	le := binary.LittleEndian
	count := int(le.Uint16(reply[8:]))
	at := 32
	for ; count > 0 && at+xiDeviceInfoSize <= len(reply); count-- {
		info := reply[at:]
		id := le.Uint16(info)
		use := le.Uint16(info[2:])
		classes := int(le.Uint16(info[6:]))
		nameSize := int(le.Uint16(info[8:]))
		at += xiDeviceInfoSize + nameSize + padding(nameSize)
		absolute := false
		for ; classes > 0 && at+4 <= len(reply); classes-- {
			class := reply[at:]
			size := 4 * int(le.Uint16(class[2:]))
			if size == 0 {
				return devices
			}
			// A valuator's number at 6, its mode at 40.
			if le.Uint16(class) == xiValuatorClass && size > 40 && le.Uint16(class[6:]) < 2 && class[40] == xiValuatorAbsolute {
				absolute = true
			}
			at += size
		}
		if use == xiMasterPointer && absolute {
			devices = append(devices, id)
		}
	}
	return devices
}
