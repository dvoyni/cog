// Package dbus is platformnative's own D-Bus client, and the IBus layer that
// speaks over it, InputContext. The client authenticates with SASL EXTERNAL
// over a unix socket and says Hello, sends calls whose headers were written
// once, and reads what comes back in place from a reused buffer: replies told
// to the call's handler through a ring of pending calls keyed by serial, and
// signals to the subscriptions they match. Nothing waits: Poll, from the
// pump, reads what is pending and returns. Sending a call and receiving its
// reply or a signal allocate nothing once the buffers have grown to the
// messages' size.
//
// A Conn is used from one goroutine, the main thread, with no lock.
package dbus

import (
	"bytes"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"os"
	"strconv"
	"strings"
)

// The bus's own name, object and interface.
const (
	busName      = "org.freedesktop.DBus"
	busPath      = "/org/freedesktop/DBus"
	busInterface = "org.freedesktop.DBus"
)

// The sizes the buffers and the ring start at.
const (
	initialInSize      = 4096
	initialOutSize     = 1024
	initialPendingSize = 16
	maxAuthLine        = 512
)

var (
	// ErrClosed is what a closed connection answers.
	ErrClosed = errors.New("dbus: connection closed")

	errNoBegin       = errors.New("dbus: Send without Begin")
	errPollInHandler = errors.New("dbus: Poll called from a handler")
)

// The calls a connection makes of the bus to subscribe and unsubscribe.
var (
	addMatch    = NewMethod(busName, busPath, busInterface, "AddMatch", "s", nil)
	removeMatch = NewMethod(busName, busPath, busInterface, "RemoveMatch", "s", nil)
)

// transport is a connected socket that never waits.
type transport interface {
	// read reads what is pending into p, answering 0 and no error when
	// nothing is, and io.EOF once the peer has closed.
	read(p []byte) (int, error)
	// write writes what of p it can without waiting.
	write(p []byte) (int, error)
	close() error
}

// A Conn is a connection to a message bus.
type Conn struct {
	transport     transport
	err           error // the error the connection stopped with, sticky; its socket is closed
	authenticated bool  // the server's OK has come
	polling       bool  // Poll is dispatching
	unique        string
	serial        uint32

	out     []byte // messages waiting to be written, from sent on
	sent    int
	method  *Method // the method Begin started, until Send
	encoder Encoder // the message Begin started, its own buffer

	in      []byte // bytes read, up to inEnd
	inEnd   int
	message Message

	pending       []pendingCall // a ring of a power of two, each call at its serial's slot or the next free one
	subscriptions []subscription
	calls         Handler // told the method calls made of this connection, set by a test's stand-in service alone
}

// pendingCall is a call sent whose reply has not come.
type pendingCall struct {
	serial  uint32 // zero for a free slot
	tag     uint64
	handler Handler
}

// A Match is what a signal is subscribed to by. An empty field matches any.
type Match struct {
	// Sender is the name that sends it. The bus filters on it, a well-known
	// name included. The connection matches it too where it is a unique name
	// or the bus's own, the names a signal carries as its sender; a
	// well-known name of another is left to the bus, so two subscriptions
	// differing only in such a sender are told each other's signals.
	Sender    string
	Path      string
	Interface string
	Member    string
	// Arg0 is the signal's first argument, a string, such as the name a
	// NameOwnerChanged is about.
	Arg0 string
}

// A Subscription is a signal subscription that Unsubscribe ends.
type Subscription int

type subscription struct {
	match   Match
	rule    string
	tag     uint64
	handler Handler // nil for a free slot
}

// Dial connects to the bus at address, such as SessionBusAddress's, trying
// the unix sockets it names in turn. It sends the authentication and Hello
// and returns without waiting for their answers, which Poll reads: calls can
// be sent at once, and the bus takes them in order. UniqueName answers the
// connection's name once Hello's reply has come.
func Dial(address string) (*Conn, error) {
	names, err := socketNames(address, abstractSockets)
	if err != nil {
		return nil, err
	}
	for _, name := range names {
		var t transport
		if t, err = dialSocket(name); err == nil {
			return newConn(t)
		}
	}
	return nil, err
}

// newConn starts a connection over t: SASL EXTERNAL for the process's user,
// BEGIN and Hello, written together.
func newConn(t transport) (*Conn, error) {
	c := &Conn{
		transport: t,
		out:       make([]byte, 0, initialOutSize),
		in:        make([]byte, initialInSize),
		pending:   make([]pendingCall, initialPendingSize),
	}
	uid := strconv.Itoa(os.Getuid())
	c.out = append(c.out, 0)
	c.out = append(c.out, "AUTH EXTERNAL "...)
	c.out = hex.AppendEncode(c.out, []byte(uid))
	c.out = append(c.out, "\r\nBEGIN\r\n"...)
	hello := NewMethod(busName, busPath, busInterface, "Hello", "", func(_ uint64, m *Message) {
		if m.Type() == TypeError {
			c.fail(errors.New("dbus: Hello failed: " + string(m.ErrorName())))
			return
		}
		body := m.Body()
		c.unique = string(body.String())
	})
	c.Begin(hello)
	if _, err := c.Send(0); err != nil {
		return nil, err
	}
	return c, nil
}

