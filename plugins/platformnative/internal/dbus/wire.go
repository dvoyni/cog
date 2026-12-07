package dbus

import (
	"encoding/binary"
	"errors"
	"math"
	"unsafe"
)

// errMalformed is the error a Decoder stops with on bytes that do not hold
// the value read, too short, misaligned or with a bad signature.
var errMalformed = errors.New("dbus: malformed message")

// maxVariantDepth bounds how deep Skip follows variants inside variants, as
// the specification bounds a message's nesting, so a hostile message cannot
// exhaust the stack.
const maxVariantDepth = 64

// An Encoder writes a message body in D-Bus's wire format, little-endian,
// into a buffer it appends to. Conn.Begin hands out the connection's own,
// already holding the method's header. Each value is padded to its alignment,
// counted from the body's start. Nothing checks the values against the
// method's signature: writing them in its order is the caller's part.
type Encoder struct {
	buf  []byte
	base int // where the body starts in buf, which alignment counts from
}

// An Array is the place of an array's length, which EndArray fills in.
type Array struct {
	length, start int
}

// pad appends zeros until the body's length is a multiple of n.
func (e *Encoder) pad(n int) {
	for (len(e.buf)-e.base)%n != 0 {
		e.buf = append(e.buf, 0)
	}
}

// Byte writes a byte, signature y.
func (e *Encoder) Byte(v byte) { e.buf = append(e.buf, v) }

// Bool writes a boolean, signature b.
func (e *Encoder) Bool(v bool) {
	var u uint32
	if v {
		u = 1
	}
	e.Uint32(u)
}

// Int16 writes a signed 16-bit integer, signature n.
func (e *Encoder) Int16(v int16) { e.Uint16(uint16(v)) }

// Uint16 writes an unsigned 16-bit integer, signature q.
func (e *Encoder) Uint16(v uint16) {
	e.pad(2)
	e.buf = binary.LittleEndian.AppendUint16(e.buf, v)
}

// Int32 writes a signed 32-bit integer, signature i.
func (e *Encoder) Int32(v int32) { e.Uint32(uint32(v)) }

// Uint32 writes an unsigned 32-bit integer, signature u.
func (e *Encoder) Uint32(v uint32) {
	e.pad(4)
	e.buf = binary.LittleEndian.AppendUint32(e.buf, v)
}

// Int64 writes a signed 64-bit integer, signature x.
func (e *Encoder) Int64(v int64) { e.Uint64(uint64(v)) }

// Uint64 writes an unsigned 64-bit integer, signature t.
func (e *Encoder) Uint64(v uint64) {
	e.pad(8)
	e.buf = binary.LittleEndian.AppendUint64(e.buf, v)
}

// Float64 writes a double, signature d.
func (e *Encoder) Float64(v float64) { e.Uint64(math.Float64bits(v)) }

// String writes a string, signature s.
func (e *Encoder) String(v string) {
	e.Uint32(uint32(len(v)))
	e.buf = append(e.buf, v...)
	e.buf = append(e.buf, 0)
}

// ObjectPath writes an object path, signature o.
func (e *Encoder) ObjectPath(v string) { e.String(v) }

// Signature writes a signature, signature g.
func (e *Encoder) Signature(v string) {
	e.buf = append(e.buf, byte(len(v)))
	e.buf = append(e.buf, v...)
	e.buf = append(e.buf, 0)
}

// Variant writes a variant's signature, signature v. The one value it names
// is written next.
func (e *Encoder) Variant(signature string) { e.Signature(signature) }

// Struct starts a struct or a dict entry, signature ( or {: its fields are
// written next, and nothing ends it.
func (e *Encoder) Struct() { e.pad(8) }

// BeginArray starts an array whose elements' signature starts with element,
// such as 's' or '{', signature a. Its elements are written next, and
// EndArray ends it.
func (e *Encoder) BeginArray(element byte) Array {
	e.pad(4)
	length := len(e.buf)
	e.buf = append(e.buf, 0, 0, 0, 0)
	e.pad(alignment(element))
	return Array{length: length, start: len(e.buf)}
}

// EndArray ends the array a, writing its length.
func (e *Encoder) EndArray(a Array) {
	binary.LittleEndian.PutUint32(e.buf[a.length:], uint32(len(e.buf)-a.start))
}

// alignment answers the alignment of the type whose signature starts with c.
func alignment(c byte) int {
	switch c {
	case 'n', 'q':
		return 2
	case 'b', 'i', 'u', 'h', 's', 'o', 'a':
		return 4
	case 'x', 't', 'd', '(', '{':
		return 8
	default: // y, g, v
		return 1
	}
}

// A Decoder reads a message body, or a part of one, in place. Its first error
// sticks: every later read answers a zero value, and Err tells it. What it
// answers as a []byte aliases the message, valid while the handler given the
// message runs.
type Decoder struct {
	buf       []byte
	pos       int
	bigEndian bool
	err       error
}

// order answers the byte order the decoder reads in.
func (d *Decoder) order() binary.ByteOrder {
	if d.bigEndian {
		return binary.BigEndian
	}
	return binary.LittleEndian
}

// Err answers the first error a read met, or nil.
func (d *Decoder) Err() error { return d.err }

// More answers whether the decoder has not reached end, an offset Array
// answered, and has met no error.
func (d *Decoder) More(end int) bool { return d.err == nil && d.pos < end }

// fail stops the decoder.
func (d *Decoder) fail() {
	if d.err == nil {
		d.err = errMalformed
	}
}

// align skips the padding up to a multiple of n.
func (d *Decoder) align(n int) {
	p := (d.pos + n - 1) / n * n
	if p > len(d.buf) {
		d.fail()
		return
	}
	d.pos = p
}

