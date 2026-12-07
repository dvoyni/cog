package dbus

import (
	"bytes"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"io"
	"maps"
	"os"
	"strconv"
	"strings"
	"testing"
)

// connected answers a connection over memory that has authenticated and
// been told its name, ":1.42", and the transport under it, emptied.
func connected(t *testing.T) (*Conn, *memoryTransport) {
	t.Helper()
	transport := &memoryTransport{}
	c, err := newConn(transport)
	if err != nil {
		t.Fatal(err)
	}
	transport.incoming = append([]byte("OK 0123456789abcdef\r\n"), reply(1, "s", func(e *Encoder) { e.String(":1.42") })...)
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if got := c.UniqueName(); got != ":1.42" {
		t.Fatalf("UniqueName = %q, want :1.42", got)
	}
	transport.written = transport.written[:0]
	return c, transport
}

// reply answers the reply to the call of serial, its body of sig written by
// body.
func reply(serial uint32, sig string, body func(e *Encoder)) []byte {
	return encodeMessage(TypeMethodReturn, 1000+serial, headerFields{destination: ":1.42", sender: busName, signature: sig, replySerial: serial}, body)
}

// signal answers a signal from the input context, CommitText of text unless
// member names another.
func signal(member, text string) []byte {
	return encodeMessage(TypeSignal, 77, headerFields{
		path: inputContextPath, iface: ibusInputContext, member: member,
		destination: ":1.42", sender: ":1.7", signature: "v",
	}, func(e *Encoder) { commitText(e, text) })
}

// sentMessages parses the messages the connection wrote.
func sentMessages(t *testing.T, buf []byte) []Message {
	t.Helper()
	var messages []Message
	for len(buf) > 0 {
		size, err := messageSize(buf)
		if err != nil || size == 0 || size > len(buf) {
			t.Fatalf("written bytes end in part of a message: size %d of %d, %v", size, len(buf), err)
		}
		var m Message
		if err := m.parse(buf[:size]); err != nil {
			t.Fatal(err)
		}
		messages = append(messages, m)
		buf = buf[size:]
	}
	return messages
}

// pollDrained polls c until it has read all transport holds and written
// all it has to send, as a socket taking a few bytes at a time asks.
func pollDrained(t *testing.T, c *Conn, transport *memoryTransport) {
	t.Helper()
	for {
		if err := c.Poll(); err != nil {
			t.Fatal(err)
		}
		if len(transport.incoming) == 0 && len(c.out) == 0 {
			return
		}
	}
}

// processKeyEvent prepares IBus's call, its handler counting the answers by
// tag and whether the key was consumed.
func processKeyEvent(answers map[uint64]bool) *Method {
	return NewMethod(":1.7", inputContextPath, ibusInputContext, "ProcessKeyEvent", "uuu", func(tag uint64, m *Message) {
		body := m.Body()
		answers[tag] = m.Type() == TypeMethodReturn && body.Bool()
	})
}

func TestAConnectionAuthenticatesAndSaysHelloWithoutWaiting(t *testing.T) {
	transport := &memoryTransport{}
	c, err := newConn(transport)
	if err != nil {
		t.Fatal(err)
	}
	auth := "\x00AUTH EXTERNAL " + hex.EncodeToString([]byte(strconv.Itoa(os.Getuid()))) + "\r\nBEGIN\r\n"
	if !bytes.HasPrefix(transport.written, []byte(auth)) {
		t.Fatalf("written = %q, want it to start with %q", transport.written, auth)
	}
	hello := sentMessages(t, transport.written[len(auth):])
	if len(hello) != 1 || string(hello[0].Member()) != "Hello" || string(hello[0].Destination()) != busName || hello[0].Serial() != 1 {
		t.Fatalf("after the authentication, %d messages, want Hello to the bus, serial 1", len(hello))
	}
	if c.UniqueName() != "" {
		t.Error("UniqueName before Hello's reply is not empty")
	}
	transport.incoming = []byte("OK 0123456789abcdef\r\n")
	if err := c.Poll(); err != nil || c.UniqueName() != "" {
		t.Fatalf("Poll after OK = %v, UniqueName %q, want no error and no name", err, c.UniqueName())
	}
	transport.incoming = reply(1, "s", func(e *Encoder) { e.String(":1.42") })
	if err := c.Poll(); err != nil || c.UniqueName() != ":1.42" {
		t.Fatalf("Poll after Hello's reply = %v, UniqueName %q, want :1.42", err, c.UniqueName())
	}
}

