//go:build linux && (amd64 || arm64)

package platformnative

import (
	"os"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// The core requests the tests make as another client does.
const (
	opcodeChangeWindowAttributes = 2
	opcodeKillClient             = 113
	attributeEventMask           = 1 << 11
)

// testX11Window is the window the tests open: shown, 320x240.
var testX11Window = platform.WindowEntry{Title: "platformnative test", Size: platform.Size{Width: 320, Height: 240}}

// openX11Window connects to the X server as the plugin does, disconnected
// as the test ends, and opens testX11Window, skipping where DISPLAY is not
// set. It answers the connection, with no change left to report, and the
// window's XID.
func openX11Window(t *testing.T) (*x11Connection, uint32) {
	t.Helper()
	return openX11WindowAs(t, testX11Window)
}

// openX11WindowAs is openX11Window opening a window as entry asks, once the
// window manager, if one runs, has handled the last test's windows, whose
// XIDs the server gives the new connection.
func openX11WindowAs(t *testing.T, entry platform.WindowEntry) (*x11Connection, uint32) {
	t.Helper()
	if os.Getenv("DISPLAY") == "" {
		t.Skip("DISPLAY is not set")
	}
	if err := SettleX11WindowManager(); err != nil {
		t.Fatal(err)
	}
	connection := &x11Connection{}
	if err := connection.connect(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(connection.disconnect)
	if err := connection.openWindow(platform.Window{}, entry); err != nil {
		t.Fatal(err)
	}
	connection.changes = connection.changes[:0]
	return connection, connection.windows[0].id
}

// dialOtherClient answers a connection of another client's, as a window
// manager's, closed as the test ends.
func dialOtherClient(t *testing.T) *x11.Conn {
	t.Helper()
	other, err := x11.Dial(os.Getenv("DISPLAY"))
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { other.Close() })
	return other
}

// readUntil reads connection, and polls other, until done answers true,
// failing the test after 5s.
func readUntil(t *testing.T, connection *x11Connection, other *x11.Conn, done func() bool) {
	t.Helper()
	for deadline := time.Now().Add(5 * time.Second); !done(); {
		if time.Now().After(deadline) {
			t.Fatal("what the test waits for never came in 5s")
		}
		if connection.conn != nil {
			connection.read()
		}
		if err := other.Poll(); err != nil {
			t.Fatal(err)
		}
	}
}

// TestAWindowManagersPingIsAnsweredToTheRoot sends the window a
// _NET_WM_PING as a window manager does, from another client selecting the
// root's substructure: the plugin sends it back to the root, naming the
// root, as EWMH asks. The other messages sent to the root, as a window
// manager running sends its own, are left out.
func TestAWindowManagersPingIsAnsweredToTheRoot(t *testing.T) {
	connection, id := openX11Window(t)
	manager := dialOtherClient(t)
	root := manager.Setup().Screen.Root
	protocols := connection.atoms[x11AtomWMProtocols]
	var answers []x11.ClientMessage
	manager.SetEventHandler(func(packet []byte) {
		if x11.EventCode(packet) != x11.KindClientMessage {
			return
		}
		if message := x11.ClientMessageOf(packet); message.Type == protocols {
			answers = append(answers, message)
		}
	})
	e := manager.Begin(opcodeChangeWindowAttributes, 0)
	e.Uint32(root)
	e.Uint32(attributeEventMask)
	e.Uint32(x11.EventMaskSubstructureNotify)
	if _, err := manager.Send(); err != nil {
		t.Fatal(err)
	}
	ping := x11.ClientMessage{Window: id, Type: protocols, Data: [5]uint32{uint32(connection.atoms[x11AtomNetWMPing]), 1234, id}}

	if err := manager.SendClientMessage(id, 0, ping); err != nil {
		t.Fatal(err)
	}
	readUntil(t, connection, manager, func() bool { return len(answers) > 0 })

	want := ping
	want.Window = root
	if !slices.Equal(answers, []x11.ClientMessage{want}) {
		t.Errorf("the root was sent %+v, want the ping back naming the root, %+v", answers, want)
	}
	if len(connection.changes) != 0 {
		t.Errorf("the ping reported %v, want nothing", connection.changes)
	}
}

// TestAPumpThroughClosesAndPingsAllocatesNothing sends the window a burst
// of WM_DELETE_WINDOWs and _NET_WM_PINGs, as a window manager does, waits
// until the plugin has read them, then reads and decodes them, answering the
// pings: once warm, none of it allocates.
func TestAPumpThroughClosesAndPingsAllocatesNothing(t *testing.T) {
	connection, id := openX11Window(t)
	protocols := connection.atoms[x11AtomWMProtocols]
	closeRequest := x11.ClientMessage{Window: id, Type: protocols, Data: [5]uint32{uint32(connection.atoms[x11AtomWMDeleteWindow])}}
	ping := x11.ClientMessage{Window: id, Type: protocols, Data: [5]uint32{uint32(connection.atoms[x11AtomNetWMPing]), 1, id}}
	const burst = 16
	pump := func() {
		// A send fails only where the connection has, which the round trip
		// answers.
		for range burst {
			_ = connection.conn.SendClientMessage(id, 0, closeRequest)
			_ = connection.conn.SendClientMessage(id, 0, ping)
		}
		if err := connection.conn.Roundtrip(); err != nil {
			t.Fatal(err)
		}
		connection.read()
		if len(connection.changes) != burst {
			t.Fatalf("the pump reported %d changes, want the %d close requests", len(connection.changes), burst)
		}
		connection.changes = connection.changes[:0]
	}
	pump()

	if allocations := testing.AllocsPerRun(20, pump); allocations != 0 {
		t.Errorf("a pump through %d close requests and pings allocated %v times, want none", burst, allocations)
	}
}

// TestAWindowAnotherClientDestroysIsReportedClosed destroys the window from
// another client, as any client may: the plugin reports it closed.
func TestAWindowAnotherClientDestroysIsReportedClosed(t *testing.T) {
	connection, id := openX11Window(t)
	other := dialOtherClient(t)

	if err := other.DestroyWindow(id); err != nil {
		t.Fatal(err)
	}
	readUntil(t, connection, other, func() bool { return len(connection.changes) > 0 })

	if want := []platform.WindowChange{{Kind: platform.WindowChangeClosed}}; !slices.Equal(connection.changes, want) {
		t.Errorf("the window destroyed reported %v, want %v", connection.changes, want)
	}
	if len(connection.windows) != 0 {
		t.Error("the plugin holds the window destroyed still")
	}
}

// TestAnX11ConnectionThatBreaksReportsEveryWindowClosed has another client
// kill the plugin's, as xkill does, by its window: the next read reports the
// window closed, and the plugin holds no connection after.
func TestAnX11ConnectionThatBreaksReportsEveryWindowClosed(t *testing.T) {
	connection, id := openX11Window(t)
	other := dialOtherClient(t)

	other.Begin(opcodeKillClient, 0).Uint32(id)
	if _, err := other.Send(); err != nil {
		t.Fatal(err)
	}
	readUntil(t, connection, other, func() bool { return connection.conn == nil })

	if want := []platform.WindowChange{{Kind: platform.WindowChangeClosed}}; !slices.Equal(connection.changes, want) {
		t.Errorf("the broken connection reported %v, want %v", connection.changes, want)
	}
}
