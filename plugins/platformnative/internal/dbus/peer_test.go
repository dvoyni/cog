package dbus

import (
	"encoding/binary"
	"io"
)

// The input context a test's signals come from, shaped as IBus's.
const (
	inputContextPath      = "/org/freedesktop/IBus/InputContext_7"
	inputContextInterface = "org.freedesktop.IBus.InputContext"
)

// newSignal prepares a signal as a peer such as IBus sends it, sent with
// Conn.Begin and Conn.Send.
func newSignal(destination, path, iface, member, signature string) *Method {
	return &Method{header: encodeHeader(TypeSignal, flagNoReplyExpected, headerFields{
		path:        path,
		iface:       iface,
		member:      member,
		destination: destination,
		signature:   signature,
	})}
}

// encodeMessage answers a whole message of typ with fields, serial and the
// body body writes, as a peer sends it.
func encodeMessage(typ Type, serial uint32, fields headerFields, body func(e *Encoder)) []byte {
	e := Encoder{buf: encodeHeader(typ, 0, fields)}
	e.base = len(e.buf)
	if body != nil {
		body(&e)
	}
	binary.LittleEndian.PutUint32(e.buf[4:], uint32(len(e.buf)-e.base))
	binary.LittleEndian.PutUint32(e.buf[8:], serial)
	return e.buf
}

// commitText writes the body of IBus's CommitText signal: an IBusText in a
// variant, text its third field.
func commitText(e *Encoder, text string) {
	e.Variant("(sa{sv}sv)")
	e.Struct()
	e.String("IBusText")
	e.EndArray(e.BeginArray('{'))
	e.String(text)
	e.Variant("(sa{sv}av)")
	e.Struct()
	e.String("IBusAttrList")
	e.EndArray(e.BeginArray('{'))
	e.EndArray(e.BeginArray('v'))
}

// readCommitText reads the text of a CommitText signal's body, in place.
func readCommitText(m *Message) []byte {
	d := m.Body()
	d.Variant()
	d.Struct()
	d.String()
	d.Skip("a{sv}")
	text := d.String()
	if d.Err() != nil {
		return nil
	}
	return text
}

// memoryTransport is a socket in memory: a test writes what the peer sends
// into incoming, and reads what the connection wrote from written.
type memoryTransport struct {
	incoming   []byte
	written    []byte
	readLimit  int // the most bytes one read answers, zero for any
	writeLimit int // the most bytes one write takes, zero for any
	closed     bool
}

func (t *memoryTransport) read(p []byte) (int, error) {
	if t.closed {
		return 0, io.EOF
	}
	n := len(t.incoming)
	if t.readLimit > 0 {
		n = min(n, t.readLimit)
	}
	n = copy(p, t.incoming[:n])
	t.incoming = t.incoming[:copy(t.incoming, t.incoming[n:])]
	return n, nil
}

func (t *memoryTransport) write(p []byte) (int, error) {
	n := len(p)
	if t.writeLimit > 0 {
		n = min(n, t.writeLimit)
	}
	t.written = append(t.written, p[:n]...)
	return n, nil
}

func (t *memoryTransport) close() error {
	t.closed = true
	return nil
}
