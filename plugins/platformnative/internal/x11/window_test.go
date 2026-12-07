package x11

import (
	"encoding/binary"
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

// The core events
// TestAWindowsPropertyIsReadBackAndItIsResizedAndWithdrawnOnTheServer reads
// that the package reads none of.
const (
	kindMapNotify       = 19
	kindConfigureNotify = 22
)

// attributeOverrideRedirect is CreateWindow's attribute keeping a window
// from the window manager, a bit of its value mask.
const attributeOverrideRedirect = 1 << 9

// TestAWindowsPropertyIsReadBackAndItIsResizedAndWithdrawnOnTheServer makes
// a window selecting its structure's and its properties' events, writes a
// text property and reads it back, then maps, resizes and withdraws it:
// after a round trip the property's notify, the resize and the unmap have
// been read.
func TestAWindowsPropertyIsReadBackAndItIsResizedAndWithdrawnOnTheServer(t *testing.T) {
	c := onServer(t)
	window, err := c.NewID()
	if err != nil {
		t.Fatal(err)
	}
	var events []string
	var notified []PropertyNotify
	c.SetEventHandler(func(packet []byte) {
		switch EventCode(packet) {
		case KindPropertyNotify:
			notified = append(notified, PropertyNotifyOf(packet))
		case kindMapNotify:
			events = append(events, "mapped")
		case kindConfigureNotify:
			if width, height := binary.LittleEndian.Uint16(packet[20:]), binary.LittleEndian.Uint16(packet[22:]); width == 100 && height == 50 {
				events = append(events, "resized to 100x50")
			}
		case KindUnmapNotify:
			events = append(events, "unmapped")
		case KindError:
			t.Errorf("a request failed: %v", ErrorOf(packet))
		}
	})
	const text = "titled ✓"
	var kind Atom
	var format uint8
	var value string

	// Override-redirect, so that a window manager running redirects neither
	// the map nor the resize.
	e := c.Begin(opcodeCreateWindow, 0) // the parent's depth
	e.Uint32(window)
	e.Uint32(c.Setup().Screen.Root)
	e.Uint16(0) // x
	e.Uint16(0) // y
	e.Uint16(64)
	e.Uint16(32)
	e.Uint16(0) // border
	e.Uint16(1) // InputOutput
	e.Uint32(0) // the parent's visual
	e.Uint32(attributeOverrideRedirect | attributeEventMask)
	e.Uint32(1)
	e.Uint32(EventMaskStructureNotify | EventMaskPropertyChange)
	if _, err := c.Send(); err != nil {
		t.Fatal(err)
	}
	if err := c.ChangePropertyString(window, AtomWMName, AtomCardinal, text); err != nil {
		t.Fatal(err)
	}
	if err := c.GetProperty(window, AtomWMName, 64, func(_ uint64, reply []byte) {
		if reply[0] == KindError {
			t.Errorf("reading the property failed: %v", ErrorOf(reply))
			return
		}
		var read []byte
		kind, format, read = PropertyValue(reply)
		value = string(read)
	}, 0); err != nil {
		t.Fatal(err)
	}
	if err := c.MapWindow(window); err != nil {
		t.Fatal(err)
	}
	if err := c.ResizeWindow(window, 100, 50); err != nil {
		t.Fatal(err)
	}
	if err := c.WithdrawWindow(window, c.Setup().Screen.Root); err != nil {
		t.Fatal(err)
	}
	if err := c.Roundtrip(); err != nil {
		t.Fatal(err)
	}

	if kind != AtomCardinal || format != 8 || value != text {
		t.Errorf("read the property back as %q, of type %d in format %d, want %q of type %d in format 8", value, kind, format, text, AtomCardinal)
	}
	if want := []PropertyNotify{{Window: window, Atom: AtomWMName}}; !slices.Equal(notified, want) {
		t.Errorf("read the property notifies %+v, want %+v", notified, want)
	}
	if want := []string{"mapped", "resized to 100x50", "unmapped"}; !slices.Equal(events, want) {
		t.Errorf("read the events %v, want %v", events, want)
	}
}