func TestARefusedAuthenticationStopsTheConnection(t *testing.T) {
	transport := &memoryTransport{}
	c, err := newConn(transport)
	if err != nil {
		t.Fatal(err)
	}
	transport.incoming = []byte("REJECTED EXTERNAL\r\n")
	err = c.Poll()
	if err == nil || !strings.Contains(err.Error(), "REJECTED") {
		t.Fatalf("Poll = %v, want the refusal", err)
	}
	if again := c.Poll(); again != err {
		t.Errorf("Poll again = %v, want %v", again, err)
	}
	if !transport.closed {
		t.Error("the socket is left open")
	}
}

func TestAPeerThatClosesStopsTheConnection(t *testing.T) {
	c, transport := connected(t)
	transport.closed = true
	if err := c.Poll(); !errors.Is(err, io.EOF) {
		t.Fatalf("Poll = %v, want EOF", err)
	}
	c.Begin(processKeyEvent(map[uint64]bool{}))
	if _, err := c.Send(0); !errors.Is(err, io.EOF) {
		t.Errorf("Send = %v, want EOF", err)
	}
}

func TestRepliesReachTheirCallsHandlerInAnyOrder(t *testing.T) {
	c, transport := connected(t)
	answers := map[uint64]bool{}
	method := processKeyEvent(answers)
	var serials []uint32
	for tag := range uint64(3) {
		keyEvent(c.Begin(method), 0x61, 30, 0)
		serial, err := c.Send(tag)
		if err != nil {
			t.Fatal(err)
		}
		serials = append(serials, serial)
	}
	sent := sentMessages(t, transport.written)
	if len(sent) != 3 || string(sent[0].Member()) != "ProcessKeyEvent" || string(sent[0].Signature()) != "uuu" {
		t.Fatalf("sent %d messages, want 3 ProcessKeyEvent of uuu", len(sent))
	}
	body := sent[1].Body()
	if keyval, keycode, state := body.Uint32(), body.Uint32(), body.Uint32(); keyval != 0x61 || keycode != 30 || state != 0 {
		t.Errorf("body = %#x, %d, %d, want 0x61, 30, 0", keyval, keycode, state)
	}

	transport.incoming = append(transport.incoming, reply(serials[2], "b", func(e *Encoder) { e.Bool(true) })...)
	transport.incoming = append(transport.incoming, encodeMessage(TypeError, 1, headerFields{
		errorName: "org.freedesktop.DBus.Error.Failed", destination: ":1.42", replySerial: serials[0],
	}, nil)...)
	transport.incoming = append(transport.incoming, reply(serials[1], "b", func(e *Encoder) { e.Bool(false) })...)
	transport.incoming = append(transport.incoming, reply(serials[1], "b", func(e *Encoder) { e.Bool(true) })...)
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if want := map[uint64]bool{0: false, 1: false, 2: true}; !maps.Equal(answers, want) {
		t.Errorf("answers = %v, want %v: the error unconsumed, and the second reply to one call ignored", answers, want)
	}
}

func TestPendingCallsPastTheRingsSizeAreAnswered(t *testing.T) {
	c, transport := connected(t)
	answered := map[uint64]int{}
	method := NewMethod(":1.7", inputContextPath, ibusInputContext, "FocusIn", "", func(tag uint64, _ *Message) {
		answered[tag]++
	})
	const calls = 5*initialPendingSize + 3
	serials := make([]uint32, calls)
	for i := range serials {
		c.Begin(method)
		serial, err := c.Send(uint64(i))
		if err != nil {
			t.Fatal(err)
		}
		serials[i] = serial
	}
	for i := len(serials) - 1; i >= 0; i-- {
		transport.incoming = append(transport.incoming, reply(serials[i], "", nil)...)
	}
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	for i := range serials {
		if answered[uint64(i)] != 1 {
			t.Fatalf("call %d answered %d times, want once", i, answered[uint64(i)])
		}
	}
}

func TestACallNeverAnsweredKeepsOneSlotAndACancelledOneIsToldNothing(t *testing.T) {
	c, transport := connected(t)
	answered := map[uint64]int{}
	method := NewMethod(":1.7", inputContextPath, ibusInputContext, "FocusIn", "", func(tag uint64, _ *Message) {
		answered[tag]++
	})
	c.Begin(method)
	stuck, err := c.Send(0)
	if err != nil {
		t.Fatal(err)
	}
	for i := range uint64(10 * initialPendingSize) {
		c.Begin(method)
		serial, err := c.Send(i + 1)
		if err != nil {
			t.Fatal(err)
		}
		transport.incoming = reply(serial, "", nil)
		if err := c.Poll(); err != nil {
			t.Fatal(err)
		}
	}
	if len(c.pending) != initialPendingSize {
		t.Errorf("the ring grew to %d slots, want %d", len(c.pending), initialPendingSize)
	}
	c.Cancel(stuck)
	transport.incoming = reply(stuck, "", nil)
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if answered[0] != 0 || len(answered) != 10*initialPendingSize {
		t.Errorf("%d calls answered, the cancelled one %d times, want %d and none", len(answered), answered[0], 10*initialPendingSize)
	}
}

