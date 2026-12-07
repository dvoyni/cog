package x11

import (
	"encoding/binary"
	"slices"
	"testing"
)

// opcodeGetImage is the core request reading a drawable's pixels, which the
// tests read an image back with.
const opcodeGetImage = 73

// appendFixed appends value to b as XInput 2's FP3232, a 32-bit integral
// part and a 32-bit fraction.
func appendFixed(b []byte, value float64) []byte {
	integral := int32(value)
	if float64(integral) > value {
		integral--
	}
	b = binary.LittleEndian.AppendUint32(b, uint32(integral))
	return binary.LittleEndian.AppendUint32(b, uint32((value-float64(integral))*(1<<32)))
}

// makeRawMotion answers a raw motion of device as the server sends it, the
// extension's opcode, carrying the valuators mask sets, with accelerated
// and raw their values, in order.
func makeRawMotion(opcode uint8, device uint16, mask byte, accelerated, raw []float64) []byte {
	le := binary.LittleEndian
	packet := make([]byte, 32, 64)
	packet[0] = KindGenericEvent
	packet[1] = opcode
	le.PutUint16(packet[8:], xiRawMotion)
	le.PutUint16(packet[10:], device)
	le.PutUint16(packet[22:], 1)
	packet = append(packet, mask, 0, 0, 0)
	for _, value := range slices.Concat(accelerated, raw) {
		packet = appendFixed(packet, value)
	}
	le.PutUint32(packet[4:], uint32(len(packet)-32)/4)
	return packet
}

func TestARawMotionGivesTheRawValuesOfTheFirstTwoValuators(t *testing.T) {
	c := &Conn{extensions: Extensions{XInput: Extension{Present: true, Opcode: 131}}}
	for _, tc := range []struct {
		name        string
		mask        byte
		accelerated []float64
		raw         []float64
		want        RawMotion
	}{
		{name: "both", mask: 0b11, accelerated: []float64{9, -9}, raw: []float64{3.5, -4.25}, want: RawMotion{Device: 2, X: 3.5, Y: -4.25}},
		{name: "Y alone", mask: 0b10, accelerated: []float64{9}, raw: []float64{-0.5}, want: RawMotion{Device: 2, Y: -0.5}},
		{name: "a scroll valuator after", mask: 0b1001, accelerated: []float64{9, 9}, raw: []float64{2, 7}, want: RawMotion{Device: 2, X: 2}},
	} {
		packet := makeRawMotion(131, 2, tc.mask, tc.accelerated, tc.raw)
		if !c.IsRawMotion(packet) {
			t.Errorf("%s: the raw motion is not told one", tc.name)
		}
		if motion := RawMotionOf(packet); motion != tc.want {
			t.Errorf("%s: the raw motion reads %+v, want %+v", tc.name, motion, tc.want)
		}
	}
	other := makeRawMotion(131, 2, 0b11, []float64{1, 1}, []float64{1, 1})
	binary.LittleEndian.PutUint16(other[8:], 6) // a motion, not a raw one
	if c.IsRawMotion(other) {
		t.Error("an XInput 2 motion is told a raw motion")
	}
}

// appendDevice appends to reply the XIDeviceInfo of device id, of use,
// named name, with a valuator class for each of modes, numbered from 0.
func appendDevice(reply []byte, id, use uint16, name string, modes ...uint8) []byte {
	le := binary.LittleEndian
	reply = le.AppendUint16(reply, id)
	reply = le.AppendUint16(reply, use)
	reply = le.AppendUint16(reply, 0) // attachment
	reply = le.AppendUint16(reply, uint16(len(modes)))
	reply = le.AppendUint16(reply, uint16(len(name)))
	reply = append(reply, 1, 0) // enabled
	reply = append(reply, name...)
	reply = append(reply, make([]byte, padding(len(name)))...)
	for number, mode := range modes {
		class := make([]byte, 44)
		le.PutUint16(class, xiValuatorClass)
		le.PutUint16(class[2:], 11)
		le.PutUint16(class[4:], id)
		le.PutUint16(class[6:], uint16(number))
		class[40] = mode
		reply = append(reply, class...)
	}
	return reply
}

func TestTheAbsolutePointersAreTheMastersWhoseXOrYValuatorIsAbsolute(t *testing.T) {
	reply := make([]byte, 32)
	reply[0] = KindReply
	binary.LittleEndian.PutUint16(reply[8:], 5)
	reply = appendDevice(reply, 2, xiMasterPointer, "Virtual core pointer", 0, 0)
	reply = appendDevice(reply, 3, 2, "Virtual core keyboard")
	reply = appendDevice(reply, 9, xiMasterPointer, "tablet", 0, xiValuatorAbsolute)
	reply = appendDevice(reply, 10, 3, "a slave pointer", 1, 1)
	reply = appendDevice(reply, 11, xiMasterPointer, "abs", xiValuatorAbsolute, 0, 0)

	if devices := AbsolutePointersOf(reply, nil); !slices.Equal(devices, []uint16{9, 11}) {
		t.Errorf("the absolute pointers are %v, want [9 11]", devices)
	}
	reply[0] = KindError
	if devices := AbsolutePointersOf(reply, nil); len(devices) != 0 {
		t.Errorf("an error tells the absolute pointers %v, want none", devices)
	}
}

func TestTheServersARGB32FormatIsFoundAndAnImageLongerThanARequestIsWrittenWhole(t *testing.T) {
	c := onServer(t)
	if !c.Extensions().Render.Present {
		t.Skip("the server has no RENDER")
	}
	var format uint32
	var found bool
	if err := c.QueryPictFormats(func(_ uint64, reply []byte) { format, found = ARGB32FormatOf(reply) }, 0); err != nil {
		t.Fatal(err)
	}
	if err := c.Sync(); err != nil {
		t.Fatal(err)
	}
	if !found || format == 0 {
		t.Error("the server's ARGB32 picture format was not found")
	}

	// An image of more rows than one request takes, each row its number.
	const width = 64
	height := int(c.Setup().MaxRequestLength)/width + 8
	pixels := make([]byte, 0, 4*width*height)
	for row := range height {
		for range width {
			pixels = binary.LittleEndian.AppendUint32(pixels, uint32(row))
		}
	}
	pixmap, _ := c.NewID()
	gc, _ := c.NewID()
	var failed []Error
	c.SetEventHandler(func(packet []byte) {
		if packet[0] == KindError {
			failed = append(failed, ErrorOf(packet))
		}
	})
	if err := c.CreatePixmap(pixmap, c.Setup().Screen.Root, 32, width, uint16(height)); err != nil {
		t.Fatal(err)
	}
	if err := c.CreateGC(gc, pixmap); err != nil {
		t.Fatal(err)
	}
	if err := c.PutImage(pixmap, gc, 32, width, pixels); err != nil {
		t.Fatal(err)
	}
	var last uint32
	e := c.Begin(opcodeGetImage, 2) // ZPixmap
	e.Uint32(pixmap)
	e.Uint16(0)
	e.Uint16(uint16(height - 1))
	e.Uint16(1)
	e.Uint16(1)
	e.Uint32(0xffffffff)
	if _, err := c.Call(func(_ uint64, reply []byte) {
		if reply[0] == KindReply {
			last = binary.LittleEndian.Uint32(reply[32:])
		}
	}, 0); err != nil {
		t.Fatal(err)
	}
	if err := c.Sync(); err != nil {
		t.Fatal(err)
	}
	if len(failed) != 0 {
		t.Fatalf("writing the image failed with %v", failed)
	}
	if last != uint32(height-1) {
		t.Errorf("the last row reads %d, want %d", last, height-1)
	}
}
