package x11

import "encoding/binary"

// The core requests of windows.
const (
	opcodeCreateWindow           = 1
	opcodeChangeWindowAttributes = 2
	opcodeDestroyWindow          = 4
	opcodeMapWindow              = 8
	opcodeUnmapWindow            = 10
	opcodeConfigureWindow        = 12
	opcodeChangeProperty         = 18
	opcodeGetProperty            = 20
	opcodeGetSelectionOwner      = 23
	opcodeSendEvent              = 25
	opcodeTranslateCoordinates   = 40
)

// The core events of windows, an event's code as EventCode answers it.
const (
	KindFocusIn         = 9
	KindFocusOut        = 10
	KindDestroyNotify   = 17
	KindUnmapNotify     = 18
	KindConfigureNotify = 22
	KindPropertyNotify  = 28
	KindClientMessage   = 33
)

// The event masks a window selects with CreateWindow or SelectEvents, and
// SendEvent sends to the clients selecting.
const (
	EventMaskStructureNotify      = 1 << 17
	EventMaskSubstructureNotify   = 1 << 19
	EventMaskSubstructureRedirect = 1 << 20
	EventMaskFocusChange          = 1 << 21
	EventMaskPropertyChange       = 1 << 22
)

// The predefined atoms of the types ChangeProperty writes, and of the
// properties written that have one.
const (
	AtomAtom            Atom = 4
	AtomCardinal        Atom = 6
	AtomString          Atom = 31
	AtomResourceManager Atom = 23
	AtomWMName          Atom = 39
	AtomWMClass         Atom = 67
)

// The attributes CreateWindow sets, bits of its value mask in the order of
// its values.
const (
	attributeBackgroundPixmap = 1 << 0
	attributeEventMask        = 1 << 11
)

// The values ConfigureWindow sets, bits of its value mask in the order of
// its values.
const (
	configureX      = 1 << 0
	configureY      = 1 << 1
	configureWidth  = 1 << 2
	configureHeight = 1 << 3
)

// EventCode answers the code of the event packet holds, whether the server
// or a client's SendEvent sent it.
func EventCode(packet []byte) uint8 { return packet[0] &^ sendEventBit }

// CreateWindow sends the request making window, an ID NewID answered, a
// child of parent at its top left corner, width by height pixels, of
// parent's depth and visual, with no background, so that the server never
// clears what is drawn into it, selecting eventMask's events.
func (c *Conn) CreateWindow(window, parent uint32, width, height uint16, eventMask uint32) error {
	e := c.Begin(opcodeCreateWindow, 0) // the parent's depth
	e.Uint32(window)
	e.Uint32(parent)
	e.Uint16(0) // x
	e.Uint16(0) // y
	e.Uint16(width)
	e.Uint16(height)
	e.Uint16(0) // border
	e.Uint16(1) // InputOutput
	e.Uint32(0) // the parent's visual
	e.Uint32(attributeBackgroundPixmap | attributeEventMask)
	e.Uint32(0) // background None
	e.Uint32(eventMask)
	_, err := c.Send()
	return err
}

// DestroyWindow sends the request destroying window. Its ID is the
// client's to give NewID again once the window's DestroyNotify is read,
// after every event the server sent of it.
func (c *Conn) DestroyWindow(window uint32) error {
	c.Begin(opcodeDestroyWindow, 0).Uint32(window)
	_, err := c.Send()
	return err
}

// MapWindow sends the request mapping window, which shows it once its
// ancestors are mapped, as the window manager lets it.
func (c *Conn) MapWindow(window uint32) error {
	c.Begin(opcodeMapWindow, 0).Uint32(window)
	_, err := c.Send()
	return err
}

// WithdrawWindow sends the requests withdrawing window, a child of root,
// as ICCCM asks: it is unmapped, and root is sent a synthetic UnmapNotify of
// it, which tells the window manager even where the window was unmapped
// already, minimized.
func (c *Conn) WithdrawWindow(window, root uint32) error {
	c.Begin(opcodeUnmapWindow, 0).Uint32(window)
	if _, err := c.Send(); err != nil {
		return err
	}
	e := c.Begin(opcodeSendEvent, 0) // not propagated
	e.Uint32(root)
	e.Uint32(EventMaskSubstructureNotify | EventMaskSubstructureRedirect)
	e.Uint8(KindUnmapNotify)
	e.Pad(1)
	e.Uint16(0) // the sequence number, the server's to write
	e.Uint32(root)
	e.Uint32(window)
	e.Uint8(0) // not from a configure
	e.Pad(19)
	_, err := c.Send()
	return err
}

// ResizeWindow sends the request resizing window to width by height
// pixels, which a window manager may apply, change or refuse.
func (c *Conn) ResizeWindow(window uint32, width, height uint16) error {
	e := c.Begin(opcodeConfigureWindow, 0)
	e.Uint32(window)
	e.Uint16(configureWidth | configureHeight)
	e.Pad(2)
	e.Uint32(uint32(width))
	e.Uint32(uint32(height))
	_, err := c.Send()
	return err
}

