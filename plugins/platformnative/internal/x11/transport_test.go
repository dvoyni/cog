package x11

import (
	"encoding/binary"
	"io"
)

// memoryTransport is a socket in memory: a test writes what the server sends
// into incoming, and reads what the connection wrote from written.
type memoryTransport struct {
	incoming  []byte
	written   []byte
	readLimit int // the most bytes one read answers, zero for any
	waiting   bool
	closed    bool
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
	t.written = append(t.written, p...)
	return len(p), nil
}

func (t *memoryTransport) wait(wait bool) error {
	t.waiting = wait
	return nil
}

func (t *memoryTransport) close() error {
	t.closed = true
	return nil
}

// started answers a connection over memory past its setup, taking requests
// up to 64 KiB, and the transport under it.
func started() (*Conn, *memoryTransport) {
	transport := &memoryTransport{}
	c := newConn(transport)
	c.setup.MaxRequestLength = 0x4000
	c.setup.ResourceIDBase = 0x0400000
	c.setup.ResourceIDMask = 0x01fffff
	return c, transport
}

// replyPacket answers a reply to the request of seq, its body after the 32
// bytes body, a multiple of four bytes, and its eighth byte on detail.
func replyPacket(seq uint16, detail byte, body []byte) []byte {
	p := make([]byte, 32, 32+len(body))
	p[0], p[1] = KindReply, detail
	binary.LittleEndian.PutUint16(p[2:], seq)
	binary.LittleEndian.PutUint32(p[4:], uint32(len(body)/4))
	return append(p, body...)
}

// errorPacket answers the error code of the request of seq.
func errorPacket(seq uint16, code byte) []byte {
	p := make([]byte, 32)
	p[0], p[1] = KindError, code
	binary.LittleEndian.PutUint16(p[2:], seq)
	return p
}

// eventPacket answers an event of code after the request of seq.
func eventPacket(code byte, seq uint16) []byte {
	p := make([]byte, 32)
	p[0] = code
	binary.LittleEndian.PutUint16(p[2:], seq)
	return p
}

// requests splits the requests the connection wrote, each answered whole.
func requests(written []byte) [][]byte {
	var out [][]byte
	for len(written) >= 4 {
		size := 4 * int(binary.LittleEndian.Uint16(written[2:]))
		out = append(out, written[:size])
		written = written[size:]
	}
	return out
}
