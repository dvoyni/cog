package x11

import "encoding/binary"

// The core events of keys, an event's code as EventCode answers it.
const (
	KindKeyPress   = 2
	KindKeyRelease = 3
)

// The event masks of keys, which a window selects with CreateWindow.
const (
	EventMaskKeyPress   = 1 << 0
	EventMaskKeyRelease = 1 << 1
)

// A KeyEvent is a KeyPress or a KeyRelease, of the window with the
// keyboard's focus or the one under the pointer within it.
type KeyEvent struct {
	// Keycode is the key's XKB keycode, the evdev code plus 8.
	Keycode uint8
	// Time is the server's time of the event, in milliseconds.
	Time   uint32
	Window uint32
	// State is the state in force before the event: the real modifiers in
	// its low byte, the mouse's buttons above them, and for a client that
	// uses XKB, as every Conn does, the effective group in bits 13 and 14.
	State uint16
}

// KeyEventOf reads the KeyEvent packet holds, an event whose code is
// KindKeyPress or KindKeyRelease.
func KeyEventOf(packet []byte) KeyEvent {
	le := binary.LittleEndian
	return KeyEvent{Keycode: packet[1], Time: le.Uint32(packet[4:]), Window: le.Uint32(packet[12:]), State: le.Uint16(packet[28:])}
}

// SendKeyEvent sends event, a key event of kind, KindKeyPress or
// KindKeyRelease, to destination, a window, not propagated: to the clients
// selecting any of mask's events on it, or to the client that made it where
// mask is 0. It is the event as the server makes it, on the default screen
// with no child and the pointer at the window's origin, but for the bit
// telling it sent.
func (c *Conn) SendKeyEvent(destination, mask uint32, kind uint8, event KeyEvent) error {
	e := c.Begin(opcodeSendEvent, 0) // not propagated
	e.Uint32(destination)
	e.Uint32(mask)
	e.Uint8(kind)
	e.Uint8(event.Keycode)
	e.Uint16(0) // the sequence number, the server's to write
	e.Uint32(event.Time)
	e.Uint32(c.setup.Screen.Root)
	e.Uint32(event.Window)
	e.Uint32(0) // no child
	e.Pad(8)    // the pointer's position, on the root and in the window
	e.Uint16(event.State)
	e.Uint8(1) // on the same screen
	e.Pad(1)
	_, err := c.Send()
	return err
}
