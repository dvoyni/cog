package x11

import (
	"encoding/binary"
	"os"
	"runtime"
	"testing"
	"time"
)

// Core requests and events the tests send and read.
const (
	opcodeCreateWindow = 1
	opcodeGetProperty  = 20
	opcodeSendEvent    = 25
	opcodeNoOperation  = 127
	kindClientMessage  = 33
	badWindow          = 3
)

// onServer answers a connection to the X server DISPLAY names, closed when
// the test ends, skipping where there is none: under Linux, CI runs the
// tests under Xvfb.
func onServer(t *testing.T) *Conn {
	t.Helper()
	display := os.Getenv("DISPLAY")
	if runtime.GOOS != "linux" || display == "" {
		t.Skip("no X server: DISPLAY is not set on Linux")
	}
	c, err := Dial(display)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { c.Close() })
	return c
}

// pollUntil polls c until done answers true, failing the test after a
// while. It allocates nothing.
func pollUntil(t *testing.T, c *Conn, done func() bool) {
	t.Helper()
	deadline := time.Now().Add(10 * time.Second)
	for !done() {
		if err := c.Poll(); err != nil {
			t.Fatal(err)
		}
		if time.Now().After(deadline) {
			t.Fatal("what the test waits for never came")
		}
	}
}

// inputOnlyWindow makes a window of c's that is never shown, which events
// a client sends with no mask reach c through.
func inputOnlyWindow(t *testing.T, c *Conn) uint32 {
	t.Helper()
	window, err := c.NewID()
	if err != nil {
		t.Fatal(err)
	}
	e := c.Begin(opcodeCreateWindow, 0) // depth copied from the parent
	e.Uint32(window)
	e.Uint32(c.Setup().Screen.Root)
	e.Uint32(0) // x and y
	e.Uint16(1)
	e.Uint16(1)
	e.Uint16(0) // border
	e.Uint16(2) // InputOnly
	e.Uint32(0) // visual copied from the parent
	e.Uint32(0) // no attributes
	if _, err := c.Send(); err != nil {
		t.Fatal(err)
	}
	return window
}

func TestItConnectsAndNegotiatesTheExtensionsTheDesignNeeds(t *testing.T) {
	c := onServer(t)
	setup := c.Setup()
	if setup.Screen.Root == 0 || setup.Screen.Width == 0 || setup.Screen.RootDepth == 0 || setup.MaxRequestLength == 0 {
		t.Errorf("setup = %+v, want a root, its size, its depth and a longest request", *setup)
	}
	x := c.Extensions()
	for _, tc := range []struct {
		name         string
		got          Extension
		major, minor uint16
	}{
		{"Generic Event Extension", x.GenericEvent, 1, 0},
		{"XKEYBOARD", x.XKB, 1, 0},
		{"XInputExtension", x.XInput, 2, 1},
		{"RANDR", x.RandR, 1, 5},
		{"XFIXES", x.XFixes, 4, 0},
		{"RENDER", x.Render, 0, 8},
	} {
		if !tc.got.Present || tc.got.Opcode < 128 || tc.got.Major < tc.major || tc.got.Major == tc.major && tc.got.Minor < tc.minor {
			t.Errorf("%s = %+v, want it present at %d.%d at least", tc.name, tc.got, tc.major, tc.minor)
		}
	}
	t.Logf("extensions: %+v", *x)
}

