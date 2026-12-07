package dbus

import (
	"encoding/binary"
	"testing"
)

func TestHeaderFieldsAreReadInPlace(t *testing.T) {
	buf := encodeMessage(TypeError, 9, headerFields{
		path:        "/p",
		iface:       "i.f",
		member:      "M",
		errorName:   "e.Failed",
		destination: ":1.2",
		sender:      ":1.3",
		signature:   "su",
		replySerial: 4,
	}, func(e *Encoder) {
		e.String("why")
		e.Uint32(5)
	})
	size, err := messageSize(buf)
	if err != nil || size != len(buf) {
		t.Fatalf("messageSize = %d, %v, want %d", size, err, len(buf))
	}
	var m Message
	if err := m.parse(buf); err != nil {
		t.Fatal(err)
	}
	for _, field := range []struct {
		name      string
		got, want string
	}{
		{"Path", string(m.Path()), "/p"},
		{"Interface", string(m.Interface()), "i.f"},
		{"Member", string(m.Member()), "M"},
		{"ErrorName", string(m.ErrorName()), "e.Failed"},
		{"Destination", string(m.Destination()), ":1.2"},
		{"Sender", string(m.Sender()), ":1.3"},
		{"Signature", string(m.Signature()), "su"},
	} {
		if field.got != field.want {
			t.Errorf("%s = %q, want %q", field.name, field.got, field.want)
		}
	}
	if m.Type() != TypeError || m.Serial() != 9 || m.ReplySerial() != 4 {
		t.Errorf("type, serial, reply serial = %d, %d, %d, want 3, 9, 4", m.Type(), m.Serial(), m.ReplySerial())
	}
	body := m.Body()
	if got := string(body.String()); got != "why" {
		t.Errorf("body's string = %q, want why", got)
	}
	if got := body.Uint32(); got != 5 || body.Err() != nil {
		t.Errorf("body's uint32 = %d, %v, want 5", got, body.Err())
	}
}

func TestAMessageIsWholeOnlyOnceEveryByteHasCome(t *testing.T) {
	buf := encodeMessage(TypeSignal, 1, headerFields{path: "/p", iface: "i.f", member: "M", signature: "v"}, func(e *Encoder) {
		commitText(e, "text")
	})
	for n := range len(buf) {
		size, err := messageSize(buf[:n])
		if err != nil || size > 0 && size <= n {
			t.Fatalf("messageSize of %d of %d bytes = %d, %v", n, len(buf), size, err)
		}
	}
}

func TestMalformedHeadersAreRefused(t *testing.T) {
	good := func() []byte {
		return encodeMessage(TypeSignal, 1, headerFields{path: "/p", iface: "i.f", member: "M"}, nil)
	}
	for _, c := range []struct {
		name  string
		spoil func(buf []byte) []byte
	}{
		{"an unknown byte order", func(buf []byte) []byte { buf[0] = 'x'; return buf }},
		{"version 2", func(buf []byte) []byte { buf[3] = 2; return buf }},
		{"serial 0", func(buf []byte) []byte { binary.LittleEndian.PutUint32(buf[8:], 0); return buf }},
		{"a path field typed s", func(buf []byte) []byte { buf[18] = 's'; return buf }},
		{"a field past the fields' end", func(buf []byte) []byte {
			binary.LittleEndian.PutUint32(buf[12:], binary.LittleEndian.Uint32(buf[12:])-1)
			return buf
		}},
	} {
		buf := c.spoil(good())
		size, err := messageSize(buf)
		if err == nil && size == len(buf) {
			var m Message
			err = m.parse(buf)
		}
		if err == nil {
			t.Errorf("%s: no error", c.name)
		}
	}
	huge := good()
	binary.LittleEndian.PutUint32(huge[4:], maxMessageSize)
	if _, err := messageSize(huge); err == nil {
		t.Error("a body past the specification's limit: no error")
	}
}

func TestACallWithNoHandlerAsksForNoReply(t *testing.T) {
	if flags := NewMethod("d.e", "/p", "i.f", "M", "", nil).header[2]; flags != flagNoReplyExpected {
		t.Errorf("flags = %#x, want no reply expected", flags)
	}
	handler := func(uint64, *Message) {}
	if flags := NewMethod("d.e", "/p", "i.f", "M", "", handler).header[2]; flags != 0 {
		t.Errorf("flags with a handler = %#x, want 0", flags)
	}
}