// UniqueName answers the name the bus gave the connection, or "" until
// Hello's reply has come.
func (c *Conn) UniqueName() string { return c.unique }

// Close closes the connection. Pending calls are never answered.
func (c *Conn) Close() error {
	if c.err != nil {
		return nil
	}
	c.err = ErrClosed
	return c.transport.close()
}

// fail stops the connection with err.
func (c *Conn) fail(err error) {
	if c.err != nil {
		return
	}
	c.err = err
	_ = c.transport.close()
}

// Begin starts a call of m and answers the encoder its body is written with,
// in m's signature, before Send sends it. A call begun and not sent is
// dropped by the next Begin. Nothing else may be sent between the two:
// Subscribe and Unsubscribe send calls of their own.
func (c *Conn) Begin(m *Method) *Encoder {
	c.method = m
	c.encoder.buf = append(c.encoder.buf[:0], m.header...)
	c.encoder.base = len(m.header)
	return &c.encoder
}

// Send sends the call Begin started, and answers its serial. Its method's
// handler is told the reply, given tag, from Poll. What the socket cannot
// take at once is sent by the next Poll.
func (c *Conn) Send(tag uint64) (uint32, error) {
	m := c.method
	if m == nil {
		return 0, errNoBegin
	}
	c.method = nil
	if c.err != nil {
		return 0, c.err
	}
	c.serial++
	if c.serial == 0 {
		c.serial = 1
	}
	message := c.encoder.buf
	binary.LittleEndian.PutUint32(message[4:], uint32(len(message)-c.encoder.base))
	binary.LittleEndian.PutUint32(message[8:], c.serial)
	c.out = append(c.out, message...)
	if m.handler != nil {
		c.addPending(pendingCall{serial: c.serial, tag: tag, handler: m.handler})
	}
	if err := c.flush(); err != nil {
		c.fail(err)
		return 0, err
	}
	return c.serial, nil
}

// Cancel forgets the call of serial: its reply, should one come, is told to
// no one.
func (c *Conn) Cancel(serial uint32) { c.takePending(serial) }

// Subscribe tells handler, given tag, each signal that match matches, asking
// the bus to route them with AddMatch.
func (c *Conn) Subscribe(match Match, tag uint64, handler Handler) (Subscription, error) {
	s := subscription{match: match, rule: match.rule(), tag: tag, handler: handler}
	if !carriedSender(match.Sender) {
		s.match.Sender = "" // left to the bus
	}
	c.Begin(addMatch).String(s.rule)
	if _, err := c.Send(0); err != nil {
		return 0, err
	}
	for i := range c.subscriptions {
		if c.subscriptions[i].handler == nil {
			c.subscriptions[i] = s
			return Subscription(i), nil
		}
	}
	c.subscriptions = append(c.subscriptions, s)
	return Subscription(len(c.subscriptions) - 1), nil
}

// Unsubscribe ends s, once, asking the bus with RemoveMatch.
func (c *Conn) Unsubscribe(s Subscription) error {
	sub := &c.subscriptions[s]
	if sub.handler == nil {
		return nil
	}
	rule := sub.rule
	*sub = subscription{}
	c.Begin(removeMatch).String(rule)
	_, err := c.Send(0)
	return err
}

// Poll writes what waits to be written, reads what is pending, and tells
// each reply and matched signal to its handler, then returns without
// waiting. An error stops the connection: it answers it from then on.
func (c *Conn) Poll() error {
	if c.err != nil {
		return c.err
	}
	if c.polling {
		return errPollInHandler
	}
	c.polling = true
	err := c.poll()
	c.polling = false
	if err != nil {
		c.fail(err)
		return c.err
	}
	return nil
}

func (c *Conn) poll() error {
	if err := c.flush(); err != nil {
		return err
	}
	for {
		room := len(c.in) - c.inEnd
		n, err := c.transport.read(c.in[c.inEnd:])
		if err != nil {
			return err
		}
		if n == 0 {
			break
		}
		c.inEnd += n
		if err := c.process(); err != nil {
			return err
		}
		if n < room {
			break // a short read has drained the socket
		}
	}
	return c.flush()
}

// flush writes what of out the socket takes.
func (c *Conn) flush() error {
	for c.sent < len(c.out) {
		n, err := c.transport.write(c.out[c.sent:])
		if err != nil {
			return err
		}
		if n == 0 {
			break
		}
		c.sent += n
	}
	if c.sent == len(c.out) {
		c.out = c.out[:0]
		c.sent = 0
	}
	return nil
}