func TestRepliesAndErrorsComeAtALaterPollWithoutWaiting(t *testing.T) {
	c := onServer(t)
	atoms := make([]Atom, 3)
	if err := c.InternAtoms([]string{"PRIMARY", "WM_PROTOCOLS", "WM_DELETE_WINDOW"}, atoms); err != nil {
		t.Fatal(err)
	}
	if atoms[0] != 1 || atoms[1] == 0 || atoms[2] == 0 || atoms[1] == atoms[2] {
		t.Errorf("atoms = %v, want PRIMARY's 1 and two others", atoms)
	}

	var eventErrors []Error
	c.SetEventHandler(func(p []byte) {
		if p[0] == KindError {
			eventErrors = append(eventErrors, ErrorOf(p))
		}
	})
	var focus, failed []uint64
	handler := func(tag uint64, p []byte) {
		if p[0] == KindError {
			failed = append(failed, tag)
			return
		}
		focus = append(focus, tag)
	}
	if err := c.Poll(); err != nil {
		t.Fatal(err) // with nothing pending, a poll returns at once
	}
	c.Begin(opcodeGetInputFocus, 0)
	c.Call(handler, 1)
	c.Begin(8, 0).Uint32(0) // MapWindow of no window, which has no reply
	c.Send()
	e := c.Begin(opcodeGetProperty, 0)
	e.Uint32(0) // no window
	e.Uint32(uint32(atoms[1]))
	e.Uint32(0)
	e.Uint32(0)
	e.Uint32(1)
	c.Call(handler, 2)
	c.Begin(opcodeGetInputFocus, 0)
	c.Call(handler, 3)
	polls := 0
	pollUntil(t, c, func() bool { polls++; return len(focus) == 2 })
	if len(focus) != 2 || focus[0] != 1 || focus[1] != 3 || len(failed) != 1 || failed[0] != 2 {
		t.Errorf("replies told to %v and errors to %v, want 1 and 3, and 2", focus, failed)
	}
	if len(eventErrors) != 1 || eventErrors[0].Code != badWindow || eventErrors[0].MajorOpcode != 8 {
		t.Errorf("errors told as events = %+v, want MapWindow's BadWindow", eventErrors)
	}
	t.Logf("the replies came after %d polls", polls)
}

func TestSequenceNumbersWrapOnTheServer(t *testing.T) {
	c := onServer(t)
	for range 3 * 0x10000 {
		c.Begin(opcodeNoOperation, 0)
		if _, err := c.Send(); err != nil {
			t.Fatal(err)
		}
	}
	var told []uint64
	c.Begin(opcodeGetInputFocus, 0)
	seq, err := c.Call(func(tag uint64, p []byte) {
		if p[0] == KindReply {
			told = append(told, tag)
		}
	}, 7)
	if err != nil {
		t.Fatal(err)
	}
	pollUntil(t, c, func() bool { return len(told) > 0 })
	if len(told) != 1 || told[0] != 7 || seq < 3*0x10000 {
		t.Errorf("told %v after request %d, want the reply of tag 7 past 3 × 65,536 requests", told, seq)
	}
}

func TestABurstOfEventsAndRequestsAllocatesNothingOnTheServer(t *testing.T) {
	c := onServer(t)
	window := inputOnlyWindow(t, c)
	atoms := make([]Atom, 1)
	if err := c.InternAtoms([]string{"_COG_TEST"}, atoms); err != nil {
		t.Fatal(err)
	}
	messages := 0
	c.SetEventHandler(func(p []byte) {
		if p[0] == kindClientMessage|sendEventBit && binary.LittleEndian.Uint32(p[4:]) == window {
			messages++
		}
	})
	replies := 0
	handler := func(uint64, []byte) { replies++ }
	const burst = 200
	round := func() {
		for i := range uint32(burst) {
			e := c.Begin(opcodeSendEvent, 0) // not propagated
			e.Uint32(window)
			e.Uint32(0) // no mask: to the window's client
			e.Uint8(kindClientMessage)
			e.Uint8(32) // format
			e.Uint16(0)
			e.Uint32(window)
			e.Uint32(uint32(atoms[0]))
			e.Uint32(i)
			e.Pad(16)
			c.Send()
		}
		c.Begin(opcodeGetInputFocus, 0)
		c.Call(handler, 0)
		want := replies + 1
		pollUntil(t, c, func() bool { return replies == want })
	}
	round()
	before := messages
	if allocs := testing.AllocsPerRun(20, round); allocs != 0 {
		t.Errorf("writing %d requests and reading their %d events and a reply allocate %v times, want 0", burst, burst, allocs)
	}
	if got := messages - before; got != 21*burst {
		t.Errorf("read %d events, want %d", got, 21*burst)
	}
}