// take answers the next n bytes, aligned to align.
func (d *Decoder) take(n, align int) []byte {
	if d.err != nil {
		return nil
	}
	d.align(align)
	if d.err != nil || n > len(d.buf)-d.pos {
		d.fail()
		return nil
	}
	b := d.buf[d.pos : d.pos+n]
	d.pos += n
	return b
}

// Byte reads a byte, signature y.
func (d *Decoder) Byte() byte {
	b := d.take(1, 1)
	if b == nil {
		return 0
	}
	return b[0]
}

// Bool reads a boolean, signature b.
func (d *Decoder) Bool() bool { return d.Uint32() != 0 }

// Int16 reads a signed 16-bit integer, signature n.
func (d *Decoder) Int16() int16 { return int16(d.Uint16()) }

// Uint16 reads an unsigned 16-bit integer, signature q.
func (d *Decoder) Uint16() uint16 {
	b := d.take(2, 2)
	if b == nil {
		return 0
	}
	return d.order().Uint16(b)
}

// Int32 reads a signed 32-bit integer, signature i.
func (d *Decoder) Int32() int32 { return int32(d.Uint32()) }

// Uint32 reads an unsigned 32-bit integer, signature u.
func (d *Decoder) Uint32() uint32 {
	b := d.take(4, 4)
	if b == nil {
		return 0
	}
	return d.order().Uint32(b)
}

// Int64 reads a signed 64-bit integer, signature x.
func (d *Decoder) Int64() int64 { return int64(d.Uint64()) }

// Uint64 reads an unsigned 64-bit integer, signature t.
func (d *Decoder) Uint64() uint64 {
	b := d.take(8, 8)
	if b == nil {
		return 0
	}
	return d.order().Uint64(b)
}

// Float64 reads a double, signature d.
func (d *Decoder) Float64() float64 { return math.Float64frombits(d.Uint64()) }

// String reads a string, signature s, without its terminating zero.
func (d *Decoder) String() []byte {
	n := d.Uint32()
	if n >= uint32(len(d.buf)-d.pos) {
		d.fail()
		return nil
	}
	b := d.take(int(n)+1, 1)
	if b == nil || b[n] != 0 {
		d.fail()
		return nil
	}
	return b[:n]
}

// ObjectPath reads an object path, signature o.
func (d *Decoder) ObjectPath() []byte { return d.String() }

// Signature reads a signature, signature g, without its terminating zero.
func (d *Decoder) Signature() []byte {
	n := int(d.Byte())
	b := d.take(n+1, 1)
	if b == nil || b[n] != 0 {
		d.fail()
		return nil
	}
	return b[:n]
}

// Variant reads a variant's signature, signature v, and leaves the decoder at
// the one value it names.
func (d *Decoder) Variant() []byte { return d.Signature() }

// Struct starts a struct or a dict entry, signature ( or {: its fields are
// read next.
func (d *Decoder) Struct() { d.align(8) }

// Array starts an array whose elements' signature starts with element,
// signature a, and answers the offset its elements end at: read them while
// More answers true.
func (d *Decoder) Array(element byte) int {
	n := d.Uint32()
	d.align(alignment(element))
	if d.err != nil || n > uint32(len(d.buf)-d.pos) {
		d.fail()
		return d.pos
	}
	return d.pos + int(n)
}

// Skip reads past one value of each complete type in signature.
func (d *Decoder) Skip(signature string) { d.skip(signature, 0) }

// skip reads past the values signature names, depth variants deep.
func (d *Decoder) skip(signature string, depth int) {
	for i := 0; i < len(signature) && d.err == nil; {
		i = d.skipOne(signature, i, depth)
	}
}

// skipOne reads past the value of the complete type at signature[i] and
// answers the index after that type.
func (d *Decoder) skipOne(signature string, i, depth int) int {
	end := typeEnd(signature, i)
	if end < 0 {
		d.fail()
		return len(signature)
	}
	switch signature[i] {
	case 'y':
		d.take(1, 1)
	case 'n', 'q':
		d.take(2, 2)
	case 'b', 'i', 'u', 'h':
		d.take(4, 4)
	case 'x', 't', 'd':
		d.take(8, 8)
	case 's', 'o':
		d.String()
	case 'g':
		d.Signature()
	case 'v':
		inner := d.Variant()
		if depth >= maxVariantDepth || !singleType(inner) {
			d.fail()
			break
		}
		d.skip(bytesString(inner), depth+1)
	case 'a':
		d.pos = d.Array(signature[i+1])
	case '(', '{':
		d.Struct()
		for j := i + 1; j < end-1 && d.err == nil; {
			j = d.skipOne(signature, j, depth)
		}
	default:
		d.fail()
	}
	return end
}

// typeEnd answers the index after the complete type at signature[i], or -1
// where there is none.
func typeEnd(signature string, i int) int {
	if i >= len(signature) {
		return -1
	}
	switch c := signature[i]; c {
	case 'a':
		return typeEnd(signature, i+1)
	case '(', '{':
		closing := byte(')')
		if c == '{' {
			closing = '}'
		}
		for i++; i < len(signature) && signature[i] != closing; {
			if i = typeEnd(signature, i); i < 0 {
				return -1
			}
		}
		if i >= len(signature) {
			return -1
		}
		return i + 1
	case ')', '}':
		return -1
	default:
		return i + 1
	}
}

// singleType answers whether signature is exactly one complete type, as a
// variant's must be.
func singleType(signature []byte) bool {
	s := bytesString(signature)
	return len(s) > 0 && typeEnd(s, 0) == len(s)
}

// bytesString answers b as a string without copying it, for reading alone
// while b stays unchanged.
func bytesString(b []byte) string { return unsafe.String(unsafe.SliceData(b), len(b)) }
