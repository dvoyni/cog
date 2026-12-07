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

// kindMapNotify is the core event the tests read that the package reads
// none of.
const kindMapNotify = 19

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
		case KindConfigureNotify:
			if configured := ConfigureNotifyOf(packet); configured.Width == 100 && configured.Height == 50 {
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

// TestAWindowsPlaceFocusAndOwnersAreReadBackOnTheServer makes a window kept
// from the window manager, selecting its structure's and its focus's
// events, moves and resizes it, sends it a FocusIn and a FocusOut with no
// mask, which reach its own client, and reads where its origin lies on the
// root and who owns a selection no client owns: after a round trip each has
// been read, the configure at the place and size asked, the focus changes
// as they were sent, the origin where it was moved, and no owner.
func TestAWindowsPlaceFocusAndOwnersAreReadBackOnTheServer(t *testing.T) {
	c := onServer(t)
	window, err := c.NewID()
	if err != nil {
		t.Fatal(err)
	}
	root := c.Setup().Screen.Root
	var configured []ConfigureNotify
	var focus []FocusChange
	c.SetEventHandler(func(packet []byte) {
		switch EventCode(packet) {
		case KindConfigureNotify:
			configured = append(configured, ConfigureNotifyOf(packet))
		case KindFocusIn, KindFocusOut:
			change := FocusChangeOf(packet)
			if EventCode(packet) == KindFocusOut {
				change.Window = ^change.Window
			}
			focus = append(focus, change)
		case KindError:
			t.Errorf("a request failed: %v", ErrorOf(packet))
		}
	})
	var x, y int16
	owner := uint32(1)
	selection := make([]Atom, 1)
	if err := c.InternAtoms([]string{"_COG_X11_TEST_SELECTION_NO_ONE_OWNS"}, selection); err != nil {
		t.Fatal(err)
	}

	e := c.Begin(opcodeCreateWindow, 0) // the parent's depth
	e.Uint32(window)
	e.Uint32(root)
	e.Uint16(0) // x
	e.Uint16(0) // y
	e.Uint16(64)
	e.Uint16(32)
	e.Uint16(0) // border
	e.Uint16(1) // InputOutput
	e.Uint32(0) // the parent's visual
	e.Uint32(attributeOverrideRedirect)
	e.Uint32(1)
	if _, err := c.Send(); err != nil {
		t.Fatal(err)
	}
	if err := c.SelectEvents(window, EventMaskStructureNotify|EventMaskFocusChange); err != nil {
		t.Fatal(err)
	}
	e = c.Begin(opcodeConfigureWindow, 0)
	e.Uint32(window)
	e.Uint16(configureX | configureY | configureWidth | configureHeight)
	e.Pad(2)
	e.Uint32(30)
	e.Uint32(40)
	e.Uint32(100)
	e.Uint32(50)
	if _, err := c.Send(); err != nil {
		t.Fatal(err)
	}
	sent := []FocusChange{
		{Window: window, Detail: FocusDetailNonlinear, Mode: FocusModeNormal},
		{Window: window, Detail: FocusDetailPointer, Mode: FocusModeGrab},
	}
	if err := c.SendFocusChange(window, 0, KindFocusIn, sent[0]); err != nil {
		t.Fatal(err)
	}
	if err := c.SendFocusChange(window, 0, KindFocusOut, sent[1]); err != nil {
		t.Fatal(err)
	}
	if err := c.TranslateCoordinates(window, root, func(_ uint64, reply []byte) {
		if reply[0] == KindError {
			t.Errorf("translating failed: %v", ErrorOf(reply))
			return
		}
		x, y = TranslatedPosition(reply)
	}, 0); err != nil {
		t.Fatal(err)
	}
	if err := c.GetSelectionOwner(selection[0], func(_ uint64, reply []byte) {
		if reply[0] == KindError {
			t.Errorf("reading the owner failed: %v", ErrorOf(reply))
			return
		}
		owner = SelectionOwnerOf(reply)
	}, 0); err != nil {
		t.Fatal(err)
	}
	if err := c.DestroyWindow(window); err != nil {
		t.Fatal(err)
	}
	if err := c.Roundtrip(); err != nil {
		t.Fatal(err)
	}

	if want := []ConfigureNotify{{Window: window, X: 30, Y: 40, Width: 100, Height: 50}}; !slices.Equal(configured, want) {
		t.Errorf("read the configures %+v, want %+v", configured, want)
	}
	sent[1].Window = ^window
	if !slices.Equal(focus, sent) {
		t.Errorf("read the focus changes %+v, want %+v, the second out", focus, sent)
	}
	if x != 30 || y != 40 {
		t.Errorf("read the origin on the root at %d,%d, want 30,40", x, y)
	}
	if owner != 0 {
		t.Errorf("read the selection owned by %d, want none", owner)
	}
}

// TestTheMonitorsAreReadOnTheServer selects RandR's changes on the root and
// reads the monitors: the server has at least one, each within the screen.
// Where the server's RandR is absent or older than 1.5, which has no
// monitors, the read answers ErrNoMonitors, and the test skips.
func TestTheMonitorsAreReadOnTheServer(t *testing.T) {
	c := onServer(t)
	if !c.HasMonitors() {
		if err := c.GetMonitors(c.Setup().Screen.Root, nil, 0); err != ErrNoMonitors {
			t.Errorf("reading the monitors without them answered %v, want ErrNoMonitors", err)
		}
		t.Skip("the server's RandR tells no monitors")
	}
	c.SetEventHandler(func(packet []byte) {
		if EventCode(packet) == KindError {
			t.Errorf("a request failed: %v", ErrorOf(packet))
		}
	})
	screen := c.Setup().Screen
	var monitors []Monitor

	if err := c.SelectMonitorChanges(screen.Root); err != nil {
		t.Fatal(err)
	}
	if err := c.GetMonitors(screen.Root, func(_ uint64, reply []byte) {
		if reply[0] == KindError {
			t.Errorf("reading the monitors failed: %v", ErrorOf(reply))
			return
		}
		monitors = AppendMonitors(monitors, reply)
	}, 0); err != nil {
		t.Fatal(err)
	}
	if err := c.Roundtrip(); err != nil {
		t.Fatal(err)
	}

	if len(monitors) == 0 {
		t.Fatal("read no monitor")
	}
	for _, monitor := range monitors {
		if monitor.Width == 0 || monitor.Height == 0 || int(monitor.X)+int(monitor.Width) > int(screen.Width) || int(monitor.Y)+int(monitor.Height) > int(screen.Height) {
			t.Errorf("read the monitor %+v, want it within the %dx%d screen", monitor, screen.Width, screen.Height)
		}
	}
}

// TestMonitorsAreReadPastEachOnesOutputs reads a GetMonitors reply of two
// monitors, the first with two outputs: each is read in order, its place
// and size, the second found past the first's outputs.
func TestMonitorsAreReadPastEachOnesOutputs(t *testing.T) {
	le := binary.LittleEndian
	reply := make([]byte, randrMonitorsReplySize)
	reply[0] = KindReply
	le.PutUint32(reply[8:], 2)
	monitor := func(x, y int16, width, height uint16, outputs int) {
		b := make([]byte, randrMonitorSize+4*outputs)
		le.PutUint16(b[6:], uint16(outputs))
		le.PutUint16(b[8:], uint16(x))
		le.PutUint16(b[10:], uint16(y))
		le.PutUint16(b[12:], width)
		le.PutUint16(b[14:], height)
		reply = append(reply, b...)
	}
	monitor(0, 0, 1920, 1080, 2)
	monitor(-1280, 100, 1280, 1024, 1)

	got := AppendMonitors(nil, reply)

	want := []Monitor{{X: 0, Y: 0, Width: 1920, Height: 1080}, {X: -1280, Y: 100, Width: 1280, Height: 1024}}
	if !slices.Equal(got, want) {
		t.Errorf("read the monitors %+v, want %+v", got, want)
	}
}