// process handles every whole message read, then moves what is left of the
// next to the buffer's start, growing the buffer where that message is
// larger, so the next read has room.
func (c *Conn) process() error {
	start := 0
	if !c.authenticated {
		n, err := c.readAuthReply()
		if err != nil || !c.authenticated {
			return err
		}
		start = n
	}
	need := 0
	for {
		buf := c.in[start:c.inEnd]
		size, err := messageSize(buf)
		if err != nil {
			return err
		}
		if size == 0 || size > len(buf) {
			need = size
			break
		}
		if err := c.message.parse(buf[:size]); err != nil {
			return err
		}
		c.dispatch(&c.message)
		if c.err != nil {
			return c.err
		}
		start += size
	}
	in := c.in
	if need > len(in) {
		in = make([]byte, max(need, 2*len(in)))
	}
	if start > 0 || len(in) != len(c.in) {
		c.inEnd = copy(in, c.in[start:c.inEnd])
		c.in = in
	}
	return nil
}

// readAuthReply reads the server's answer to the authentication, which
// comes as a line before the first message, and answers the line's length.
func (c *Conn) readAuthReply() (int, error) {
	buf := c.in[:c.inEnd]
	end := bytes.Index(buf, []byte("\r\n"))
	if end < 0 {
		if len(buf) > maxAuthLine {
			return 0, errors.New("dbus: authentication answer too long")
		}
		return 0, nil
	}
	if line := buf[:end]; !bytes.HasPrefix(line, []byte("OK ")) {
		return 0, errors.New("dbus: authentication refused: " + strconv.Quote(string(line)))
	}
	c.authenticated = true
	return end + 2, nil
}

// dispatch tells m to the handler of the call it answers, or of each
// subscription it matches. A call to this connection is left unanswered.
func (c *Conn) dispatch(m *Message) {
	switch m.typ {
	case TypeMethodCall:
		if c.calls != nil {
			c.calls(0, m)
		}
	case TypeMethodReturn, TypeError:
		if p, ok := c.takePending(m.replySerial); ok {
			p.handler(p.tag, m)
		}
	case TypeSignal:
		for i := 0; i < len(c.subscriptions); i++ {
			s := &c.subscriptions[i]
			if handler, tag := s.handler, s.tag; handler != nil && s.match.matches(m) {
				handler(tag, m)
			}
		}
	}
}

// addPending puts p in the ring, at its serial's slot or the next free one,
// doubling the ring where it is full.
func (c *Conn) addPending(p pendingCall) {
	for {
		mask := uint32(len(c.pending) - 1)
		for i := range uint32(len(c.pending)) {
			if slot := &c.pending[(p.serial+i)&mask]; slot.serial == 0 {
				*slot = p
				return
			}
		}
		ring := c.pending
		c.pending = make([]pendingCall, 2*len(ring))
		for _, q := range ring {
			c.addPending(q)
		}
	}
}

// takePending removes the call of serial from the ring and answers it.
func (c *Conn) takePending(serial uint32) (pendingCall, bool) {
	if serial == 0 {
		return pendingCall{}, false
	}
	mask := uint32(len(c.pending) - 1)
	for i := range uint32(len(c.pending)) {
		if slot := &c.pending[(serial+i)&mask]; slot.serial == serial {
			p := *slot
			*slot = pendingCall{}
			return p, true
		}
	}
	return pendingCall{}, false
}

// matches answers whether the signal m matches match: its sender, which
// Subscribe leaves empty where a signal does not carry it, path, interface,
// member and first argument.
func (match *Match) matches(m *Message) bool {
	return (match.Sender == "" || string(m.sender) == match.Sender) &&
		(match.Path == "" || string(m.path) == match.Path) &&
		(match.Interface == "" || string(m.iface) == match.Interface) &&
		(match.Member == "" || string(m.member) == match.Member) &&
		(match.Arg0 == "" || match.arg0Matches(m))
}

// carriedSender answers whether a signal sent by name carries name itself as
// its sender: a unique name, or the bus's own.
func carriedSender(name string) bool { return strings.HasPrefix(name, ":") || name == busName }

// arg0Matches answers whether m's first argument is the string Arg0.
func (match *Match) arg0Matches(m *Message) bool {
	if len(m.signature) == 0 || m.signature[0] != 's' {
		return false
	}
	body := m.Body()
	arg0 := body.String()
	return body.Err() == nil && string(arg0) == match.Arg0
}

// rule answers the bus's match rule for match.
func (match *Match) rule() string {
	var b strings.Builder
	b.WriteString("type='signal'")
	for _, kv := range [...][2]string{
		{"sender", match.Sender},
		{"path", match.Path},
		{"interface", match.Interface},
		{"member", match.Member},
		{"arg0", match.Arg0},
	} {
		if kv[1] == "" {
			continue
		}
		b.WriteString("," + kv[0] + "='")
		b.WriteString(strings.ReplaceAll(kv[1], "'", `'\''`))
		b.WriteString("'")
	}
	return b.String()
}
