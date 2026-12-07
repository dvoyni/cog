package dbus

import (
	"bytes"
	"testing"
)

func TestEveryTypeReadsBackAsWritten(t *testing.T) {
	var e Encoder
	e.Byte(7)
	e.Bool(true)
	e.Int16(-2)
	e.Uint16(3)
	e.Int32(-4)
	e.Uint32(5)
	e.Int64(-6)
	e.Uint64(7)
	e.Float64(0.5)
	e.String("text")
	e.ObjectPath("/a/b")
	e.Signature("a{sv}")
	a := e.BeginArray('{')
	for _, key := range []string{"one", "two"} {
		e.Struct()
		e.String(key)
		e.Variant("u")
		e.Uint32(uint32(len(key)))
	}
	e.EndArray(a)
	e.Struct()
	e.Byte(1)
	e.Uint64(2)

	d := Decoder{buf: e.buf}
	if got := d.Byte(); got != 7 {
		t.Errorf("Byte = %d, want 7", got)
	}
	if got := d.Bool(); !got {
		t.Error("Bool = false, want true")
	}
	if got := d.Int16(); got != -2 {
		t.Errorf("Int16 = %d, want -2", got)
	}
	if got := d.Uint16(); got != 3 {
		t.Errorf("Uint16 = %d, want 3", got)
	}
	if got := d.Int32(); got != -4 {
		t.Errorf("Int32 = %d, want -4", got)
	}
	if got := d.Uint32(); got != 5 {
		t.Errorf("Uint32 = %d, want 5", got)
	}
	if got := d.Int64(); got != -6 {
		t.Errorf("Int64 = %d, want -6", got)
	}
	if got := d.Uint64(); got != 7 {
		t.Errorf("Uint64 = %d, want 7", got)
	}
	if got := d.Float64(); got != 0.5 {
		t.Errorf("Float64 = %v, want 0.5", got)
	}
	if got := string(d.String()); got != "text" {
		t.Errorf("String = %q, want text", got)
	}
	if got := string(d.ObjectPath()); got != "/a/b" {
		t.Errorf("ObjectPath = %q, want /a/b", got)
	}
	if got := string(d.Signature()); got != "a{sv}" {
		t.Errorf("Signature = %q, want a{sv}", got)
	}
	var keys []string
	for end := d.Array('{'); d.More(end); {
		d.Struct()
		key := string(d.String())
		if sig := string(d.Variant()); sig != "u" {
			t.Fatalf("variant signature = %q, want u", sig)
		}
		if got := d.Uint32(); got != uint32(len(key)) {
			t.Errorf("%s's value = %d, want %d", key, got, len(key))
		}
		keys = append(keys, key)
	}
	if len(keys) != 2 || keys[0] != "one" || keys[1] != "two" {
		t.Errorf("keys = %q, want [one two]", keys)
	}
	d.Struct()
	if got := d.Byte(); got != 1 {
		t.Errorf("struct's Byte = %d, want 1", got)
	}
	if got := d.Uint64(); got != 2 {
		t.Errorf("struct's Uint64 = %d, want 2", got)
	}
	if err := d.Err(); err != nil {
		t.Errorf("Err = %v", err)
	}
	if d.pos != len(e.buf) {
		t.Errorf("read %d bytes of %d", d.pos, len(e.buf))
	}
}

func TestAnEmptyArrayIsPaddedToItsElementsAlignment(t *testing.T) {
	var e Encoder
	e.EndArray(e.BeginArray('('))
	if want := []byte{0, 0, 0, 0, 0, 0, 0, 0}; !bytes.Equal(e.buf, want) {
		t.Errorf("empty array of structs = %v, want %v", e.buf, want)
	}
}

func TestBigEndianValuesAreRead(t *testing.T) {
	buf := []byte{0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 3, 'a', 'b', 'c', 0}
	d := Decoder{buf: buf, pos: 4, bigEndian: true}
	if got := d.Uint32(); got != 2 {
		t.Errorf("Uint32 = %d, want 2", got)
	}
	if got := string(d.String()); got != "abc" || d.Err() != nil {
		t.Errorf("String = %q, %v, want abc", got, d.Err())
	}
}

func TestSkipPassesEveryType(t *testing.T) {
	var e Encoder
	e.Byte(1)
	e.Int16(2)
	e.Bool(true)
	e.Uint64(4)
	e.String("s")
	e.Signature("g")
	commitText(&e, "skipped")
	a := e.BeginArray('{')
	e.Struct()
	e.String("key")
	e.Variant("v")
	e.Variant("as")
	e.EndArray(e.BeginArray('s'))
	e.EndArray(a)
	e.Uint32(0xfeed)

	d := Decoder{buf: e.buf}
	d.Skip("ynbtsgva{sv}")
	if got := d.Uint32(); got != 0xfeed || d.Err() != nil {
		t.Errorf("after Skip, Uint32 = %#x, %v, want 0xfeed", got, d.Err())
	}
}

func TestEveryTruncationFailsAndNoneCrashes(t *testing.T) {
	var e Encoder
	commitText(&e, "text")
	for n := range len(e.buf) {
		d := Decoder{buf: e.buf[:n]}
		d.Skip("v")
		if d.Err() == nil {
			t.Errorf("skipping %d of %d bytes: no error", n, len(e.buf))
		}
	}
}

func TestMalformedSignaturesAreRefused(t *testing.T) {
	for _, sig := range []string{"(", "a", "(i", "{s", ")", "ii", "z", ""} {
		var e Encoder
		e.Variant(sig)
		e.Uint64(0)
		d := Decoder{buf: e.buf}
		d.Skip("v")
		if d.Err() == nil {
			t.Errorf("a variant of %q: no error", sig)
		}
	}
}

func TestVariantsNestedTooDeepAreRefused(t *testing.T) {
	var e Encoder
	for range maxVariantDepth + 1 {
		e.Variant("v")
	}
	e.Variant("y")
	e.Byte(0)
	d := Decoder{buf: e.buf}
	d.Skip("v")
	if d.Err() == nil {
		t.Error("variants nested past the limit: no error")
	}
}
