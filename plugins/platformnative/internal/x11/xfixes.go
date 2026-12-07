package x11

import "encoding/binary"

// The XFixes requests the plugin makes, each its minor opcode.
const (
	xfixesSetCursorName = 23
	xfixesGetCursorName = 24
	xfixesHideCursor    = 29
	xfixesShowCursor    = 30
)

// SetCursorName sends XFixes' request naming cursor name, as libXcursor
// names a theme's cursors, which GetCursorName reads back and a client
// reading the cursor shown, as a screen recorder, tells it by. It does
// nothing where the server has no XFixes.
func (c *Conn) SetCursorName(cursor uint32, name string) error {
	if !c.extensions.XFixes.Present {
		return nil
	}
	e := c.Begin(c.extensions.XFixes.Opcode, xfixesSetCursorName)
	e.Uint32(cursor)
	e.Uint16(uint16(len(name)))
	e.Pad(2)
	e.String(name)
	_, err := c.Send()
	return err
}

// GetCursorName sends XFixes' request reading cursor's name, whose reply,
// told to handler, given tag, CursorNameOf reads. The server must have
// XFixes.
func (c *Conn) GetCursorName(cursor uint32, handler ReplyHandler, tag uint64) error {
	c.Begin(c.extensions.XFixes.Opcode, xfixesGetCursorName).Uint32(cursor)
	_, err := c.Call(handler, tag)
	return err
}

// CursorNameOf answers the name reply, GetCursorName's, tells, "" where the
// cursor has none or it is an error. The name aliases reply.
func CursorNameOf(reply []byte) []byte {
	if reply[0] != KindReply {
		return nil
	}
	return reply[32 : 32+int(binary.LittleEndian.Uint16(reply[12:]))]
}

// HideCursor sends XFixes' request hiding the cursor, counted for the client
// until ShowCursor: X.org's server hides it over the whole screen of window,
// not over window alone, as measured on Xvfb, while XWayland takes a
// pointer it hides so for one a client may warp and lock.
func (c *Conn) HideCursor(window uint32) error {
	c.Begin(c.extensions.XFixes.Opcode, xfixesHideCursor).Uint32(window)
	_, err := c.Send()
	return err
}

// ShowCursor sends XFixes' request undoing a HideCursor of window's.
func (c *Conn) ShowCursor(window uint32) error {
	c.Begin(c.extensions.XFixes.Opcode, xfixesShowCursor).Uint32(window)
	_, err := c.Send()
	return err
}
