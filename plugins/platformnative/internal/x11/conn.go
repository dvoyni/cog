// Package x11 is platformnative's own X11 client, over the wire protocol in
// Go with no Xlib. Dial connects over a unix socket, the abstract name first
// and then the path, authorizes with the MIT-MAGIC-COOKIE-1 the authority
// file holds, reads the setup and negotiates the extensions the plugin uses,
// their queries sent together. After that nothing waits but Roundtrip, as a
// window opens: a request is written into a reused buffer, Poll writes what
// is buffered and reads what is pending, and a reply is told to its
// request's handler, matched by sequence number, at whichever Poll reads it.
// Writing requests and reading events, replies and errors allocate nothing
// once the buffers have grown to their size. Beside the Conn, XlibDisplay
// opens the process's one Xlib Display*, for wgpu's surface alone.
//
// A Conn is used from one goroutine, the main thread, with no lock.
package x11

import (
	"encoding/binary"
	"errors"
	"math/bits"
)

// The kinds of packet the server sends, its first byte: an event's is its
// code, with sendEventBit set where a client sent it.
const (
	KindError        = 0
	KindReply        = 1
	KindGenericEvent = 35
	kindKeymapNotify = 11 // the one event that carries no sequence number
	sendEventBit     = 0x80
)

// The sizes the buffers and the ring of pending replies start at.
const (
	initialInSize      = 64 << 10
	initialOutSize     = 16 << 10
	initialPendingSize = 64
)

// maxUnreplied is the most requests sent in a row with no reply before the
// connection sends a GetInputFocus of its own, so that a packet comes back
// at least once in each 65,536 requests and sequence numbers, 16 bits on the
// wire, widen without doubt.
const maxUnreplied = 0xff00

// The core requests the connection makes itself.
const (
	opcodeInternAtom     = 16
	opcodeGetInputFocus  = 43
	opcodeQueryExtension = 98
)

var (
	// ErrClosed is what a closed connection answers.
	ErrClosed = errors.New("x11: connection closed")
	// ErrRequestTooLong is what Send and Call answer for a request longer
	// than the server takes, which is dropped.
	ErrRequestTooLong = errors.New("x11: request longer than the server takes")
	// ErrIDsExhausted is what NewID answers once every resource ID the
	// server gave the client is in use.
	ErrIDsExhausted = errors.New("x11: resource IDs exhausted")

	errNoBegin       = errors.New("x11: Send or Call without Begin")
	errPollInHandler = errors.New("x11: Poll or Sync called from a handler")
)

// transport is a connected socket.
type transport interface {
	// read reads what is pending into p, answering 0 and no error when
	// nothing is and the socket does not wait, and io.EOF once the server
	// has closed.
	read(p []byte) (int, error)
	// write writes what of p it can, all of it where the socket waits.
	write(p []byte) (int, error)
	// wait makes read and write wait, or never wait.
	wait(bool) error
	close() error
}

// A ReplyHandler is told the reply to a request Call sent, given the tag the
// call was given, or the error the request failed with, a packet whose first
// byte is KindError, which ErrorOf reads. The packet aliases the read buffer,
// valid only while the handler runs.
type ReplyHandler func(tag uint64, reply []byte)

// An EventHandler is told each event read, a generic event's whole length,
// and each error of a request that has no reply, a packet whose first byte
// is KindError. The packet aliases the read buffer, valid only while the
// handler runs.
type EventHandler func(packet []byte)

// A Conn is a connection to an X server.
type Conn struct {
	transport  transport
	err        error // the error the connection stopped with, sticky; its socket is closed
	polling    bool  // Poll or Sync is reading
	setup      Setup
	extensions Extensions
	events     EventHandler

	begun   bool
	encoder Encoder // the request Begin started, its own buffer
	out     []byte  // requests waiting to be written, from sent on
	sent    int
	seq     uint64 // the sequence number of the last request sent
	replied uint64 // the sequence number of the last request sent that has a reply
	seen    uint64 // the sequence number of the last packet read, widened

	in    []byte // bytes read, up to inEnd
	inEnd int

	pending      []pendingReply // a ring of a power of two, oldest at pendingHead
	pendingHead  int
	pendingCount int

	lastID  uint32 // the counter of the last resource ID made, under the mask's shift
	freeIDs []uint32
}

// pendingReply is a request sent whose reply has not come.
type pendingReply struct {
	seq     uint64
	tag     uint64
	handler ReplyHandler
}

