//go:build amd64 || arm64

package platformnative

import (
	"encoding/binary"
	"errors"
	"math"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// errX11CursorUnnamed is what ReadX11Cursor answers where the server tells
// the window's cursor by no name of the plugin's.
var errX11CursorUnnamed = errors.New("the server names the window's cursor by no name the plugin gives a cursor")

// ReadX11Cursor answers the cursor window shows while the pointer is in it,
// as the server names the cursor the plugin set on it, after a round trip
// of p's connection: the shape named, visible, or the shape of window's
// request, hidden, for the blank cursor; and whether window is open in p.
func ReadX11Cursor(p *Plugin, window platform.Window) (shape platform.CursorShape, visible, open bool, err error) {
	connection := &p.native.x11
	index := connection.findWindow(window)
	if index < 0 {
		return 0, false, false, nil
	}
	var name string
	if err := connection.conn.GetCursorName(connection.windows[index].shownCursor, func(_ uint64, reply []byte) {
		name = string(x11.CursorNameOf(reply))
	}, 0); err != nil {
		return 0, false, true, err
	}
	if err := connection.conn.Sync(); err != nil {
		return 0, false, true, err
	}
	if name == x11BlankCursorName {
		return connection.windows[index].cursor.Shape, false, true, nil
	}
	for named, found := range x11CursorShapes {
		if found.name == name {
			return platform.CursorShape(named), true, true, nil
		}
	}
	return 0, false, true, errX11CursorUnnamed
}

// madeX11RawMotion is the XInput 2 raw motion MakeX11RawMotion feeds, built
// in place, so that making it allocates nothing.
var madeX11RawMotion [x11RawMotionSize]byte

// x11RawMotionSize is the size of a raw motion of the first two valuators.
const x11RawMotionSize = 68

// MakeX11RawMotion feeds p's decoder the XInput 2 raw motion of the master
// pointer, the server's first, by delta in window, in window space at its
// scale, as the server sends it while it is selected, and answers whether
// window is open in p. It allocates nothing.
func MakeX11RawMotion(p *Plugin, window platform.Window, delta platform.Point) bool {
	connection := &p.native.x11
	index := connection.findWindow(window)
	if index < 0 {
		return false
	}
	scale := connection.windows[index].scale
	makeX11RawMotion(madeX11RawMotion[:], connection.conn.Extensions().XInput.Opcode, x11VirtualCorePointer, float64(delta.X*scale), float64(delta.Y*scale))
	connection.receive(madeX11RawMotion[:])
	return true
}

// x11VirtualCorePointer is the device ID of the server's first master
// pointer, the virtual core pointer.
const x11VirtualCorePointer = 2

// makeX11RawMotion writes into packet, x11RawMotionSize bytes, the XInput 2
// raw motion of device, the extension's opcode, by x and y pixels, both
// valuators carried, accelerated as they are raw.
func makeX11RawMotion(packet []byte, opcode uint8, device uint16, x, y float64) {
	le := binary.LittleEndian
	clear(packet)
	packet[0] = x11.KindGenericEvent
	packet[1] = opcode
	le.PutUint32(packet[4:], (x11RawMotionSize-32)/4)
	le.PutUint16(packet[8:], 17) // RawMotion
	le.PutUint16(packet[10:], device)
	le.PutUint16(packet[20:], device)
	le.PutUint16(packet[22:], 1) // the mask's length
	packet[32] = 0b11            // X and Y
	for i, value := range [...]float64{x, y, x, y} {
		integral := math.Floor(value)
		le.PutUint32(packet[36+8*i:], uint32(int32(integral)))
		le.PutUint32(packet[40+8*i:], uint32((value-integral)*(1<<32)))
	}
}
