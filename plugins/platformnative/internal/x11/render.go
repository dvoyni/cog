package x11

import "encoding/binary"

// The RENDER requests the plugin makes, each its minor opcode.
const (
	renderQueryPictFormats = 1
	renderCreatePicture    = 4
	renderFreePicture      = 7
	renderCreateCursor     = 27
	renderCreateAnimCursor = 31
)

// The sizes of QueryPictFormats' reply's parts.
const (
	pictFormatsOffset = 32
	pictFormatSize    = 28
)

// pictTypeDirect is the type of a picture format whose channels are bits of
// the pixel, as ARGB32's.
const pictTypeDirect = 1

// QueryPictFormats sends RENDER's QueryPictFormats, whose reply, told to
// handler, given tag, ARGB32FormatOf reads.
func (c *Conn) QueryPictFormats(handler ReplyHandler, tag uint64) error {
	c.Begin(c.extensions.Render.Opcode, renderQueryPictFormats)
	_, err := c.Call(handler, tag)
	return err
}

// ARGB32FormatOf answers the picture format reply, QueryPictFormats', tells
// of 32-bit pixels, alpha, red, green and blue a byte each from the highest
// down, which every RENDER server has, and false where it is an error or
// names none.
func ARGB32FormatOf(reply []byte) (uint32, bool) {
	if reply[0] != KindReply {
		return 0, false
	}
	le := binary.LittleEndian
	formats := int(le.Uint32(reply[8:]))
	for at := pictFormatsOffset; formats > 0 && at+pictFormatSize <= len(reply); at += pictFormatSize {
		formats--
		format := reply[at:]
		// The shift and mask of red, green, blue and alpha, from byte 8.
		if format[4] == pictTypeDirect && format[5] == 32 &&
			le.Uint16(format[8:]) == 16 && le.Uint16(format[10:]) == 0xff &&
			le.Uint16(format[12:]) == 8 && le.Uint16(format[14:]) == 0xff &&
			le.Uint16(format[16:]) == 0 && le.Uint16(format[18:]) == 0xff &&
			le.Uint16(format[20:]) == 24 && le.Uint16(format[22:]) == 0xff {
			return le.Uint32(format), true
		}
	}
	return 0, false
}

// CreatePicture sends RENDER's request making picture, an ID NewID
// answered, over drawable, whose pixels it reads in format.
func (c *Conn) CreatePicture(picture, drawable, format uint32) error {
	e := c.Begin(c.extensions.Render.Opcode, renderCreatePicture)
	e.Uint32(picture)
	e.Uint32(drawable)
	e.Uint32(format)
	e.Uint32(0) // no value set
	_, err := c.Send()
	return err
}

// FreePicture sends RENDER's request freeing picture.
func (c *Conn) FreePicture(picture uint32) error {
	c.Begin(c.extensions.Render.Opcode, renderFreePicture).Uint32(picture)
	_, err := c.Send()
	return err
}

// CreatePictureCursor sends RENDER's request making cursor, an ID NewID
// answered, of picture's pixels, premultiplied ARGB, its hot spot at x, y.
func (c *Conn) CreatePictureCursor(cursor, picture uint32, x, y uint16) error {
	e := c.Begin(c.extensions.Render.Opcode, renderCreateCursor)
	e.Uint32(cursor)
	e.Uint32(picture)
	e.Uint16(x)
	e.Uint16(y)
	_, err := c.Send()
	return err
}

// CreateAnimatedCursor sends RENDER's request making cursor, an ID NewID
// answered, that shows frames in turn, each a cursor for its delay in
// milliseconds, which delays holds by index, and then the first again.
func (c *Conn) CreateAnimatedCursor(cursor uint32, frames, delays []uint32) error {
	e := c.Begin(c.extensions.Render.Opcode, renderCreateAnimCursor)
	e.Uint32(cursor)
	for i, frame := range frames {
		e.Uint32(frame)
		e.Uint32(delays[i])
	}
	_, err := c.Send()
	return err
}
