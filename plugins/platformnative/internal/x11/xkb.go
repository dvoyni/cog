package x11

import "encoding/binary"

// The XKB requests the plugin makes, each its minor opcode.
const (
	xkbSelectEvents    = 1
	xkbGetState        = 4
	xkbLatchLockState  = 5
	xkbGetMap          = 8
	xkbPerClientFlags  = 21
	xkbUseCoreKeyboard = 0x100 // the device spec of the core keyboard
)

// The kinds of XKB event, the second byte of an event whose code is the
// extension's first event's, as XKBEventKind answers it.
const (
	XKBNewKeyboardNotify = 0
	XKBMapNotify         = 1
	XKBStateNotify       = 2
)

// The parts of the keymap GetKeymap asks for, and a MapNotify selects.
const (
	xkbKeyTypes    = 1 << 0
	xkbKeySyms     = 1 << 1
	xkbModifierMap = 1 << 2
	xkbKeymapParts = xkbKeyTypes | xkbKeySyms | xkbModifierMap
)

// xkbGroupState is the change of the effective group, of a StateNotify's
// details.
const xkbGroupState = 1 << 4

// xkbDetectableAutorepeat is the per-client flag that makes the server send
// a key it repeats as presses alone, with no release between them.
const xkbDetectableAutorepeat = 1 << 0

// IsXKBEvent answers whether packet, an event, is one of XKB's, the
// extension present.
func (c *Conn) IsXKBEvent(packet []byte) bool {
	x := &c.extensions.XKB
	return x.Present && EventCode(packet) == x.FirstEvent
}

// XKBEventKind answers the kind of XKB event packet holds, one IsXKBEvent
// tells XKB's: XKBNewKeyboardNotify, XKBMapNotify or XKBStateNotify among
// them.
func XKBEventKind(packet []byte) uint8 { return packet[1] }

// StateNotifyGroup answers the effective group an XKBStateNotify packet
// tells in force.
func StateNotifyGroup(packet []byte) uint8 { return packet[13] }

// SetDetectableAutorepeat sends XkbPerClientFlags, setting detectable
// autorepeat on the connection: a key the server repeats comes as presses
// alone, the repeats' releases never sent. Its reply is told to handler,
// given tag, for DetectableAutorepeatOf to read. The flag holds for this
// connection alone.
func (c *Conn) SetDetectableAutorepeat(handler ReplyHandler, tag uint64) error {
	e := c.Begin(c.extensions.XKB.Opcode, xkbPerClientFlags)
	e.Uint16(xkbUseCoreKeyboard)
	e.Pad(2)
	e.Uint32(xkbDetectableAutorepeat) // change
	e.Uint32(xkbDetectableAutorepeat) // value
	e.Pad(12)                         // no control changed, none reset at the close
	_, err := c.Call(handler, tag)
	return err
}

// DetectableAutorepeatOf answers whether reply, SetDetectableAutorepeat's,
// tells the flag set, which a server lacking it leaves unset.
func DetectableAutorepeatOf(reply []byte) bool {
	if reply[0] != KindReply {
		return false
	}
	le := binary.LittleEndian
	return le.Uint32(reply[8:])&le.Uint32(reply[12:])&xkbDetectableAutorepeat != 0
}

// SelectKeyboardChanges sends XkbSelectEvents, selecting on the connection
// what tells the keyboard's layout changed: a new keyboard, a change to the
// keymap's types, symbols or modifier map, and a change of the effective
// group, each an event IsXKBEvent tells.
func (c *Conn) SelectKeyboardChanges() error {
	const selected = 1<<XKBNewKeyboardNotify | 1<<XKBMapNotify | 1<<XKBStateNotify
	e := c.Begin(c.extensions.XKB.Opcode, xkbSelectEvents)
	e.Uint16(xkbUseCoreKeyboard)
	e.Uint16(selected)                                  // affectWhich
	e.Uint16(0)                                         // clear
	e.Uint16(1<<XKBNewKeyboardNotify | 1<<XKBMapNotify) // selectAll
	e.Uint16(xkbKeymapParts)                            // affectMap
	e.Uint16(xkbKeymapParts)                            // map
	e.Uint16(xkbGroupState)                             // affectState
	e.Uint16(xkbGroupState)                             // stateDetails
	_, err := c.Send()
	return err
}

// GetKeyboardGroup sends XkbGetState, whose reply, told to handler, given
// tag, KeyboardGroupOf reads.
func (c *Conn) GetKeyboardGroup(handler ReplyHandler, tag uint64) error {
	e := c.Begin(c.extensions.XKB.Opcode, xkbGetState)
	e.Uint16(xkbUseCoreKeyboard)
	e.Pad(2)
	_, err := c.Call(handler, tag)
	return err
}

// KeyboardGroupOf answers the effective group reply, GetKeyboardGroup's,
// tells in force.
func KeyboardGroupOf(reply []byte) uint8 { return reply[12] }

// GetKeymap sends XkbGetMap for the whole of the core keyboard's key types,
// key symbols and modifier map, whose reply, told to handler, given tag,
// xkb's Keymap.ReadServerKeymap reads.
func (c *Conn) GetKeymap(handler ReplyHandler, tag uint64) error {
	e := c.Begin(c.extensions.XKB.Opcode, xkbGetMap)
	e.Uint16(xkbUseCoreKeyboard)
	e.Uint16(xkbKeymapParts) // full
	e.Pad(20)                // partial, and the ranges it would name
	_, err := c.Call(handler, tag)
	return err
}

// LockKeyboardGroup sends XkbLatchLockState, locking group, as a layout
// switch the user makes does, which every client selecting it is told by an
// XKBStateNotify.
func (c *Conn) LockKeyboardGroup(group uint8) error {
	e := c.Begin(c.extensions.XKB.Opcode, xkbLatchLockState)
	e.Uint16(xkbUseCoreKeyboard)
	e.Uint8(0) // affectModLocks
	e.Uint8(0) // modLocks
	e.Uint8(1) // lockGroup
	e.Uint8(group)
	e.Pad(6) // no latch
	_, err := c.Send()
	return err
}
