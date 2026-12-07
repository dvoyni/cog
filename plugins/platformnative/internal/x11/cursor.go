package x11

import "encoding/binary"

// The core requests of the pointer, the cursors, and the pixmaps and fonts a
// cursor is made from.
const (
	opcodeGrabPointer       = 26
	opcodeUngrabPointer     = 27
	opcodeQueryPointer      = 38
	opcodeWarpPointer       = 41
	opcodeOpenFont          = 45
	opcodeCreatePixmap      = 53
	opcodeFreePixmap        = 54
	opcodeCreateGC          = 55
	opcodeFreeGC            = 60
	opcodePutImage          = 72
	opcodeCreateCursor      = 93
	opcodeCreateGlyphCursor = 94
	opcodeFreeCursor        = 95
)

// attributeCursor is the cursor a window shows, of the attributes
// ChangeWindowAttributes sets.
const attributeCursor = 1 << 14

// imageFormatZPixmap is PutImage's format of pixels one after another, each
// in the bits its depth takes.
const imageFormatZPixmap = 2

// GrabSuccess is GrabPointer's status where the grab is in force; the others
// tell why the server refused it: the pointer grabbed by another client,
// the window not viewable, or the pointer frozen.
const GrabSuccess = 0

// CreatePixmap sends the request making pixmap, an ID NewID answered,
// width by height pixels of depth bits each, on drawable's screen.
func (c *Conn) CreatePixmap(pixmap, drawable uint32, depth uint8, width, height uint16) error {
	e := c.Begin(opcodeCreatePixmap, depth)
	e.Uint32(pixmap)
	e.Uint32(drawable)
	e.Uint16(width)
	e.Uint16(height)
	_, err := c.Send()
	return err
}

// FreePixmap sends the request freeing pixmap, which goes once nothing made
// from it uses it.
func (c *Conn) FreePixmap(pixmap uint32) error {
	c.Begin(opcodeFreePixmap, 0).Uint32(pixmap)
	_, err := c.Send()
	return err
}

// CreateGC sends the request making gc, an ID NewID answered, a graphics
// context of drawable's depth with every value its default, for PutImage.
func (c *Conn) CreateGC(gc, drawable uint32) error {
	e := c.Begin(opcodeCreateGC, 0)
	e.Uint32(gc)
	e.Uint32(drawable)
	e.Uint32(0) // no value set
	_, err := c.Send()
	return err
}

// FreeGC sends the request freeing gc.
func (c *Conn) FreeGC(gc uint32) error {
	c.Begin(opcodeFreeGC, 0).Uint32(gc)
	_, err := c.Send()
	return err
}

// PutImage sends the requests writing pixels, rows of width pixels of depth
// bits each, in the server's image byte order, each row padded to four
// bytes, into drawable from its top left corner, through gc, made for
// drawable's depth. It splits the image into bands of rows, each a request
// no longer than the server takes.
func (c *Conn) PutImage(drawable, gc uint32, depth uint8, width uint16, pixels []byte) error {
	const fixedSize = 24
	rowSize := (int(width)*bitsPerPixel(depth) + 31) / 32 * 4
	if rowSize == 0 {
		return nil
	}
	bandRows := max(1, (int(c.setup.MaxRequestLength)*4-fixedSize)/rowSize)
	for top := 0; top*rowSize < len(pixels); top += bandRows {
		band := pixels[top*rowSize : min(len(pixels), (top+bandRows)*rowSize)]
		e := c.Begin(opcodePutImage, imageFormatZPixmap)
		e.Uint32(drawable)
		e.Uint32(gc)
		e.Uint16(width)
		e.Uint16(uint16(len(band) / rowSize))
		e.Uint16(0) // x
		e.Uint16(uint16(top))
		e.Uint8(0) // left pad
		e.Uint8(depth)
		e.Pad(2)
		e.Bytes(band)
		if _, err := c.Send(); err != nil {
			return err
		}
	}
	return nil
}

// bitsPerPixel answers the bits a pixel of depth takes in a ZPixmap image,
// as the servers the plugin meets format them: 1 for a bitmap, 32 from 17
// bits up.
func bitsPerPixel(depth uint8) int {
	switch {
	case depth == 1:
		return 1
	case depth <= 8:
		return 8
	case depth <= 16:
		return 16
	}
	return 32
}

// CreatePixmapCursor sends the request making cursor, an ID NewID answered,
// from source and mask, two 1-bit pixmaps of the same size: a pixel shows
// where mask's is 1, white where source's is 1 and black where it is 0. Its
// hot spot is its top left corner.
func (c *Conn) CreatePixmapCursor(cursor, source, mask uint32) error {
	e := c.Begin(opcodeCreateCursor, 0)
	e.Uint32(cursor)
	e.Uint32(source)
	e.Uint32(mask)
	e.Pad(6)         // black foreground
	e.Uint16(0xffff) // white background
	e.Uint16(0xffff) //
	e.Uint16(0xffff) //
	e.Pad(4)         // the hot spot at the top left
	_, err := c.Send()
	return err
}

