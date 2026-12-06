package x11

import (
	"bytes"
	"encoding/binary"
	"errors"
	"io"
	"slices"
	"testing"
)

func TestARequestIsPaddedItsLengthWrittenAndWrittenAtThePoll(t *testing.T) {
	c, transport := started()
	e := c.Begin(opcodeInternAtom, 1)
	e.Uint16(3)
	e.Pad(2)
	e.String("FOO")
	seq, err := c.Send()
	if err != nil || seq != 1 {
		t.Fatalf("Send = %d, %v, want 1", seq, err)
	}
	if len(transport.written) != 0 {
		t.Fatalf("Send wrote %d bytes before the poll", len(transport.written))
	}
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	want := []byte{opcodeInternAtom, 1, 3, 0, 3, 0, 0, 0, 'F', 'O', 'O', 0}
	if !bytes.Equal(transport.written, want) {
		t.Errorf("written = %v, want %v", transport.written, want)
	}
}

func TestARequestLongerThanTheServerTakesIsDropped(t *testing.T) {
	c, transport := started()
	c.Begin(127, 0).Pad(4 * 0x4000)
	if _, err := c.Send(); !errors.Is(err, ErrRequestTooLong) {
		t.Fatalf("Send = %v, want ErrRequestTooLong", err)
	}
	c.Begin(127, 0)
	if seq, err := c.Send(); err != nil || seq != 1 {
		t.Fatalf("Send after = %d, %v, want 1", seq, err)
	}
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if len(transport.written) != 4 {
		t.Errorf("written %d bytes, want the 4 of the request taken", len(transport.written))
	}
	if _, err := c.Send(); err == nil {
		t.Error("Send without Begin answers no error")
	}
}

func TestRepliesReachTheirRequestsHandlerByTheirSequenceAtALaterPoll(t *testing.T) {
	c, transport := started()
	var told []string
	var events []byte
	c.SetEventHandler(func(p []byte) { events = append(events, p[0], p[1]) })
	handler := func(tag uint64, p []byte) {
		if p[0] == KindError {
			told = append(told, "error of "+string(rune('a'+tag)))
			return
		}
		told = append(told, "reply of "+string(rune('a'+tag))+" "+string(p[32:]))
	}
	c.Begin(opcodeGetInputFocus, 0)
	c.Call(handler, 0) // 1
	c.Begin(127, 0)
	c.Send() // 2
	c.Begin(opcodeGetInputFocus, 0)
	c.Call(handler, 1) // 3
	c.Begin(opcodeGetInputFocus, 0)
	c.Call(handler, 2) // 4
	if err := c.Poll(); err != nil || len(told) != 0 {
		t.Fatalf("Poll before any reply = %v, told %q", err, told)
	}

	transport.incoming = append(transport.incoming, eventPacket(12, 0)...)
	transport.incoming = append(transport.incoming, replyPacket(1, 0, []byte("one."))...)
	transport.incoming = append(transport.incoming, errorPacket(2, 3)...)
	transport.incoming = append(transport.incoming, eventPacket(28|sendEventBit, 2)...)
	transport.incoming = append(transport.incoming, errorPacket(3, 9)...)
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if want := []string{"reply of a one.", "error of b"}; !slices.Equal(told, want) {
		t.Errorf("told %q, want %q", told, want)
	}
	if want := []byte{12, 0, KindError, 3, 28 | sendEventBit, 0}; !bytes.Equal(events, want) {
		t.Errorf("events told %v, want the Expose, the error of the request with no reply, and the sent PropertyNotify %v", events, want)
	}

	transport.incoming = append(transport.incoming, replyPacket(4, 0, []byte("four"))...)
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if want := "reply of c four"; len(told) != 3 || told[2] != want {
		t.Errorf("told %q, want %q last", told, want)
	}
}

func TestAPacketSplitAcrossReadsIsToldWhole(t *testing.T) {
	c, transport := started()
	var got []byte
	c.Begin(opcodeGetInputFocus, 0)
	c.Call(func(_ uint64, p []byte) { got = append(got, p...) }, 0)
	want := replyPacket(1, 7, bytes.Repeat([]byte("abcd"), 10))
	transport.incoming = append(eventPacket(12, 0), want...)
	transport.readLimit = 5
	for range 30 {
		if err := c.Poll(); err != nil {
			t.Fatal(err)
		}
	}
	if !bytes.Equal(got, want) {
		t.Errorf("reply told %d bytes, want the whole %d", len(got), len(want))
	}
}

