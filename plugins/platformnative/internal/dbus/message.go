package dbus

import (
	"encoding/binary"
	"errors"
)

// Type is a message's type.
type Type byte

// The message types.
const (
	TypeMethodCall   Type = 1
	TypeMethodReturn Type = 2
	TypeError        Type = 3
	TypeSignal       Type = 4
)

// flagNoReplyExpected tells the peer not to answer a call.
const flagNoReplyExpected = 0x1

// The header fields' codes.
const (
	fieldPath        = 1
	fieldInterface   = 2
	fieldMember      = 3
	fieldErrorName   = 4
	fieldReplySerial = 5
	fieldDestination = 6
	fieldSender      = 7
	fieldSignature   = 8
	fieldUnixFDs     = 9
)

// fieldSignatures holds each known header field's type, by code.
var fieldSignatures = [...]byte{
	fieldPath:        'o',
	fieldInterface:   's',
	fieldMember:      's',
	fieldErrorName:   's',
	fieldReplySerial: 'u',
	fieldDestination: 's',
	fieldSender:      's',
	fieldSignature:   'g',
	fieldUnixFDs:     'u',
}

// fixedHeaderSize is the size of a header before its fields: the byte order,
// type, flags and version, the body's length, the serial and the fields'
// length.
const fixedHeaderSize = 16

// maxMessageSize is the largest message the specification allows.
const maxMessageSize = 1 << 27

var (
	errMessageTooLarge = errors.New("dbus: message larger than the specification allows")
	errBadHeader       = errors.New("dbus: malformed message header")
)

// A Handler is told a reply to a call or a matched signal. tag is what the
// call or the subscription was given. The message and every []byte it
// answers alias the connection's buffer, valid until the handler returns.
type Handler func(tag uint64, message *Message)

// A Message is a message received, its header fields read in place from the
// connection's buffer, valid while the Handler given it runs.
type Message struct {
	typ         Type
	serial      uint32
	replySerial uint32
	path        []byte
	iface       []byte
	member      []byte
	errorName   []byte
	destination []byte
	sender      []byte
	signature   []byte
	body        []byte
	bigEndian   bool
}

// Type answers the message's type.
func (m *Message) Type() Type { return m.typ }

// Serial answers the serial its sender gave it.
func (m *Message) Serial() uint32 { return m.serial }

// ReplySerial answers the serial of the call a reply or an error answers.
func (m *Message) ReplySerial() uint32 { return m.replySerial }

// Path answers the object path of a call or a signal.
func (m *Message) Path() []byte { return m.path }

// Interface answers the interface of a call or a signal.
func (m *Message) Interface() []byte { return m.iface }

// Member answers the method or signal name.
func (m *Message) Member() []byte { return m.member }

// ErrorName answers an error's name, such as
// org.freedesktop.DBus.Error.ServiceUnknown.
func (m *Message) ErrorName() []byte { return m.errorName }

// Destination answers the name the message was sent to.
func (m *Message) Destination() []byte { return m.destination }

// Sender answers the unique name of the connection that sent it, which the
// bus writes.
func (m *Message) Sender() []byte { return m.sender }

// Signature answers the body's signature.
func (m *Message) Signature() []byte { return m.signature }

// Body answers a decoder at the start of the body.
func (m *Message) Body() Decoder { return Decoder{buf: m.body, bigEndian: m.bigEndian} }

// messageSize answers the size of the message buf starts with, or 0 while
// fewer than its fixed header's bytes have come.
func messageSize(buf []byte) (int, error) {
	if len(buf) < fixedHeaderSize {
		return 0, nil
	}
	var order binary.ByteOrder = binary.LittleEndian
	switch buf[0] {
	case 'l':
	case 'B':
		order = binary.BigEndian
	default:
		return 0, errBadHeader
	}
	if buf[3] != 1 {
		return 0, errBadHeader
	}
	body := uint64(order.Uint32(buf[4:]))
	fields := uint64(order.Uint32(buf[12:]))
	size := (fixedHeaderSize+fields+7)/8*8 + body
	if size > maxMessageSize {
		return 0, errMessageTooLarge
	}
	return int(size), nil
}