func TestSignalsReachTheSubscriptionsTheyMatch(t *testing.T) {
	c, transport := connected(t)
	var commits []string
	var forwards int
	commit, err := c.Subscribe(Match{Sender: ":1.7", Path: inputContextPath, Interface: ibusInputContext, Member: "CommitText"}, 5,
		func(tag uint64, m *Message) {
			if tag != 5 {
				t.Errorf("tag = %d, want 5", tag)
			}
			commits = append(commits, string(ibusText(m)))
		})
	if err != nil {
		t.Fatal(err)
	}
	if _, err := c.Subscribe(Match{Member: "ForwardKeyEvent"}, 6, func(uint64, *Message) { forwards++ }); err != nil {
		t.Fatal(err)
	}
	sent := sentMessages(t, transport.written)
	if len(sent) != 2 || string(sent[0].Member()) != "AddMatch" {
		t.Fatalf("sent %d messages, want 2 AddMatch", len(sent))
	}
	body := sent[0].Body()
	want := "type='signal',sender=':1.7',path='" + inputContextPath + "',interface='" + ibusInputContext + "',member='CommitText'"
	if got := string(body.String()); got != want {
		t.Errorf("rule = %q, want %q", got, want)
	}

	transport.incoming = append(signal("CommitText", "日本"), signal("ForwardKeyEvent", "")...)
	transport.incoming = append(transport.incoming, signal("UpdatePreeditText", "")...)
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if len(commits) != 1 || commits[0] != "日本" || forwards != 1 {
		t.Fatalf("commits %q and forwards %d, want [日本] and 1", commits, forwards)
	}

	transport.written = transport.written[:0]
	if err := c.Unsubscribe(commit); err != nil {
		t.Fatal(err)
	}
	if sent := sentMessages(t, transport.written); len(sent) != 1 || string(sent[0].Member()) != "RemoveMatch" {
		t.Fatalf("Unsubscribe sent %d messages, want RemoveMatch", len(sent))
	}
	transport.incoming = signal("CommitText", "x")
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if len(commits) != 1 {
		t.Errorf("after Unsubscribe, commits = %q", commits)
	}
}

// nameOwnerChanged answers NameOwnerChanged about name, from sender.
func nameOwnerChanged(sender, name, oldOwner, newOwner string) []byte {
	return encodeMessage(TypeSignal, 78, headerFields{
		path: busPath, iface: busInterface, member: "NameOwnerChanged",
		destination: ":1.42", sender: sender, signature: "sss",
	}, func(e *Encoder) {
		e.String(name)
		e.String(oldOwner)
		e.String(newOwner)
	})
}

func TestASubscriptionMatchesItsFirstArgumentAndTheSenderASignalCarries(t *testing.T) {
	c, transport := connected(t)
	owners, from7, from8 := 0, 0, 0
	if _, err := c.Subscribe(Match{Sender: busName, Interface: busInterface, Member: "NameOwnerChanged", Arg0: ibusPortalService}, 0,
		func(uint64, *Message) { owners++ }); err != nil {
		t.Fatal(err)
	}
	if _, err := c.Subscribe(Match{Sender: ":1.7", Path: inputContextPath}, 0, func(uint64, *Message) { from7++ }); err != nil {
		t.Fatal(err)
	}
	if _, err := c.Subscribe(Match{Sender: ":1.8", Path: inputContextPath}, 0, func(uint64, *Message) { from8++ }); err != nil {
		t.Fatal(err)
	}
	body := sentMessages(t, transport.written)[0].Body()
	want := "type='signal',sender='" + busName + "',interface='" + busInterface + "',member='NameOwnerChanged',arg0='" + ibusPortalService + "'"
	if got := string(body.String()); got != want {
		t.Errorf("rule = %q, want %q", got, want)
	}

	transport.incoming = nameOwnerChanged(busName, ibusPortalService, ":1.7", "")
	transport.incoming = append(transport.incoming, nameOwnerChanged(busName, "org.cogtest.Other", ":1.9", "")...)
	transport.incoming = append(transport.incoming, nameOwnerChanged(":1.9", ibusPortalService, ":1.7", "")...)
	transport.incoming = append(transport.incoming, signal("CommitText", "日本")...)
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if owners != 1 || from7 != 1 || from8 != 0 {
		t.Errorf("told %d NameOwnerChanged, %d signals from :1.7 and %d from :1.8, want 1, 1 and 0", owners, from7, from8)
	}
}