func TestAReplyLargerThanTheBufferGrowsIt(t *testing.T) {
	c, transport := started()
	var got int
	c.Begin(opcodeGetInputFocus, 0)
	c.Call(func(_ uint64, p []byte) { got = len(p) }, 0)
	big := replyPacket(1, 0, make([]byte, 3*initialInSize))
	transport.incoming = big
	for range 10 {
		if err := c.Poll(); err != nil {
			t.Fatal(err)
		}
	}
	if got != len(big) {
		t.Errorf("reply told %d bytes, want %d", got, len(big))
	}
}

func TestSequenceNumbersWidenPastSixteenBits(t *testing.T) {
	c, transport := started()
	const requests = 3 * 0x10000
	for range requests {
		c.Begin(127, 0)
		if _, err := c.Send(); err != nil {
			t.Fatal(err)
		}
	}
	syncs := 0
	for _, r := range requestsWritten(t, c, transport) {
		if r[0] == opcodeGetInputFocus {
			syncs++
		}
	}
	if syncs < 3 {
		t.Fatalf("%d GetInputFocus sent among %d requests with no reply, want one at least each 65,536", syncs, requests)
	}
	var told []uint64
	c.Begin(opcodeGetInputFocus, 0)
	seq, _ := c.Call(func(tag uint64, _ []byte) { told = append(told, tag) }, 42)
	if seq != requests+uint64(syncs)+1 {
		t.Fatalf("the call's sequence number = %d, want %d", seq, requests+syncs+1)
	}

	// The server answers each sync, and then the call, whose low 16 bits
	// are the same as many requests' before it.
	for i := range syncs {
		transport.incoming = append(transport.incoming, replyPacket(uint16(uint64(i+1)*maxUnreplied+uint64(i)), 0, nil)...)
	}
	transport.incoming = append(transport.incoming, eventPacket(kindKeymapNotify, 0xffff)...)
	transport.incoming = append(transport.incoming, replyPacket(uint16(seq), 0, nil)...)
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if len(told) != 1 || told[0] != 42 {
		t.Errorf("told %v, want the call's reply, tag 42", told)
	}
	if c.seen != seq {
		t.Errorf("the last sequence number read = %d, want %d", c.seen, seq)
	}
}

// requestsWritten polls c and answers the requests it wrote.
func requestsWritten(t *testing.T, c *Conn, transport *memoryTransport) [][]byte {
	t.Helper()
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	return requests(transport.written)
}

func TestARequestPendingPastWhatTheServerAnsweredIsDropped(t *testing.T) {
	c, transport := started()
	told := 0
	handler := func(uint64, []byte) { told++ }
	for range 3 {
		c.Begin(opcodeGetInputFocus, 0)
		c.Call(handler, 0)
	}
	transport.incoming = replyPacket(2, 0, nil)
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if told != 1 || c.pendingCount != 1 {
		t.Errorf("told %d with %d pending, want the second's reply and the third pending", told, c.pendingCount)
	}
}

func TestThePendingRingGrowsInOrder(t *testing.T) {
	c, transport := started()
	var told []uint64
	handler := func(tag uint64, _ []byte) { told = append(told, tag) }
	const calls = 3*initialPendingSize + 5
	for i := range uint64(calls) {
		c.Begin(opcodeGetInputFocus, 0)
		c.Call(handler, i)
		if i == 10 {
			transport.incoming = append(transport.incoming, replyPacket(1, 0, nil)...)
			c.Poll() // the ring's head moves before it grows
		}
	}
	for seq := 2; seq <= calls; seq++ {
		transport.incoming = append(transport.incoming, replyPacket(uint16(seq), 0, nil)...)
	}
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if len(told) != calls {
		t.Fatalf("told %d replies, want %d", len(told), calls)
	}
	for i, tag := range told {
		if tag != uint64(i) {
			t.Fatalf("reply %d told to tag %d", i, tag)
		}
	}
}

