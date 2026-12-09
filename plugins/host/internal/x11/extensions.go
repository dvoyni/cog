package x11

import "encoding/binary"

// Extension is what the server told of an extension it has.
type Extension struct {
	// Present tells whether the server has the extension at a version it
	// accepted to speak.
	Present    bool
	Opcode     uint8 // the major opcode of its requests
	FirstEvent uint8 // the code of its first event
	FirstError uint8 // the code of its first error
	// Major and Minor are the version the server agreed.
	Major, Minor uint16
}

// Extensions are the extensions Dial negotiates. One the server lacks, or
// whose version it refused, is absent, and the caller falls back as the
// design gives.
type Extensions struct {
	GenericEvent Extension // 1.0, which XInput 2's events arrive through
	XKB          Extension // asked 1.0
	XInput       Extension // asked 2.4
	RandR        Extension // asked 1.6
	XFixes       Extension // asked 6.0
	Render       Extension // asked 0.11
	XTest        Extension // asked 2.2, for tests
	ScreenSaver  Extension // MIT-SCREEN-SAVER, asked 1.1
	XWayland     Extension // its presence alone, telling XWayland apart
}

// extensionNames are the names QueryExtension asks for, in the order of
// Extensions' fields.
var extensionNames = [...]string{
	"Generic Event Extension", "XKEYBOARD", "XInputExtension", "RANDR", "XFIXES", "RENDER", "XTEST", "MIT-SCREEN-SAVER", "XWAYLAND",
}

// all answers each of e's fields, in the order of extensionNames.
func (e *Extensions) all() [len(extensionNames)]*Extension {
	return [...]*Extension{&e.GenericEvent, &e.XKB, &e.XInput, &e.RandR, &e.XFixes, &e.Render, &e.XTest, &e.ScreenSaver, &e.XWayland}
}

// negotiate queries every extension together, then asks each the server
// has for its version together, and waits for their replies.
func (c *Conn) negotiate() error {
	extensions := c.extensions.all()
	queried := func(tag uint64, reply []byte) {
		if reply[0] == KindReply && reply[8] != 0 {
			*extensions[tag] = Extension{Present: true, Opcode: reply[9], FirstEvent: reply[10], FirstError: reply[11]}
		}
	}
	for i, name := range extensionNames {
		e := c.Begin(opcodeQueryExtension, 0)
		e.Uint16(uint16(len(name)))
		e.Pad(2)
		e.String(name)
		if _, err := c.Call(queried, uint64(i)); err != nil {
			return err
		}
	}
	if err := c.Sync(); err != nil {
		return err
	}
	versioned := func(tag uint64, reply []byte) {
		extension := extensions[tag]
		if reply[0] == KindError {
			*extension = Extension{}
			return
		}
		le := binary.LittleEndian
		switch extension {
		case &c.extensions.XKB:
			if reply[1] == 0 { // not supported
				*extension = Extension{}
				return
			}
			extension.Major, extension.Minor = le.Uint16(reply[8:]), le.Uint16(reply[10:])
		case &c.extensions.XTest:
			extension.Major, extension.Minor = uint16(reply[1]), le.Uint16(reply[8:])
		case &c.extensions.GenericEvent, &c.extensions.XInput, &c.extensions.ScreenSaver:
			extension.Major, extension.Minor = le.Uint16(reply[8:]), le.Uint16(reply[10:])
		default: // RandR, XFixes and RENDER answer 32 bits each
			extension.Major, extension.Minor = uint16(le.Uint32(reply[8:])), uint16(le.Uint32(reply[12:]))
		}
	}
	for i, extension := range extensions {
		if !extension.Present || extension == &c.extensions.XWayland {
			continue
		}
		c.askVersion(extension)
		if _, err := c.Call(versioned, uint64(i)); err != nil {
			return err
		}
	}
	return c.Sync()
}

// askVersion begins the request that asks extension, present, for the
// version Extensions' fields name, its minor opcode 0 but XInput's.
func (c *Conn) askVersion(extension *Extension) {
	x := &c.extensions
	if extension == &x.XInput {
		e := c.Begin(extension.Opcode, 47) // XIQueryVersion
		e.Uint16(2)
		e.Uint16(4)
		return
	}
	e := c.Begin(extension.Opcode, 0)
	switch extension {
	case &x.GenericEvent, &x.XKB:
		e.Uint16(1)
		e.Uint16(0)
	case &x.XTest:
		e.Uint8(2)
		e.Pad(1)
		e.Uint16(2)
	case &x.ScreenSaver:
		e.Uint8(1)
		e.Uint8(1)
		e.Pad(2)
	case &x.RandR:
		e.Uint32(1)
		e.Uint32(6)
	case &x.XFixes:
		e.Uint32(6)
		e.Uint32(0)
	case &x.Render:
		e.Uint32(0)
		e.Uint32(11)
	}
}
