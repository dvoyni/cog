//go:build linux && (amd64 || arm64)

package platformnative

import (
	"encoding/binary"
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// The core requests the tests make as another client does.
const (
	opcodeConfigureWindow = 12
	opcodeGetGeometry     = 14
	opcodeDeleteProperty  = 19
)

// attributeOverrideRedirect is the attribute keeping a window from the
// window manager, a bit of ChangeWindowAttributes' value mask.
const attributeOverrideRedirect = 1 << 9

// The values ConfigureWindow sets that the tests set, bits of its value
// mask in the order of its values.
const (
	configureX      = 1 << 0
	configureY      = 1 << 1
	configureWidth  = 1 << 2
	configureHeight = 1 << 3
)

// ICCCM's NormalState, a window shown, which WM_STATE holds.
const x11NormalState = 1

// readTwice reads connection twice, each after a round trip: the first
// decodes the notifies another client's changes made, sending the reads of
// the properties they name, and the second decodes the replies.
func readTwice(t *testing.T, connection *x11Connection) {
	t.Helper()
	for range 2 {
		if err := connection.conn.Roundtrip(); err != nil {
			t.Fatal(err)
		}
		connection.read()
	}
}

// writeProperty writes window's property as other, a window manager, does,
// waiting until the server has handled it.
func writeProperty(t *testing.T, other *x11.Conn, window uint32, property, kind x11.Atom, values ...uint32) {
	t.Helper()
	if err := other.ChangeProperty(window, property, kind, values); err != nil {
		t.Fatal(err)
	}
	if err := other.Roundtrip(); err != nil {
		t.Fatal(err)
	}
}

// configureWindow moves window to x, y on the root and resizes it to size,
// as other, a window manager, does, waiting until the server has handled
// it. The window is first made override-redirect, so that a window manager
// running redirects none of it, applying it later, as it redirects no
// configure of its own.
func configureWindow(t *testing.T, other *x11.Conn, window uint32, x, y int, size platform.Size) {
	t.Helper()
	e := other.Begin(opcodeChangeWindowAttributes, 0)
	e.Uint32(window)
	e.Uint32(attributeOverrideRedirect)
	e.Uint32(1)
	if _, err := other.Send(); err != nil {
		t.Fatal(err)
	}
	e = other.Begin(opcodeConfigureWindow, 0)
	e.Uint32(window)
	e.Uint16(configureX | configureY | configureWidth | configureHeight)
	e.Pad(2)
	e.Uint32(uint32(x))
	e.Uint32(uint32(y))
	e.Uint32(uint32(size.Width))
	e.Uint32(uint32(size.Height))
	if _, err := other.Send(); err != nil {
		t.Fatal(err)
	}
	if err := other.Roundtrip(); err != nil {
		t.Fatal(err)
	}
}

// TestAResizeIsReportedOnceAtTheSizeTheServerGivesTheWindow resizes the
// window and then moves it alone, as a window manager does: the resize is
// reported once, at the size the server gives the window, in window space
// at scale 1, and the move reports nothing.
func TestAResizeIsReportedOnceAtTheSizeTheServerGivesTheWindow(t *testing.T) {
	connection, id := openX11Window(t)
	other := dialOtherClient(t)
	size := platform.Size{Width: 400, Height: 300}

	configureWindow(t, other, id, 0, 0, size)
	readTwice(t, connection)
	configureWindow(t, other, id, 50, 60, size)
	readTwice(t, connection)

	want := []platform.WindowChange{{Kind: platform.WindowChangeResize, Size: size, FramebufferSize: size, Scale: 1}}
	if !slices.Equal(connection.changes, want) {
		t.Errorf("the resize and the move reported %v, want %v", connection.changes, want)
	}
}

// TestAResizeWhileMinimizedIsReportedAsTheWindowIsRestored minimizes the
// window by its WM_STATE, resizes it, and restores it, as a window manager
// does: the window stays 0x0 through the resize, and the restore reports
// it at the size it was given meanwhile.
func TestAResizeWhileMinimizedIsReportedAsTheWindowIsRestored(t *testing.T) {
	connection, id := openX11Window(t)
	other := dialOtherClient(t)
	wmState := connection.atoms[x11AtomWMState]
	size := platform.Size{Width: 400, Height: 300}

	writeProperty(t, other, id, wmState, wmState, x11IconicState, 0)
	readTwice(t, connection)
	configureWindow(t, other, id, 0, 0, size)
	readTwice(t, connection)
	writeProperty(t, other, id, wmState, wmState, x11NormalState, 0)
	readTwice(t, connection)

	want := []platform.WindowChange{
		{Kind: platform.WindowChangeResize, Scale: 1},
		{Kind: platform.WindowChangeResize, Size: size, FramebufferSize: size, Scale: 1},
	}
	if !slices.Equal(connection.changes, want) {
		t.Errorf("the minimize, the resize and the restore reported %v, want %v", connection.changes, want)
	}
}

// TestAMinimizeTheWindowManagerTellsIsReportedZeroSizedUntilRestored writes
// the window's WM_STATE and then its _NET_WM_STATE as a window manager
// minimizing and restoring it does, each alone: either minimizes it, and
// the plugin reports it 0x0 at its scale, then at its size again, once each.
func TestAMinimizeTheWindowManagerTellsIsReportedZeroSizedUntilRestored(t *testing.T) {
	connection, id := openX11Window(t)
	other := dialOtherClient(t)
	wmState := connection.atoms[x11AtomWMState]
	netWMState := connection.atoms[x11AtomNetWMState]
	hidden := uint32(connection.atoms[x11AtomNetWMStateHidden])
	fullscreen := uint32(connection.atoms[x11AtomNetWMStateFullscreen])
	minimized := platform.WindowChange{Kind: platform.WindowChangeResize, Scale: 1}
	restored := platform.WindowChange{Kind: platform.WindowChangeResize, Size: testX11Window.Size, FramebufferSize: testX11Window.Size, Scale: 1}
	for _, step := range []struct {
		name     string
		property x11.Atom
		kind     x11.Atom
		values   []uint32
		want     []platform.WindowChange
	}{
		{"WM_STATE NormalState", wmState, wmState, []uint32{x11NormalState, 0}, nil},
		{"WM_STATE IconicState", wmState, wmState, []uint32{x11IconicState, 0}, []platform.WindowChange{minimized}},
		{"WM_STATE NormalState again", wmState, wmState, []uint32{x11NormalState, 0}, []platform.WindowChange{restored}},
		{"_NET_WM_STATE fullscreen", netWMState, x11.AtomAtom, []uint32{fullscreen}, nil},
		{"_NET_WM_STATE hidden", netWMState, x11.AtomAtom, []uint32{fullscreen, hidden}, []platform.WindowChange{minimized}},
		{"_NET_WM_STATE empty", netWMState, x11.AtomAtom, nil, []platform.WindowChange{restored}},
	} {
		writeProperty(t, other, id, step.property, step.kind, step.values...)
		readTwice(t, connection)

		if !slices.Equal(connection.changes, step.want) {
			t.Errorf("after %s the plugin reported %v, want %v", step.name, connection.changes, step.want)
		}
		connection.changes = connection.changes[:0]
	}
}

// TestAMinimizeUndoneBeforeItsReadIsAnsweredReportsNothing minimizes the
// window as a window manager does, and restores it after the plugin sent
// the read of the minimize, its reply waiting: the plugin keeps the answer
// of the read the restore made alone, reporting no minimize.
func TestAMinimizeUndoneBeforeItsReadIsAnsweredReportsNothing(t *testing.T) {
	connection, id := openX11Window(t)
	other := dialOtherClient(t)
	wmState := connection.atoms[x11AtomWMState]

	writeProperty(t, other, id, wmState, wmState, x11IconicState, 0)
	if err := connection.conn.Roundtrip(); err != nil {
		t.Fatal(err)
	}
	connection.read() // decodes the minimize's notify, sending its read
	if err := connection.conn.Roundtrip(); err != nil {
		t.Fatal(err) // buffers the read's answer, IconicState
	}
	e := other.Begin(opcodeDeleteProperty, 0)
	e.Uint32(id)
	e.Uint32(uint32(wmState))
	if _, err := other.Send(); err != nil {
		t.Fatal(err)
	}
	if err := other.Roundtrip(); err != nil {
		t.Fatal(err)
	}
	readTwice(t, connection)

	if len(connection.changes) != 0 {
		t.Errorf("the minimize undone reported %v, want nothing", connection.changes)
	}
}

// TestAPumpThroughMinimizesAndRestoresAllocatesNothing has the window
// minimized and restored by its WM_STATE as a window manager does, and the
// plugin read them, its reads answered: once warm, none of it allocates.
func TestAPumpThroughMinimizesAndRestoresAllocatesNothing(t *testing.T) {
	connection, id := openX11Window(t)
	other := dialOtherClient(t)
	wmState := connection.atoms[x11AtomWMState]
	pump := func() {
		for _, state := range [...]uint32{x11IconicState, x11NormalState} {
			writeProperty(t, other, id, wmState, wmState, state, 0)
			readTwice(t, connection)
		}
		if len(connection.changes) != 2 {
			t.Fatalf("the pump reported %v, want the minimize and the restore", connection.changes)
		}
		connection.changes = connection.changes[:0]
	}
	pump()

	if allocations := testing.AllocsPerRun(20, pump); allocations != 0 {
		t.Errorf("a pump through a minimize and a restore allocated %v times, want none", allocations)
	}
}

// TestAWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhileOnTheServer
// puts the window fullscreen, asks it another size meanwhile, and takes it
// out, reading its size on the server as another client: the window
// manager makes it the screen's size, keeps it while fullscreen, and the
// plugin has it take the size asked as it leaves. It skips where no window
// manager runs, since one applies fullscreen. platformtest's test of the
// same name checks it through what platform reports, once the plugin
// reports resizes.
func TestAWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhileOnTheServer(t *testing.T) {
	connection, id := openX11WindowAs(t, testX11Window)
	if err := checkX11WindowManager(connection.conn); err != nil {
		t.Fatal(err)
	}
	if !x11WindowManager {
		t.Skip("no window manager runs on the X server to apply fullscreen")
	}
	other := dialOtherClient(t)
	screen := connection.conn.Setup().Screen
	var size platform.Size
	readSize := func() {
		other.Begin(opcodeGetGeometry, 0).Uint32(id)
		if _, err := other.Call(func(_ uint64, reply []byte) {
			if reply[0] != x11.KindError {
				size = platform.Size{Width: int(binary.LittleEndian.Uint16(reply[16:])), Height: int(binary.LittleEndian.Uint16(reply[18:]))}
			}
		}, 0); err != nil {
			t.Fatal(err)
		}
		if err := other.Sync(); err != nil {
			t.Fatal(err)
		}
	}
	change := func(previous, next platform.WindowEntry, want platform.Size) {
		t.Helper()
		if err := connection.changeWindow(platform.Window{}, previous, next); err != nil {
			t.Fatal(err)
		}
		readUntil(t, connection, other, func() bool {
			readSize()
			return size == want
		})
	}
	fullscreen := testX11Window
	fullscreen.Fullscreen = true
	asked := fullscreen
	asked.Size = platform.Size{Width: 400, Height: 300}
	left := asked
	left.Fullscreen = false
	screenSize := platform.Size{Width: int(screen.Width), Height: int(screen.Height)}

	change(testX11Window, fullscreen, screenSize)
	if err := connection.changeWindow(platform.Window{}, fullscreen, asked); err != nil {
		t.Fatal(err)
	}
	if err := connection.conn.Roundtrip(); err != nil {
		t.Fatal(err)
	}
	if readSize(); size != screenSize {
		t.Errorf("the fullscreen window went from %v to %v at a size asked, want it kept", screenSize, size)
	}
	change(asked, left, asked.Size)
}