func TestSyncWaitsForEveryReplyPending(t *testing.T) {
	c, transport := started()
	told := 0
	handler := func(uint64, []byte) { told++ }
	for range 2 {
		c.Begin(opcodeGetInputFocus, 0)
		c.Call(handler, 0)
	}
	transport.incoming = append(replyPacket(1, 0, nil), replyPacket(2, 0, nil)...)
	transport.readLimit = 40
	if err := c.Sync(); err != nil {
		t.Fatal(err)
	}
	if told != 2 || len(requests(transport.written)) != 2 || transport.waiting {
		t.Errorf("told %d, wrote %d requests, socket left waiting %t; want 2, 2 and not waiting", told, len(requests(transport.written)), transport.waiting)
	}
}

func TestPollAndSyncRefuseToRunFromAHandler(t *testing.T) {
	c, transport := started()
	var pollErr, syncErr error
	c.Begin(opcodeGetInputFocus, 0)
	c.Call(func(uint64, []byte) { pollErr, syncErr = c.Poll(), c.Sync() }, 0)
	transport.incoming = replyPacket(1, 0, nil)
	if err := c.Poll(); err != nil {
		t.Fatal(err)
	}
	if !errors.Is(pollErr, errPollInHandler) || !errors.Is(syncErr, errPollInHandler) {
		t.Errorf("Poll and Sync from a handler = %v, %v; want errPollInHandler", pollErr, syncErr)
	}
}

func TestAServerThatClosesStopsTheConnection(t *testing.T) {
	c, transport := started()
	transport.closed = true
	if err := c.Poll(); !errors.Is(err, io.EOF) {
		t.Fatalf("Poll = %v, want EOF", err)
	}
	c.Begin(127, 0)
	if _, err := c.Send(); !errors.Is(err, io.EOF) {
		t.Errorf("Send = %v, want EOF", err)
	}
	if err := c.Close(); err != nil {
		t.Errorf("Close after = %v", err)
	}
}

func TestResourceIDsAreUnderTheMaskAndGivenBack(t *testing.T) {
	c, _ := started()
	c.setup.ResourceIDBase, c.setup.ResourceIDMask = 0x0400000, 0x0000300
	var ids []uint32
	for {
		id, err := c.NewID()
		if errors.Is(err, ErrIDsExhausted) {
			break
		}
		ids = append(ids, id)
	}
	if want := []uint32{0x0400100, 0x0400200, 0x0400300}; !slices.Equal(ids, want) {
		t.Fatalf("IDs = %#x, want %#x", ids, want)
	}
	c.FreeID(0x0400200)
	if id, err := c.NewID(); err != nil || id != 0x0400200 {
		t.Errorf("NewID after FreeID = %#x, %v; want the ID given back", id, err)
	}
}

func TestABurstOfEventsAndRequestsAllocatesNothing(t *testing.T) {
	c, transport := started()
	events, replies := 0, 0
	c.SetEventHandler(func([]byte) { events++ })
	handler := func(uint64, []byte) { replies++ }
	var burst []byte
	for range 64 {
		burst = append(burst, eventPacket(28, 0)...)
	}
	generic := make([]byte, 64)
	generic[0] = KindGenericEvent
	binary.LittleEndian.PutUint32(generic[4:], 8)
	burst = append(burst, generic...)
	reply := replyPacket(0, 0, nil)
	incoming := make([]byte, 0, len(burst)+len(reply))
	written := make([]byte, 0, 1<<20)
	round := func() {
		for range 16 {
			e := c.Begin(18, 0) // ChangeProperty
			e.Uint32(0x0400001)
			e.Uint32(39)
			e.Uint32(31)
			e.Uint8(8)
			e.Pad(3)
			e.Uint32(5)
			e.String("title")
			c.Send()
		}
		c.Begin(opcodeGetInputFocus, 0)
		seq, _ := c.Call(handler, 0)
		for at := 0; at < len(burst); at += 32 {
			binary.LittleEndian.PutUint16(burst[at+2:], uint16(seq)) // the events come after the requests
		}
		binary.LittleEndian.PutUint16(reply[2:], uint16(seq))
		incoming = append(append(incoming[:0], burst...), reply...)
		transport.incoming = incoming
		transport.written = written[:0]
		if err := c.Poll(); err != nil {
			t.Fatal(err)
		}
	}
	round()
	before := events
	if allocs := testing.AllocsPerRun(100, round); allocs != 0 {
		t.Errorf("a burst of 65 events, 16 requests and a reply allocate %v times, want 0", allocs)
	}
	if got := events - before; got != 101*65 || replies != 102 {
		t.Errorf("told %d events and %d replies, want %d and 102", got, replies, 101*65)
	}
}
