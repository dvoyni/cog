//go:build linux && !android && (amd64 || arm64)

package host

import (
	"encoding/binary"
	"os"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/host/internal/x11"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// The core requests the tests make as another client does.
const (
	opcodeChangeWindowAttributes = 2
	opcodeKillClient             = 113
	attributeEventMask           = 1 << 11
)

// testX11Window is the window the tests open, 320x240 and shown, which
// openX11Window opens hidden.
var testX11Window = platform.WindowEntry{Title: "host test", Size: platform.Size{Width: 320, Height: 240}}

// openX11Window connects to the X server as the plugin does, disconnected
// as the test ends, and opens testX11Window hidden, skipping where DISPLAY
// is not set, so that no window manager manages it, focuses it, or writes
// its WM_STATE and _NET_WM_STATE, which the test alone does, as a window
// manager does. It answers the connection, with no change left to report,
// and the window's XID.
func openX11Window(t *testing.T) (*x11Connection, uint32) {
	t.Helper()
	hidden := testX11Window
	hidden.Hidden = true
	return openX11WindowAs(t, hidden)
}

// openX11WindowAs is openX11Window opening a window as entry asks, once the
// window manager, if one runs, has handled the last test's windows, whose
// XIDs the server gives the new connection. A window shown is answered once
// the server shows it: a window manager places the window in its frame,
// moving it on the screen, before it maps it, so a pointer the test puts in
// the window stays where it was put.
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
	if !entry.Hidden {
		for deadline := time.Now().Add(5 * time.Second); ; time.Sleep(time.Millisecond) {
			mapState, err := readX11MapState(connection.conn, connection.windows[0].id)
			if err != nil {
				t.Fatal(err)
			}
			if mapState == mapStateViewable {
				break
			}
			if time.Now().After(deadline) {
				t.Fatal("the server showed the window in no 5s")
			}
		}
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

// sendFocusChange sends window a FocusIn, or a FocusOut where focused is
// false, of detail and mode, as the server sends it, from other, waiting
// until the server has handled it.
func sendFocusChange(t *testing.T, other *x11.Conn, window uint32, focused bool, detail, mode uint8) {
	t.Helper()
	kind := uint8(x11.KindFocusOut)
	if focused {
		kind = x11.KindFocusIn
	}
	if err := other.SendFocusChange(window, 0, kind, x11.FocusChange{Window: window, Detail: detail, Mode: mode}); err != nil {
		t.Fatal(err)
	}
	if err := other.Roundtrip(); err != nil {
		t.Fatal(err)
	}
}

// TestTheFocusIsReportedAsItChangesAndEachChangeToInput sends the window
// the focus events the server sends as the focus moves: a gain, the same
// gain again, a grab's and the pointer's, which move no focus of the
// window's, a focus moving inside it, and a loss. Platform is told the gain
// and the loss once each, and input every change of the window's own, in
// order, the gain told again releasing nothing.
func TestTheFocusIsReportedAsItChangesAndEachChangeToInput(t *testing.T) {
	connection, id := openX11Window(t)
	other := dialOtherClient(t)
	for _, change := range []struct {
		focused      bool
		detail, mode uint8
	}{
		{true, x11.FocusDetailNonlinear, x11.FocusModeNormal},
		{true, x11.FocusDetailNonlinear, x11.FocusModeNormal},
		{false, x11.FocusDetailNonlinear, x11.FocusModeGrab},
		{true, x11.FocusDetailNonlinear, x11.FocusModeUngrab},
		{false, x11.FocusDetailPointer, x11.FocusModeNormal},
		{false, x11.FocusDetailInferior, x11.FocusModeNormal},
		{false, x11.FocusDetailNonlinear, x11.FocusModeNormal},
	} {
		sendFocusChange(t, other, id, change.focused, change.detail, change.mode)
	}
	if err := connection.conn.Roundtrip(); err != nil {
		t.Fatal(err)
	}
	connection.read()

	want := []platform.WindowChange{
		{Kind: platform.WindowChangeFocus, Focused: true},
		{Kind: platform.WindowChangeFocus},
	}
	if !slices.Equal(connection.changes, want) {
		t.Errorf("the focus events reported %v to platform, want %v", connection.changes, want)
	}
	wantInput := []input.Change{
		{Kind: input.ChangeFocus, Focused: true},
		{Kind: input.ChangeFocus, Focused: true},
		{Kind: input.ChangeFocus},
	}
	if !slices.Equal(connection.inputChanges, wantInput) {
		t.Errorf("the focus events reported %v to input, want %v", connection.inputChanges, wantInput)
	}
}

// TestAPumpThroughResizesAndFocusChangesAllocatesNothing resizes the window
// back and forth and moves the focus in and out of it, as a window manager
// does, and has the plugin read them, the reads of the window's place they
// make answered: once warm, none of it allocates.
func TestAPumpThroughResizesAndFocusChangesAllocatesNothing(t *testing.T) {
	connection, id := openX11Window(t)
	other := dialOtherClient(t)
	sizes := [...]platform.Size{{Width: 400, Height: 300}, testX11Window.Size}
	pump := func() {
		for _, size := range sizes {
			configureWindow(t, other, id, 10, 20, size)
			sendFocusChange(t, other, id, size == sizes[0], x11.FocusDetailNonlinear, x11.FocusModeNormal)
			readTwice(t, connection)
		}
		if len(connection.changes) != 4 || len(connection.inputChanges) != 2 {
			t.Fatalf("the pump reported %v and %v, want two resizes and two focus changes", connection.changes, connection.inputChanges)
		}
		connection.changes = connection.changes[:0]
		connection.inputChanges = connection.inputChanges[:0]
	}
	pump()

	if allocations := testing.AllocsPerRun(20, pump); allocations != 0 {
		t.Errorf("a pump through resizes and focus changes allocated %v times, want none", allocations)
	}
}

// TestAnX11WindowIsClassedByTheAppIDAndCarriesTheIcon opens a window with
// an icon of two sizes: its WM_CLASS holds the app ID as its instance and
// its class, and its _NET_WM_ICON each size, smallest first.
func TestAnX11WindowIsClassedByTheAppIDAndCarriesTheIcon(t *testing.T) {
	if os.Getenv("DISPLAY") == "" {
		t.Skip("DISPLAY is not set")
	}
	if err := SettleX11WindowManager(); err != nil {
		t.Fatal(err)
	}
	icons := []windowIcon{makeTestWindowIcon(16), makeTestWindowIcon(24)}
	connection := &x11Connection{icons: icons}
	if err := connection.connect(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(connection.disconnect)
	hidden := testX11Window
	hidden.Hidden = true
	if err := connection.openWindow(platform.Window{}, hidden); err != nil {
		t.Fatal(err)
	}
	other := dialOtherClient(t)
	id := connection.windows[0].id

	class, err := readX11Property(other, id, x11.AtomWMClass)
	if want := readAppID() + "\x00" + readAppID() + "\x00"; err != nil || string(class) != want {
		t.Errorf("WM_CLASS is %q (%v), want %q", class, err, want)
	}
	icon, err := readX11Property(other, id, connection.atoms[x11AtomNetWMIcon])
	if err != nil {
		t.Fatal(err)
	}
	want := makeNetWMIcon(icons, 1<<16)
	var values []uint32
	for index := 0; index+4 <= len(icon); index += 4 {
		values = append(values, binary.LittleEndian.Uint32(icon[index:]))
	}
	if !slices.Equal(values, want) {
		t.Errorf("_NET_WM_ICON holds %d values, want the %d of the 16 and 24 px icons", len(values), len(want))
	}
}