// newConn makes a connection over t, its setup not yet read.
func newConn(t transport) *Conn {
	return &Conn{
		transport: t,
		encoder:   Encoder{buf: make([]byte, 0, 256)},
		out:       make([]byte, 0, initialOutSize),
		in:        make([]byte, initialInSize),
		pending:   make([]pendingReply, initialPendingSize),
	}
}

// Setup answers what the server told at connecting, the screen DISPLAY
// names among it. It is the connection's own, read only.
func (c *Conn) Setup() *Setup { return &c.setup }

// Extensions answers the extensions Dial negotiated. It is the connection's
// own, read only.
func (c *Conn) Extensions() *Extensions { return &c.extensions }

// SetEventHandler makes handler the one told each event, and each error of
// a request with no reply, from then on.
func (c *Conn) SetEventHandler(handler EventHandler) { c.events = handler }

// Close closes the connection, after writing what of the buffered requests
// the socket takes. Pending requests are never answered.
func (c *Conn) Close() error {
	if c.err != nil {
		return nil
	}
	_ = c.flush()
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

// Begin starts a request of the major opcode major, its second byte data,
// an extension's minor opcode or a core request's own field, and answers
// the encoder its body is written with before Send or Call sends it. A
// request begun and not sent is dropped by the next Begin.
func (c *Conn) Begin(major, data uint8) *Encoder {
	c.begun = true
	c.encoder.buf = append(c.encoder.buf[:0], major, data, 0, 0)
	return &c.encoder
}

// Send sends the request Begin started, one that has no reply, and answers
// its sequence number. An error it fails with is told to the event handler.
// It is written at the next Poll or Sync.
func (c *Conn) Send() (uint64, error) { return c.send(nil, 0, false) }

// Call sends the request Begin started, one that has a reply, and answers
// its sequence number. Its reply, or the error it fails with, is told to
// handler, given tag, from the Poll or Sync that reads it. It is written at
// the next Poll or Sync.
func (c *Conn) Call(handler ReplyHandler, tag uint64) (uint64, error) {
	return c.send(handler, tag, true)
}

func (c *Conn) send(handler ReplyHandler, tag uint64, reply bool) (uint64, error) {
	if !c.begun {
		return 0, errNoBegin
	}
	c.begun = false
	if c.err != nil {
		return 0, c.err
	}
	request := c.encoder.buf
	for len(request)%4 != 0 {
		request = append(request, 0)
	}
	c.encoder.buf = request
	units := len(request) / 4
	if units > int(c.setup.MaxRequestLength) {
		return 0, ErrRequestTooLong
	}
	binary.LittleEndian.PutUint16(request[2:], uint16(units))
	if !reply && c.seq-c.replied >= maxUnreplied {
		c.out = append(c.out, opcodeGetInputFocus, 0, 1, 0)
		c.seq++
		c.replied = c.seq
	}
	c.out = append(c.out, request...)
	c.seq++
	if reply {
		c.replied = c.seq
		c.pushPending(pendingReply{seq: c.seq, tag: tag, handler: handler})
	}
	return c.seq, nil
}

// Poll writes what waits to be written, reads what is pending, and tells
// each reply to its request's handler and each event to the event handler,
// then returns without waiting. An error stops the connection: it answers
// it from then on. It may not be called from a handler it tells.
func (c *Conn) Poll() error {
	if err := c.startReading(); err != nil {
		return err
	}
	return c.stopReading(c.poll())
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
		c.process()
		if c.err != nil {
			return c.err
		}
		if n < room {
			break // a short read has drained the socket
		}
	}
	return c.flush()
}

// Sync writes every request buffered and waits until the reply to each one
// pending has come, telling them and the events before them as Poll does.
// It waits, made while the connection starts and by Roundtrip as a window
// opens: in the pump, a reply is told at whichever Poll reads it. It may not
// be called from a handler.
func (c *Conn) Sync() error {
	if err := c.startReading(); err != nil {
		return err
	}
	return c.stopReading(c.sync())
}

func (c *Conn) sync() error {
	if err := c.transport.wait(true); err != nil {
		return err
	}
	if err := c.flush(); err != nil {
		return err
	}
	for c.pendingCount > 0 {
		n, err := c.transport.read(c.in[c.inEnd:])
		if err != nil {
			return err
		}
		if n == 0 {
			return errors.New("x11: the server sent nothing while replies were awaited")
		}
		c.inEnd += n
		c.process()
		if c.err != nil {
			return c.err
		}
	}
	return c.transport.wait(false)
}