// OpenFont sends the request opening font, an ID NewID answered, the
// server's font name names: "cursor" is the core cursor font, whose glyphs
// CreateGlyphCursor makes cursors of. An error, for a server with no such
// font, is told to the event handler.
func (c *Conn) OpenFont(font uint32, name string) error {
	e := c.Begin(opcodeOpenFont, 0)
	e.Uint32(font)
	e.Uint16(uint16(len(name)))
	e.Pad(2)
	e.String(name)
	_, err := c.Send()
	return err
}

// CreateGlyphCursor sends the request making cursor, an ID NewID answered,
// from glyph of font, the cursor font OpenFont opened, black on white, its
// mask the glyph after it, as the cursor font pairs them.
func (c *Conn) CreateGlyphCursor(cursor, font uint32, glyph uint16) error {
	e := c.Begin(opcodeCreateGlyphCursor, 0)
	e.Uint32(cursor)
	e.Uint32(font) // the source's
	e.Uint32(font) // the mask's
	e.Uint16(glyph)
	e.Uint16(glyph + 1)
	e.Pad(6)         // black foreground
	e.Uint16(0xffff) // white background
	e.Uint16(0xffff)
	e.Uint16(0xffff)
	_, err := c.Send()
	return err
}

// FreeCursor sends the request freeing cursor, which goes once no window
// shows it.
func (c *Conn) FreeCursor(cursor uint32) error {
	c.Begin(opcodeFreeCursor, 0).Uint32(cursor)
	_, err := c.Send()
	return err
}

// SetWindowCursor sends the request setting the cursor window shows while
// the pointer is in it, its parent's where cursor is 0.
func (c *Conn) SetWindowCursor(window, cursor uint32) error {
	e := c.Begin(opcodeChangeWindowAttributes, 0)
	e.Uint32(window)
	e.Uint32(attributeCursor)
	e.Uint32(cursor)
	_, err := c.Send()
	return err
}

// GrabPointer sends the request grabbing the pointer to window, confined to
// it, each mode asynchronous, the events it makes reported as they would be
// without the grab, so that what the window selected still comes. Its
// reply, whose status GrabStatusOf reads, GrabSuccess where the grab is in
// force, or the error it fails with, is told to handler, given tag.
func (c *Conn) GrabPointer(window uint32, handler ReplyHandler, tag uint64) error {
	e := c.Begin(opcodeGrabPointer, 1) // owner events
	e.Uint32(window)
	e.Uint16(0) // no event selected for the grab alone
	e.Uint8(1)  // the pointer asynchronous
	e.Uint8(1)  // the keyboard asynchronous
	e.Uint32(window)
	e.Uint32(0) // the window's own cursor
	e.Uint32(0) // CurrentTime
	_, err := c.Call(handler, tag)
	return err
}

// GrabStatusOf answers the status reply, GrabPointer's, tells: GrabSuccess
// where the grab is in force, and 0xff where it is an error.
func GrabStatusOf(reply []byte) uint8 {
	if reply[0] != KindReply {
		return 0xff
	}
	return reply[1]
}

// UngrabPointer sends the request ending the client's grab of the pointer,
// which does nothing where it holds none.
func (c *Conn) UngrabPointer() error {
	c.Begin(opcodeUngrabPointer, 0).Uint32(0) // CurrentTime
	_, err := c.Send()
	return err
}

// QueryPointer sends the request reading where the pointer is, whose reply,
// PointerInWindow reads, or the error it fails with, is told to handler,
// given tag.
func (c *Conn) QueryPointer(window uint32, handler ReplyHandler, tag uint64) error {
	c.Begin(opcodeQueryPointer, 0).Uint32(window)
	_, err := c.Call(handler, tag)
	return err
}

// PointerInWindow answers where reply, QueryPointer's, tells the pointer is
// relative to the window it was asked of, in pixels, and false where it is
// an error or the pointer is on another screen.
func PointerInWindow(reply []byte) (x, y int16, ok bool) {
	if reply[0] != KindReply || reply[1] == 0 {
		return 0, 0, false
	}
	le := binary.LittleEndian
	return int16(le.Uint16(reply[20:])), int16(le.Uint16(reply[22:])), true
}

// WarpPointer sends the request moving the pointer to x, y in window, in
// pixels, wherever it is, which the server answers with the motion it makes.
func (c *Conn) WarpPointer(window uint32, x, y int16) error {
	e := c.Begin(opcodeWarpPointer, 0)
	e.Uint32(0) // from anywhere
	e.Uint32(window)
	e.Pad(8) // the source's rectangle
	e.Uint16(uint16(x))
	e.Uint16(uint16(y))
	_, err := c.Send()
	return err
}