// SelectEvents sends the request selecting eventMask's events on window, a
// window of the client's or another's, as the root, in place of those the
// client selected there before.
func (c *Conn) SelectEvents(window, eventMask uint32) error {
	e := c.Begin(opcodeChangeWindowAttributes, 0)
	e.Uint32(window)
	e.Uint32(attributeEventMask)
	e.Uint32(eventMask)
	_, err := c.Send()
	return err
}

// ChangeProperty sends the request replacing window's property with values,
// 32 bits each, of type kind.
func (c *Conn) ChangeProperty(window uint32, property, kind Atom, values []uint32) error {
	e := c.Begin(opcodeChangeProperty, 0) // Replace
	e.Uint32(window)
	e.Uint32(uint32(property))
	e.Uint32(uint32(kind))
	e.Uint8(32) // format
	e.Pad(3)
	e.Uint32(uint32(len(values)))
	for _, value := range values {
		e.Uint32(value)
	}
	_, err := c.Send()
	return err
}

// MaxChangePropertyValues answers the most 32-bit values one ChangeProperty
// request holds, the server's longest request less its header.
func (c *Conn) MaxChangePropertyValues() int {
	const headerUnits = 6
	return int(c.setup.MaxRequestLength) - headerUnits
}

// ChangePropertyString sends the request replacing window's property with
// text, 8 bits a unit, of type kind: UTF8_STRING for UTF-8.
func (c *Conn) ChangePropertyString(window uint32, property, kind Atom, text string) error {
	e := c.Begin(opcodeChangeProperty, 0) // Replace
	e.Uint32(window)
	e.Uint32(uint32(property))
	e.Uint32(uint32(kind))
	e.Uint8(8) // format
	e.Pad(3)
	e.Uint32(uint32(len(text)))
	e.String(text)
	_, err := c.Send()
	return err
}

// GetProperty sends the request reading window's property, of any type, at
// most length 32-bit units of it from its start. Its reply, which
// PropertyValue reads, or the error it fails with, is told to handler,
// given tag, from the Poll or Sync that reads it.
func (c *Conn) GetProperty(window uint32, property Atom, length uint32, handler ReplyHandler, tag uint64) error {
	e := c.Begin(opcodeGetProperty, 0) // not deleted
	e.Uint32(window)
	e.Uint32(uint32(property))
	e.Uint32(0) // AnyPropertyType
	e.Uint32(0) // from its start
	e.Uint32(length)
	_, err := c.Call(handler, tag)
	return err
}

// PropertyValue reads reply, a GetProperty's: the property's type, its
// format, 8, 16 or 32 bits a unit, and the value read, empty where the
// window has no such property. The value aliases reply.
func PropertyValue(reply []byte) (kind Atom, format uint8, value []byte) {
	le := binary.LittleEndian
	format = reply[1]
	size := int(le.Uint32(reply[16:])) * int(format) / 8
	return Atom(le.Uint32(reply[8:])), format, reply[32 : 32+size]
}

// A PropertyNotify is a PropertyNotify event: window's property Atom was
// changed, or deleted.
type PropertyNotify struct {
	Window  uint32
	Atom    Atom
	Deleted bool
}

// PropertyNotifyOf reads the PropertyNotify packet holds, an event whose
// code is KindPropertyNotify.
func PropertyNotifyOf(packet []byte) PropertyNotify {
	le := binary.LittleEndian
	return PropertyNotify{Window: le.Uint32(packet[4:]), Atom: Atom(le.Uint32(packet[8:])), Deleted: packet[16] == 1}
}

// A ClientMessage is a ClientMessage event of format 32, as a window
// manager sends it to a client and the client back: WM_DELETE_WINDOW and
// _NET_WM_PING are such, on WM_PROTOCOLS.
type ClientMessage struct {
	Window uint32
	Type   Atom
	Data   [5]uint32
}

// ClientMessageOf reads the ClientMessage packet holds, an event whose code
// is KindClientMessage.
func ClientMessageOf(packet []byte) ClientMessage {
	le := binary.LittleEndian
	message := ClientMessage{Window: le.Uint32(packet[4:]), Type: Atom(le.Uint32(packet[8:]))}
	for i := range message.Data {
		message.Data[i] = le.Uint32(packet[12+4*i:])
	}
	return message
}

// SendClientMessage sends message to destination, a window, not
// propagated: to the clients selecting any of mask's events on it, or to
// the client that made it where mask is 0.
func (c *Conn) SendClientMessage(destination, mask uint32, message ClientMessage) error {
	e := c.Begin(opcodeSendEvent, 0) // not propagated
	e.Uint32(destination)
	e.Uint32(mask)
	e.Uint8(KindClientMessage)
	e.Uint8(32) // format
	e.Uint16(0) // the sequence number, the server's to write
	e.Uint32(message.Window)
	e.Uint32(uint32(message.Type))
	for _, value := range message.Data {
		e.Uint32(value)
	}
	_, err := c.Send()
	return err
}

// DestroyNotifyWindow answers the window the DestroyNotify packet holds
// tells destroyed, an event whose code is KindDestroyNotify.
func DestroyNotifyWindow(packet []byte) uint32 { return binary.LittleEndian.Uint32(packet[8:]) }