// startReading marks the connection reading, refusing where it has stopped
// or where a handler Poll or Sync told calls it.
func (c *Conn) startReading() error {
	if c.err != nil {
		return c.err
	}
	if c.polling {
		return errPollInHandler
	}
	c.polling = true
	return nil
}

// stopReading marks the connection done reading, stopping it where err, the
// reading's, is not nil, and answers the error it stopped with.
func (c *Conn) stopReading(err error) error {
	c.polling = false
	if err != nil {
		c.fail(err)
		return c.err
	}
	return nil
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

// process handles every whole packet read, then moves what is left of the
// next to the buffer's start, growing the buffer where that packet is
// larger, so the next read has room.
func (c *Conn) process() {
	start, need := 0, 0
	for {
		buf := c.in[start:c.inEnd]
		size := PacketSize(buf)
		if size == 0 || size > len(buf) {
			need = max(size, 32)
			break
		}
		c.dispatch(buf[:size])
		if c.err != nil {
			return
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
}

// PacketSize answers the size of the packet buf starts with, or 0 where buf
// holds too little of it to tell: 32 bytes, and four bytes more for each
// unit of a reply's or a generic event's length.
func PacketSize(buf []byte) int {
	if len(buf) < 32 {
		return 0
	}
	if buf[0] == KindReply || buf[0]&^sendEventBit == KindGenericEvent {
		return 32 + 4*int(binary.LittleEndian.Uint32(buf[4:]))
	}
	return 32
}

// dispatch tells packet to the handler of the request it answers, or to the
// event handler.
func (c *Conn) dispatch(packet []byte) {
	if packet[0]&^sendEventBit != kindKeymapNotify {
		c.seen = c.widen(binary.LittleEndian.Uint16(packet[2:]))
	}
	if packet[0] == KindReply || packet[0] == KindError {
		// Replies and errors come in the order of their requests, so every
		// request pending before this packet's is never answered.
		for c.pendingCount > 0 && c.pending[c.pendingHead].seq < c.seen {
			c.popPending()
		}
		if c.pendingCount > 0 && c.pending[c.pendingHead].seq == c.seen {
			p := c.popPending()
			if p.handler != nil {
				p.handler(p.tag, packet)
			}
			return
		}
		if packet[0] == KindReply {
			return // the connection's own GetInputFocus
		}
	}
	if c.events != nil {
		c.events(packet)
	}
}

// widen answers the sequence number whose low 16 bits are wire, the first at
// or after the last one read.
func (c *Conn) widen(wire uint16) uint64 {
	seq := c.seen&^0xffff | uint64(wire)
	if seq < c.seen {
		seq += 0x10000
	}
	return seq
}

// pushPending adds p after the newest request pending, doubling the ring
// where it is full.
func (c *Conn) pushPending(p pendingReply) {
	if c.pendingCount == len(c.pending) {
		ring := make([]pendingReply, 2*len(c.pending))
		for i := range c.pendingCount {
			ring[i] = c.pending[(c.pendingHead+i)&(len(c.pending)-1)]
		}
		c.pending, c.pendingHead = ring, 0
	}
	c.pending[(c.pendingHead+c.pendingCount)&(len(c.pending)-1)] = p
	c.pendingCount++
}

// popPending removes the oldest request pending and answers it.
func (c *Conn) popPending() pendingReply {
	p := c.pending[c.pendingHead]
	c.pending[c.pendingHead] = pendingReply{}
	c.pendingHead = (c.pendingHead + 1) & (len(c.pending) - 1)
	c.pendingCount--
	return p
}

// NewID answers a resource ID for a window, a cursor or any other resource
// the client makes, one FreeID gave back where there is one.
func (c *Conn) NewID() (uint32, error) {
	if n := len(c.freeIDs); n > 0 {
		id := c.freeIDs[n-1]
		c.freeIDs = c.freeIDs[:n-1]
		return id, nil
	}
	mask := c.setup.ResourceIDMask
	shift := bits.TrailingZeros32(mask)
	if mask == 0 || c.lastID >= mask>>shift {
		return 0, ErrIDsExhausted
	}
	c.lastID++
	return c.setup.ResourceIDBase | c.lastID<<shift, nil
}

// FreeID gives back id, of a resource the server has freed, for NewID to
// answer again.
func (c *Conn) FreeID(id uint32) { c.freeIDs = append(c.freeIDs, id) }