func TestMessagesSplitAcrossReadsAndLargerThanTheBufferAreRead(t *testing.T) {
	c, transport := connected(t)
	var commits []string
	if _, err := c.Subscribe(Match{Member: "CommitText"}, 0, func(_ uint64, m *Message) {
		commits = append(commits, string(ibusText(m)))
	}); err != nil {
		t.Fatal(err)
	}
	long := strings.Repeat("長", 3*initialInSize)
	transport.readLimit = 7
	transport.incoming = append(signal("CommitText", "a"), signal("CommitText", long)...)
	transport.incoming = append(transport.incoming, signal("CommitText", "b")...)
	pollDrained(t, c, transport)
	if len(commits) != 3 || commits[0] != "a" || commits[1] != long || commits[2] != "b" {
		t.Fatalf("got %d commits, want a, the long one and b", len(commits))
	}
}

func TestWhatTheSocketCannotTakeAtOnceIsSentByPoll(t *testing.T) {
	c, transport := connected(t)
	transport.writeLimit = 5
	method := processKeyEvent(map[uint64]bool{})
	for range 3 {
		keyEvent(c.Begin(method), 1, 2, 3)
		if _, err := c.Send(0); err != nil {
			t.Fatal(err)
		}
	}
	pollDrained(t, c, transport)
	if sent := sentMessages(t, transport.written); len(sent) != 3 {
		t.Fatalf("sent %d messages, want 3", len(sent))
	}
}

func TestACallBegunIsNotWrittenUntilSent(t *testing.T) {
	c, transport := connected(t)
	transport.writeLimit = 5
	method := processKeyEvent(map[uint64]bool{})
	c.Begin(method).Uint32(1)
	c.Begin(method).Uint32(2)
	pollDrained(t, c, transport)
	if len(transport.written) != 0 {
		t.Fatalf("wrote %d bytes of calls never sent", len(transport.written))
	}
	keyEvent(c.Begin(method), 3, 4, 5)
	if _, err := c.Send(0); err != nil {
		t.Fatal(err)
	}
	pollDrained(t, c, transport)
	sent := sentMessages(t, transport.written)
	if len(sent) != 1 {
		t.Fatalf("sent %d messages, want 1", len(sent))
	}
	if body := sent[0].Body(); body.Uint32() != 3 {
		t.Error("the call sent is not the last begun")
	}
}

func TestPollFromAHandlerIsRefused(t *testing.T) {
	c, transport := connected(t)
	var inner error
	if _, err := c.Subscribe(Match{}, 0, func(uint64, *Message) { inner = c.Poll() }); err != nil {
		t.Fatal(err)
	}
	transport.incoming = signal("CommitText", "x")
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if inner == nil {
		t.Error("Poll from a handler: no error")
	}
}

func TestACallItsReplyAndASignalAllocateNothing(t *testing.T) {
	c, transport := connected(t)
	var consumed, committed int
	method := NewMethod(":1.7", inputContextPath, ibusInputContext, "ProcessKeyEvent", "uuu", func(_ uint64, m *Message) {
		if body := m.Body(); body.Bool() {
			consumed++
		}
	})
	if _, err := c.Subscribe(Match{Path: inputContextPath, Interface: ibusInputContext, Member: "CommitText"}, 0, func(_ uint64, m *Message) {
		if string(ibusText(m)) == "日本" {
			committed++
		}
	}); err != nil {
		t.Fatal(err)
	}
	commit := signal("CommitText", "日本")
	answer := reply(0xffffffff, "b", func(e *Encoder) { e.Bool(true) })
	replySerialAt := bytes.Index(answer, []byte{0xff, 0xff, 0xff, 0xff})
	round := func() {
		keyEvent(c.Begin(method), 0x61, 30, 0)
		serial, err := c.Send(1)
		if err != nil {
			t.Fatal(err)
		}
		binary.LittleEndian.PutUint32(answer[replySerialAt:], serial)
		transport.incoming = append(transport.incoming, answer...)
		transport.incoming = append(transport.incoming, commit...)
		if err := c.Poll(); err != nil {
			t.Fatal(err)
		}
		transport.written = transport.written[:0]
	}
	round()
	consumed, committed = 0, 0
	if allocs := testing.AllocsPerRun(100, round); allocs != 0 {
		t.Errorf("a call, its reply and a signal allocate %v times, want 0", allocs)
	}
	if consumed != 101 || committed != 101 {
		t.Errorf("%d replies and %d commits told, want 101 each", consumed, committed)
	}
}