// A ConfigureNotify is a ConfigureNotify event: Window's place or size
// changed. X and Y are its origin's, outside its border, relative to its
// parent's, which is the root's but where a window manager has reparented
// it; Synthetic tells one a window manager sent, which ICCCM has place it on
// the root whatever its parent.
type ConfigureNotify struct {
	Window        uint32
	X, Y          int16
	Width, Height uint16
	Synthetic     bool
}

// ConfigureNotifyOf reads the ConfigureNotify packet holds, an event whose
// code is KindConfigureNotify.
func ConfigureNotifyOf(packet []byte) ConfigureNotify {
	le := binary.LittleEndian
	return ConfigureNotify{
		Window:    le.Uint32(packet[8:]),
		X:         int16(le.Uint16(packet[16:])),
		Y:         int16(le.Uint16(packet[18:])),
		Width:     le.Uint16(packet[20:]),
		Height:    le.Uint16(packet[22:]),
		Synthetic: packet[0]&sendEventBit != 0,
	}
}

// The details of a FocusIn or a FocusOut, among others: the focus moved
// between the window and one inside it; between windows neither of which
// holds the other; or to or from the window under the pointer, while the
// focus is the pointer's root.
const (
	FocusDetailInferior  = 2
	FocusDetailNonlinear = 3
	FocusDetailPointer   = 5
)

// The modes of a FocusIn or a FocusOut: the focus moved, or a keyboard grab
// began or ended, which moves it for the grab alone.
const (
	FocusModeNormal = 0
	FocusModeGrab   = 1
	FocusModeUngrab = 2
)

// A FocusChange is a FocusIn or a FocusOut: Window gained the keyboard's
// focus, or lost it, as Detail tells its relation to the window that lost
// or gained it, and Mode why.
type FocusChange struct {
	Window       uint32
	Detail, Mode uint8
}

// FocusChangeOf reads the FocusChange packet holds, an event whose code is
// KindFocusIn or KindFocusOut.
func FocusChangeOf(packet []byte) FocusChange {
	return FocusChange{Window: binary.LittleEndian.Uint32(packet[4:]), Detail: packet[1], Mode: packet[8]}
}

// SendFocusChange sends change, a focus event of kind, KindFocusIn or
// KindFocusOut, to destination, a window, not propagated: to the clients
// selecting any of mask's events on it, or to the client that made it where
// mask is 0. It is the event as the server makes it, but for the bit
// telling it sent.
func (c *Conn) SendFocusChange(destination, mask uint32, kind uint8, change FocusChange) error {
	e := c.Begin(opcodeSendEvent, 0) // not propagated
	e.Uint32(destination)
	e.Uint32(mask)
	e.Uint8(kind)
	e.Uint8(change.Detail)
	e.Uint16(0) // the sequence number, the server's to write
	e.Uint32(change.Window)
	e.Uint8(change.Mode)
	e.Pad(23)
	_, err := c.Send()
	return err
}

// TranslateCoordinates sends the request reading where the origin of
// window, inside its border, lies in destination, a window on the same
// screen, as the root. Its reply, which TranslatedPosition reads, or the
// error it fails with, is told to handler, given tag, from the Poll or Sync
// that reads it.
func (c *Conn) TranslateCoordinates(window, destination uint32, handler ReplyHandler, tag uint64) error {
	e := c.Begin(opcodeTranslateCoordinates, 0)
	e.Uint32(window)
	e.Uint32(destination)
	e.Uint32(0) // the origin, x and y
	_, err := c.Call(handler, tag)
	return err
}

// TranslatedPosition reads reply, a TranslateCoordinates': where the origin
// lies in the destination.
func TranslatedPosition(reply []byte) (x, y int16) {
	le := binary.LittleEndian
	return int16(le.Uint16(reply[12:])), int16(le.Uint16(reply[14:]))
}

// GetSelectionOwner sends the request reading which window owns selection.
// Its reply, which SelectionOwnerOf reads, or the error it fails with, is
// told to handler, given tag, from the Poll or Sync that reads it.
func (c *Conn) GetSelectionOwner(selection Atom, handler ReplyHandler, tag uint64) error {
	c.Begin(opcodeGetSelectionOwner, 0).Uint32(uint32(selection))
	_, err := c.Call(handler, tag)
	return err
}

// SelectionOwnerOf reads reply, a GetSelectionOwner's: the window owning the
// selection, 0 where none does.
func SelectionOwnerOf(reply []byte) uint32 { return binary.LittleEndian.Uint32(reply[8:]) }

// Roundtrip writes every request buffered and waits until the server has
// handled them all, telling the replies and events read meanwhile as Sync
// does: what they made exists on the server for every other connection, as
// a window does for the Xlib Display* a surface is made over. It may not be
// called from a handler.
func (c *Conn) Roundtrip() error {
	c.Begin(opcodeGetInputFocus, 0)
	if _, err := c.Call(ignoreReply, 0); err != nil {
		return err
	}
	return c.Sync()
}

// ignoreReply is the handler of Roundtrip's request, whose reply tells
// nothing but that it came.
func ignoreReply(uint64, []byte) {}
