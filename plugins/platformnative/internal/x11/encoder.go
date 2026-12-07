package x11

import "encoding/binary"

// An Encoder writes a request's body after the header Begin wrote, in the
// connection's byte order, little-endian. Send and Call pad the request to
// a multiple of four bytes, so a list or a string that ends it needs no pad.
type Encoder struct{ buf []byte }

// Uint8 writes v.
func (e *Encoder) Uint8(v uint8) { e.buf = append(e.buf, v) }

// Uint16 writes v.
func (e *Encoder) Uint16(v uint16) { e.buf = binary.LittleEndian.AppendUint16(e.buf, v) }

// Uint32 writes v.
func (e *Encoder) Uint32(v uint32) { e.buf = binary.LittleEndian.AppendUint32(e.buf, v) }

// Bytes writes b as it is.
func (e *Encoder) Bytes(b []byte) { e.buf = append(e.buf, b...) }

// String writes s as it is, with no length.
func (e *Encoder) String(s string) { e.buf = append(e.buf, s...) }

// Pad writes n zero bytes, an unused field's.
func (e *Encoder) Pad(n int) {
	for range n {
		e.buf = append(e.buf, 0)
	}
}
