package x11

import (
	"slices"
	"testing"
)

// TestKeyEventsSentAreReadBackAsSent sends a window of the client's a press
// and a release with no mask, which reach the client that made it: each is
// read back as it was sent.
func TestKeyEventsSentAreReadBackAsSent(t *testing.T) {
	c := onServer(t)
	window := inputOnlyWindow(t, c)
	type read struct {
		kind  uint8
		event KeyEvent
	}
	var got []read
	c.SetEventHandler(func(packet []byte) {
		switch EventCode(packet) {
		case KindKeyPress, KindKeyRelease:
			got = append(got, read{EventCode(packet), KeyEventOf(packet)})
		case KindError:
			t.Errorf("a request failed: %v", ErrorOf(packet))
		}
	})
	want := []read{
		{KindKeyPress, KeyEvent{Keycode: 38, Time: 1000, Window: window, State: 1<<13 | 1}},
		{KindKeyRelease, KeyEvent{Keycode: 38, Time: 1010, Window: window, State: 1}},
	}

	for _, sent := range want {
		if err := c.SendKeyEvent(window, 0, sent.kind, sent.event); err != nil {
			t.Fatal(err)
		}
	}
	if err := c.Roundtrip(); err != nil {
		t.Fatal(err)
	}

	if !slices.Equal(got, want) {
		t.Errorf("read the keys %+v, want %+v", got, want)
	}
}

// TestTheKeyboardIsReadOverXKB sets detectable autorepeat, selects the
// keyboard's changes and reads the group and the keymap: the server sets the
// flag, Xvfb and XWayland having it, and answers a keymap of the keys it has.
func TestTheKeyboardIsReadOverXKB(t *testing.T) {
	c := onServer(t)
	if !c.Extensions().XKB.Present {
		t.Skip("the server has no XKB")
	}
	var detectable bool
	group := -1
	var keymap []byte
	c.SetEventHandler(func(packet []byte) {
		if packet[0] == KindError {
			t.Errorf("a request failed: %v", ErrorOf(packet))
		}
	})
	if err := c.SetDetectableAutorepeat(func(_ uint64, reply []byte) { detectable = DetectableAutorepeatOf(reply) }, 0); err != nil {
		t.Fatal(err)
	}
	if err := c.SelectKeyboardChanges(); err != nil {
		t.Fatal(err)
	}
	if err := c.GetKeyboardGroup(func(_ uint64, reply []byte) {
		if reply[0] == KindReply {
			group = int(KeyboardGroupOf(reply))
		}
	}, 0); err != nil {
		t.Fatal(err)
	}
	if err := c.GetKeymap(func(_ uint64, reply []byte) {
		if reply[0] == KindReply {
			keymap = slices.Clone(reply)
		}
	}, 0); err != nil {
		t.Fatal(err)
	}
	if err := c.Roundtrip(); err != nil {
		t.Fatal(err)
	}

	if !detectable {
		t.Error("detectable autorepeat is not set")
	}
	if group < 0 || group > 3 {
		t.Errorf("the group in force is %d, want one of 0 to 3", group)
	}
	// The reply's header: what it holds is the key types, symbols and
	// modifier map, of the keys from the server's least keycode to its most.
	if len(keymap) < 40 {
		t.Fatalf("the keymap's reply is %d bytes, want 40 at least", len(keymap))
	}
	if keymap[12] != 7 || keymap[15] == 0 || keymap[20] == 0 {
		t.Errorf("the keymap's reply is %d bytes, holding %#x with %d types and %d keys' symbols, want the types, symbols and modifier map of some", len(keymap), keymap[12], keymap[15], keymap[20])
	}
}
