package x11

import (
	"slices"
	"testing"
)

// TestAWindowsClientMessageAndDestroyNotifyAreReadBackOnTheServer makes a
// window selecting its structure's events, sends it a ClientMessage with no
// mask, which reaches its own client, and destroys it: after a round trip
// each has been read, the message as it was sent and the window destroyed.
func TestAWindowsClientMessageAndDestroyNotifyAreReadBackOnTheServer(t *testing.T) {
	c := onServer(t)
	window, err := c.NewID()
	if err != nil {
		t.Fatal(err)
	}
	var messages []ClientMessage
	var destroyed []uint32
	c.SetEventHandler(func(packet []byte) {
		switch EventCode(packet) {
		case KindClientMessage:
			messages = append(messages, ClientMessageOf(packet))
		case KindDestroyNotify:
			destroyed = append(destroyed, DestroyNotifyWindow(packet))
		case KindError:
			t.Errorf("a request failed: %v", ErrorOf(packet))
		}
	})
	sent := ClientMessage{Window: window, Type: AtomAtom, Data: [5]uint32{1, 2, 3, 4, 5}}

	if err := c.CreateWindow(window, c.Setup().Screen.Root, 64, 32, EventMaskStructureNotify); err != nil {
		t.Fatal(err)
	}
	if err := c.ChangeProperty(window, AtomCardinal, AtomCardinal, []uint32{7, 8}); err != nil {
		t.Fatal(err)
	}
	if err := c.MapWindow(window); err != nil {
		t.Fatal(err)
	}
	if err := c.SendClientMessage(window, 0, sent); err != nil {
		t.Fatal(err)
	}
	if err := c.DestroyWindow(window); err != nil {
		t.Fatal(err)
	}
	if err := c.Roundtrip(); err != nil {
		t.Fatal(err)
	}

	if !slices.Equal(messages, []ClientMessage{sent}) {
		t.Errorf("read the messages %+v, want %+v", messages, sent)
	}
	if !slices.Equal(destroyed, []uint32{window}) {
		t.Errorf("read the windows destroyed %v, want %d", destroyed, window)
	}
}
