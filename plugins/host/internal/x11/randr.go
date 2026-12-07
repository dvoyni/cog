package x11

import (
	"encoding/binary"
	"errors"
)

// ErrNoMonitors is what SelectMonitorChanges and GetMonitors answer where
// the server's RandR, absent or older than 1.5, tells no monitors.
var ErrNoMonitors = errors.New("x11: the server's RandR tells no monitors")

// The RandR requests the plugin makes, each its minor opcode.
const (
	randrSelectInput = 4
	randrGetMonitors = 42
)

// The changes RandR's SelectInput selects: the screen's, a CRTC's and an
// output's, any of which may change the monitors.
const (
	randrScreenChangeNotifyMask = 1 << 0
	randrCRTCChangeNotifyMask   = 1 << 1
	randrOutputChangeNotifyMask = 1 << 2
)

// The sizes of GetMonitors' reply, to its first monitor, and of a monitor,
// to its outputs.
const (
	randrMonitorsReplySize = 32
	randrMonitorSize       = 24
)

// A Monitor is one of the monitors RandR's GetMonitors answers: its place on
// the root and its size, in pixels.
type Monitor struct {
	X, Y          int16
	Width, Height uint16
}

// HasMonitors answers whether the server's RandR, at 1.5 or later, tells
// the monitors, which SelectMonitorChanges and GetMonitors need.
func (c *Conn) HasMonitors() bool {
	x := &c.extensions.RandR
	return x.Present && (x.Major > 1 || x.Major == 1 && x.Minor >= 5)
}

// SelectMonitorChanges sends the request selecting on window, the root,
// RandR's events of a change to the screen, a CRTC or an output, which
// IsRandREvent tells, and after which GetMonitors may answer otherwise. It
// answers ErrNoMonitors where HasMonitors does not hold.
func (c *Conn) SelectMonitorChanges(window uint32) error {
	if !c.HasMonitors() {
		return ErrNoMonitors
	}
	e := c.Begin(c.extensions.RandR.Opcode, randrSelectInput)
	e.Uint32(window)
	e.Uint16(randrScreenChangeNotifyMask | randrCRTCChangeNotifyMask | randrOutputChangeNotifyMask)
	e.Pad(2)
	_, err := c.Send()
	return err
}

// GetMonitors sends RandR's request reading the monitors active on the
// screen of window, the root. Its reply, which AppendMonitors reads, or the
// error it fails with, is told to handler, given tag, from the Poll or Sync
// that reads it. It answers ErrNoMonitors where HasMonitors does not hold.
func (c *Conn) GetMonitors(window uint32, handler ReplyHandler, tag uint64) error {
	if !c.HasMonitors() {
		return ErrNoMonitors
	}
	e := c.Begin(c.extensions.RandR.Opcode, randrGetMonitors)
	e.Uint32(window)
	e.Uint8(1) // the active ones alone
	e.Pad(3)
	_, err := c.Call(handler, tag)
	return err
}

// AppendMonitors appends to monitors those reply, a GetMonitors', holds, in
// its order, and answers it.
func AppendMonitors(monitors []Monitor, reply []byte) []Monitor {
	le := binary.LittleEndian
	count := int(le.Uint32(reply[8:]))
	for at := randrMonitorsReplySize; count > 0 && at+randrMonitorSize <= len(reply); count-- {
		b := reply[at:]
		monitors = append(monitors, Monitor{
			X:      int16(le.Uint16(b[8:])),
			Y:      int16(le.Uint16(b[10:])),
			Width:  le.Uint16(b[12:]),
			Height: le.Uint16(b[14:]),
		})
		at += randrMonitorSize + 4*int(le.Uint16(b[6:]))
	}
	return monitors
}

// IsRandREvent answers whether packet, an event, is one of RandR's, the
// extension present: its screen's change, or a CRTC's or an output's.
func (c *Conn) IsRandREvent(packet []byte) bool {
	x := &c.extensions.RandR
	code := EventCode(packet)
	return x.Present && (code == x.FirstEvent || code == x.FirstEvent+1)
}
