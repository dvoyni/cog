package x11

import "encoding/binary"

// The core requests of windows.
const (
	opcodeCreateWindow   = 1
	opcodeDestroyWindow  = 4
	opcodeMapWindow      = 8
	opcodeChangeProperty = 18
	opcodeSendEvent      = 25
)

// The core events of windows, an event's code as EventCode answers it.
const (
	KindDestroyNotify = 17
	KindClientMessage = 33
)

// The event masks a window selects with CreateWindow, and SendEvent sends
// to the clients selecting.
const (
	EventMaskStructureNotify      = 1 << 17
	EventMaskSubstructureNotify   = 1 << 19
	EventMaskSubstructureRedirect = 1 << 20
)

// The predefined atoms of the types ChangeProperty writes.
const (
	AtomAtom     Atom = 4
	AtomCardinal Atom = 6
)

// The attributes CreateWindow sets, bits of its value mask in the order of
// its values.
const (
	attributeBackgroundPixmap = 1 << 0
	attributeEventMask        = 1 << 11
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