// parse reads the header of the whole message buf into m, in place.
func (m *Message) parse(buf []byte) error {
	*m = Message{
		typ:       Type(buf[1]),
		bigEndian: buf[0] == 'B',
	}
	header := Decoder{buf: buf, pos: 8, bigEndian: m.bigEndian}
	m.serial = header.Uint32()
	end := header.Array('(')
	for header.More(end) {
		header.Struct()
		code := header.Byte()
		signature := header.Signature()
		if int(code) < len(fieldSignatures) && fieldSignatures[code] != 0 {
			if len(signature) != 1 || signature[0] != fieldSignatures[code] {
				return errBadHeader
			}
		} else if !singleType(signature) {
			return errBadHeader
		}
		switch code {
		case fieldPath:
			m.path = header.ObjectPath()
		case fieldInterface:
			m.iface = header.String()
		case fieldMember:
			m.member = header.String()
		case fieldErrorName:
			m.errorName = header.String()
		case fieldReplySerial:
			m.replySerial = header.Uint32()
		case fieldDestination:
			m.destination = header.String()
		case fieldSender:
			m.sender = header.String()
		case fieldSignature:
			m.signature = header.Signature()
		default:
			header.skip(bytesString(signature), 1)
		}
	}
	if header.pos != end {
		return errBadHeader
	}
	header.align(8)
	if header.err != nil || m.serial == 0 {
		return errBadHeader
	}
	m.body = buf[header.pos:]
	return nil
}

// headerFields are the header fields a message is sent with; an empty one is
// left out.
type headerFields struct {
	path, iface, member, errorName, destination, sender, signature string
	replySerial                                                    uint32
}

// encodeHeader answers the header of a message of typ with flags and fields,
// padded to 8 bytes, its body's length and its serial left zero for each send
// to fill in.
func encodeHeader(typ Type, flags byte, fields headerFields) []byte {
	e := Encoder{}
	e.Byte('l')
	e.Byte(byte(typ))
	e.Byte(flags)
	e.Byte(1)
	e.Uint32(0)
	e.Uint32(0)
	a := e.BeginArray('(')
	field := func(code byte, signature, value string) {
		if value == "" {
			return
		}
		e.Struct()
		e.Byte(code)
		e.Variant(signature)
		if signature == "g" {
			e.Signature(value)
		} else {
			e.String(value)
		}
	}
	field(fieldPath, "o", fields.path)
	field(fieldInterface, "s", fields.iface)
	field(fieldMember, "s", fields.member)
	field(fieldErrorName, "s", fields.errorName)
	if fields.replySerial != 0 {
		e.Struct()
		e.Byte(fieldReplySerial)
		e.Variant("u")
		e.Uint32(fields.replySerial)
	}
	field(fieldDestination, "s", fields.destination)
	field(fieldSender, "s", fields.sender)
	field(fieldSignature, "g", fields.signature)
	e.EndArray(a)
	e.pad(8)
	return e.buf
}

// A Method is a method call prepared once and sent with Conn.Begin and
// Conn.Send: its header is written when it is made, so a call writes only its
// serial and its body.
type Method struct {
	header  []byte
	handler Handler
}

// NewMethod prepares the call of member of iface on the object at path of
// destination, its body of signature, handler told its reply or its error. A
// nil handler asks for no reply, and none is told.
func NewMethod(destination, path, iface, member, signature string, handler Handler) *Method {
	var flags byte
	if handler == nil {
		flags = flagNoReplyExpected
	}
	return &Method{
		header: encodeHeader(TypeMethodCall, flags, headerFields{
			path:        path,
			iface:       iface,
			member:      member,
			destination: destination,
			signature:   signature,
		}),
		handler: handler,
	}
}
