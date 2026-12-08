//go:build linux && !android && (amd64 || arm64)

package host

import (
	"encoding/binary"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/host/internal/x11"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// The requests the tests make of other extensions' than the plugin makes.
const (
	xfixesGetCursorImage = 4
	xtestFakeInput       = 2
	xtestMotionNotify    = 6
)

// useCursorTheme has the cursors read from a theme of the test's own,
// "cogtest", alone: its pointer, its text under the older name xterm only,
// and its wait animated in two frames, each 24 pixels, with no theme
// "default" to fall back to, so that the other shapes are the core cursor
// font's.
func useCursorTheme(t *testing.T) {
	t.Helper()
	directory := t.TempDir()
	writeCursorTheme(t, directory, "cogtest", "", map[string][]byte{
		"pointer": makeXcursorFile(xcursorImage{nominal: 24, width: 24, height: 24, hotX: 3, hotY: 5, pixel: 0xff102030}),
		"xterm":   makeXcursorFile(xcursorImage{nominal: 24, width: 8, height: 24, hotX: 4, hotY: 12, pixel: 0xff405060}),
		"wait": makeXcursorFile(
			xcursorImage{nominal: 24, width: 24, height: 24, delay: 30, pixel: 0xff708090},
			xcursorImage{nominal: 24, width: 24, height: 24, delay: 30, pixel: 0xff8090a0},
		),
	})
	t.Setenv("XCURSOR_PATH", directory)
	t.Setenv("XCURSOR_THEME", "cogtest")
	t.Setenv("XCURSOR_SIZE", "24")
}

// readCursorName answers the name the server gives cursor, after a round
// trip of conn.
func readCursorName(t *testing.T, conn *x11.Conn, cursor uint32) string {
	t.Helper()
	var name string
	if err := conn.GetCursorName(cursor, func(_ uint64, reply []byte) { name = string(x11.CursorNameOf(reply)) }, 0); err != nil {
		t.Fatal(err)
	}
	if err := conn.Sync(); err != nil {
		t.Fatal(err)
	}
	return name
}

// shownCursorImage is the cursor the server shows where the pointer is, as
// XFixes' GetCursorImage tells it: its size, its hot spot and its first
// pixel, ARGB.
type shownCursorImage struct {
	width, height, hotX, hotY uint16
	pixel                     uint32
}

// readShownCursorImage warps the pointer into window, at 10, 10, from
// other's connection, and answers the cursor the server shows there, once
// wanted answers true of it, or after 2s. A window manager maps a window,
// places it and may move it a while after the plugin asks, which may leave
// the pointer warped before outside it, so the warp is made again until
// then.
func readShownCursorImage(t *testing.T, other *x11.Conn, window uint32, wanted func(shownCursorImage) bool) shownCursorImage {
	t.Helper()
	var shown shownCursorImage
	for deadline := time.Now().Add(2 * time.Second); ; time.Sleep(5 * time.Millisecond) {
		if err := other.WarpPointer(window, 10, 10); err != nil {
			t.Fatal(err)
		}
		other.Begin(other.Extensions().XFixes.Opcode, xfixesGetCursorImage)
		if _, err := other.Call(func(_ uint64, reply []byte) {
			le := binary.LittleEndian
			shown = shownCursorImage{width: le.Uint16(reply[12:]), height: le.Uint16(reply[14:]), hotX: le.Uint16(reply[16:]), hotY: le.Uint16(reply[18:])}
			if shown.width > 0 {
				shown.pixel = le.Uint32(reply[32:])
			}
		}, 0); err != nil {
			t.Fatal(err)
		}
		if err := other.Sync(); err != nil {
			t.Fatal(err)
		}
		if wanted(shown) || time.Now().After(deadline) {
			return shown
		}
	}
}

// openShownX11Window opens testX11Window shown, as openX11WindowAs does,
// its focus left to the test to give: its focus's events, which a window
// manager sends as it focuses the window, are no longer selected, and those
// read before are dropped, so that the cursor's hold follows the focus the
// test sets alone.
func openShownX11Window(t *testing.T) (*x11Connection, uint32) {
	t.Helper()
	connection, id := openX11WindowAs(t, testX11Window)
	if err := connection.conn.SelectEvents(id, x11EventMask&^x11.EventMaskFocusChange); err != nil {
		t.Fatal(err)
	}
	if err := connection.conn.Roundtrip(); err != nil {
		t.Fatal(err)
	}
	connection.read()
	connection.windows[0].focused = false
	connection.changes = connection.changes[:0]
	connection.inputChanges = connection.inputChanges[:0]
	return connection, id
}

// pumpCursorUntil reads connection and holds its cursor, as its Pump does,
// until done answers true, failing the test after 5s.
func pumpCursorUntil(t *testing.T, connection *x11Connection, done func() bool) {
	t.Helper()
	for deadline := time.Now().Add(5 * time.Second); !done(); time.Sleep(time.Millisecond) {
		if time.Now().After(deadline) {
			t.Fatal("what the test waits for never came in 5s")
		}
		connection.read()
		connection.holdCursor()
	}
}

// grabStatus answers the status of other's grab of the pointer to window.
func grabStatus(t *testing.T, other *x11.Conn, window uint32) uint8 {
	t.Helper()
	var status uint8
	if err := other.GrabPointer(window, func(_ uint64, reply []byte) { status = x11.GrabStatusOf(reply) }, 0); err != nil {
		t.Fatal(err)
	}
	if err := other.Sync(); err != nil {
		t.Fatal(err)
	}
	return status
}

// readPointer answers where the pointer is in window, in pixels, as other
// reads it.
func readPointer(t *testing.T, other *x11.Conn, window uint32) (int16, int16) {
	t.Helper()
	var x, y int16
	if err := other.QueryPointer(window, func(_ uint64, reply []byte) { x, y, _ = x11.PointerInWindow(reply) }, 0); err != nil {
		t.Fatal(err)
	}
	if err := other.Sync(); err != nil {
		t.Fatal(err)
	}
	return x, y
}

// TestEachShapeShowsTheThemesCursorElseTheCursorFontsNamedItsCSSName sets
// each shape on a window: the server shows the theme's image where the
// theme has the shape, under its CSS name or its older one, else the core
// cursor font's glyph, each cursor named the shape's CSS name and made with
// no error, and the same cursor for a shape shown again. X.org tells an
// animated cursor, the theme's wait, by a 1x1 stand-in, so that the
// server's taking it with no error is what shows it made.
func TestEachShapeShowsTheThemesCursorElseTheCursorFontsNamedItsCSSName(t *testing.T) {
	useCursorTheme(t)
	connection, id := openShownX11Window(t)
	other := dialOtherClient(t)
	if !connection.conn.Extensions().XFixes.Present || connection.cursor.pictureFormat == 0 {
		t.Skip("the server has no XFixes or no RENDER")
	}
	themed := map[platform.CursorShape]shownCursorImage{
		platform.CursorShapePointer: {width: 24, height: 24, hotX: 3, hotY: 5, pixel: 0xff102030},
		platform.CursorShapeText:    {width: 8, height: 24, hotX: 4, hotY: 12, pixel: 0xff405060},
		platform.CursorShapeWait:    {width: 1, height: 1},
	}

	made := map[platform.CursorShape]uint32{}
	for shape := platform.CursorShapeDefault; shape <= platform.CursorShapeWait; shape++ {
		connection.setCursor(platform.Window{}, platform.CursorRequest{Shape: shape})
		cursor := connection.windows[0].shownCursor
		made[shape] = cursor
		if name, want := readCursorName(t, connection.conn, cursor), x11CursorShapes[shape].name; name != want {
			t.Errorf("the shape %d's cursor is named %q, want %q", shape, name, want)
		}
		want, isThemed := themed[shape]
		isGlyph := func(shown shownCursorImage) bool { return shown.width > 1 && shown.width != 24 }
		shown := readShownCursorImage(t, other, id, func(shown shownCursorImage) bool { return isThemed && shown == want || !isThemed && isGlyph(shown) })
		if isThemed && shown != want {
			t.Errorf("the shape %d shows %+v, want the theme's %+v", shape, shown, want)
		}
		if !isThemed && !isGlyph(shown) {
			t.Errorf("the shape %d shows %+v, want the cursor font's glyph", shape, shown)
		}
		for events := connection.events; len(events) > 0; events = events[x11.PacketSize(events):] {
			if events[0] == x11.KindError {
				t.Errorf("making the shape %d's cursor failed with %v", shape, x11.ErrorOf(events))
			}
		}
		connection.events = connection.events[:0]
	}
	for shape, cursor := range made {
		connection.setCursor(platform.Window{}, platform.CursorRequest{Shape: shape})
		if again := connection.windows[0].shownCursor; again != cursor {
			t.Errorf("the shape %d shown again is the cursor %d, want the one made before, %d", shape, again, cursor)
		}
	}
}

// TestAHiddenCursorShowsNothingOverItsWindowAlone hides the cursor of one of
// two windows: over it the server shows the blank cursor, named "none", and
// over the other the arrow still, which XFixes' HideCursor, hiding it over
// the whole screen, would not.
func TestAHiddenCursorShowsNothingOverItsWindowAlone(t *testing.T) {
	useCursorTheme(t)
	connection, hiddenID := openShownX11Window(t)
	if err := connection.openWindow(secondWindow, testX11Window); err != nil {
		t.Fatal(err)
	}
	other := dialOtherClient(t)
	if !connection.conn.Extensions().XFixes.Present {
		t.Skip("the server has no XFixes")
	}
	// The second window is moved off the first, which it covers.
	e := other.Begin(opcodeConfigureWindow, 0)
	e.Uint32(connection.windows[1].id)
	e.Uint16(1) // x
	e.Pad(2)
	e.Uint32(400)
	if _, err := other.Send(); err != nil {
		t.Fatal(err)
	}

	connection.setCursor(platform.Window{}, platform.CursorRequest{Shape: platform.CursorShapeText, Hidden: true})

	if name := readCursorName(t, connection.conn, connection.windows[0].shownCursor); name != x11BlankCursorName {
		t.Errorf("the hidden window's cursor is named %q, want %q", name, x11BlankCursorName)
	}
	isBlank := func(shown shownCursorImage) bool { return shown == shownCursorImage{width: 1, height: 1} }
	if shown := readShownCursorImage(t, other, hiddenID, isBlank); !isBlank(shown) {
		t.Errorf("over the hidden window the server shows %+v, want nothing", shown)
	}
	if shown := readShownCursorImage(t, other, connection.windows[1].id, func(shown shownCursorImage) bool { return !isBlank(shown) }); isBlank(shown) {
		t.Errorf("over the other window the server shows %+v, want the arrow", shown)
	}
	connection.setCursor(platform.Window{}, platform.CursorRequest{Shape: platform.CursorShapeText})
	if name := readCursorName(t, connection.conn, connection.windows[0].shownCursor); name != "text" {
		t.Errorf("the window shown again shows the cursor named %q, want text", name)
	}
}

// TestAConfinedCursorIsGrabbedWhileItsWindowHasTheFocusAndAskedAgainWhileRefused
// confines the cursor: it is held while the window has the focus alone, as
// another client's grab refused tells, and a grab the server refuses,
// another client holding the pointer, is asked again until it takes.
func TestAConfinedCursorIsGrabbedWhileItsWindowHasTheFocusAndAskedAgainWhileRefused(t *testing.T) {
	connection, id := openShownX11Window(t)
	other := dialOtherClient(t)
	confined := func() bool { return connection.effectiveCursorMode(platform.Window{}) == platform.CursorModeConfined }

	connection.setCursor(platform.Window{}, platform.CursorRequest{Mode: platform.CursorModeConfined})
	connection.read()
	connection.holdCursor()
	if confined() || connection.cursor.grabbing != 0 {
		t.Fatal("a window without the focus grabbed the pointer")
	}

	connection.windows[0].focused = true
	pumpCursorUntil(t, connection, confined)
	if status := grabStatus(t, other, id); status == x11.GrabSuccess {
		t.Error("another client grabbed the pointer the confined window holds")
	}

	connection.windows[0].focused = false
	connection.holdCursor()
	if confined() {
		t.Error("the window that lost the focus reads Confined")
	}
	if err := connection.conn.Roundtrip(); err != nil {
		t.Fatal(err)
	}
	if status := grabStatus(t, other, id); status != x11.GrabSuccess {
		t.Fatalf("another client's grab after the focus was lost answered %d, want success", status)
	}
	connection.windows[0].focused = true
	connection.holdCursor()
	for range 3 {
		// The grab refused is answered by the round trip, and asked again.
		if err := connection.conn.Roundtrip(); err != nil {
			t.Fatal(err)
		}
		asked := connection.cursor.grabbing
		connection.read()
		connection.holdCursor()
		if asked == 0 || connection.cursor.grabbing == 0 {
			t.Fatal("the grab refused was not asked again")
		}
	}
	if confined() {
		t.Error("the window reads Confined while another client holds the pointer")
	}
	if err := other.UngrabPointer(); err != nil {
		t.Fatal(err)
	}
	if err := other.Sync(); err != nil {
		t.Fatal(err)
	}
	pumpCursorUntil(t, connection, confined)
}

// TestALockedCursorMovesByTheMousesRawMotionAndIsPutBackAsTheLockEnds locks
// the cursor of a window with the focus: it shows the blank cursor, the
// mouse's raw motion, made by XTEST, and one fed as the server sends it, are
// reported as the window's moves by it alone, and as the lock ends the
// pointer is put back where it was as the lock came in force, its raw
// motion no longer reported.
func TestALockedCursorMovesByTheMousesRawMotionAndIsPutBackAsTheLockEnds(t *testing.T) {
	useCursorTheme(t)
	connection, id := openShownX11Window(t)
	other := dialOtherClient(t)
	if !connection.conn.Extensions().XInput.Present || !other.Extensions().XTest.Present {
		t.Skip("the server has no XInput 2 or no XTEST")
	}
	if err := other.WarpPointer(id, 40, 30); err != nil {
		t.Fatal(err)
	}
	if err := other.Sync(); err != nil {
		t.Fatal(err)
	}
	connection.windows[0].focused = true
	locked := func() bool {
		return connection.effectiveCursorMode(platform.Window{}) == platform.CursorModeLocked && connection.cursor.lockPlaced
	}

	connection.setCursor(platform.Window{}, platform.CursorRequest{Shape: platform.CursorShapeText, Mode: platform.CursorModeLocked})
	pumpCursorUntil(t, connection, locked)
	if name := readCursorName(t, connection.conn, connection.windows[0].shownCursor); name != x11BlankCursorName {
		t.Errorf("the locked window shows the cursor named %q, want %q", name, x11BlankCursorName)
	}
	connection.inputChanges = connection.inputChanges[:0]

	e := other.Begin(other.Extensions().XTest.Opcode, xtestFakeInput)
	e.Uint8(xtestMotionNotify)
	e.Uint8(1) // relative
	e.Pad(2)
	e.Uint32(0) // now
	e.Uint32(0) // the root
	e.Pad(8)
	e.Uint16(7)
	e.Uint16(5)
	e.Pad(8)
	if _, err := other.Send(); err != nil {
		t.Fatal(err)
	}
	if err := other.Sync(); err != nil {
		t.Fatal(err)
	}
	pumpCursorUntil(t, connection, func() bool { return len(connection.inputChanges) > 0 })
	if moved := connection.inputChanges[0]; moved.Kind != input.ChangePointerMove || moved.PointerDelta.X <= 0 || moved.PointerDelta.Y <= 0 || moved.Position != (platform.Point{}) {
		t.Errorf("XTEST's move by 7, 5 reported %+v, want a pointer move by the motion alone", moved)
	}
	connection.inputChanges = connection.inputChanges[:0]

	var packet [x11RawMotionSize]byte
	makeX11RawMotion(packet[:], connection.conn.Extensions().XInput.Opcode, x11VirtualCorePointer, 3, -4.5)
	connection.receive(packet[:])
	connection.read()
	want := []input.Change{{Kind: input.ChangePointerMove, PointerDelta: platform.Point{X: 3, Y: -4.5}}}
	if !slices.Equal(connection.inputChanges, want) {
		t.Errorf("the raw motion fed reported %+v, want %+v", connection.inputChanges, want)
	}

	connection.setCursor(platform.Window{}, platform.CursorRequest{Shape: platform.CursorShapeText, Mode: platform.CursorModeConfined})
	if err := connection.conn.Roundtrip(); err != nil {
		t.Fatal(err)
	}
	if x, y := readPointer(t, other, id); x != 40 || y != 30 {
		t.Errorf("the pointer is at %d, %d as the lock ended, want back at 40, 30", x, y)
	}
	if name := readCursorName(t, connection.conn, connection.windows[0].shownCursor); name != "text" {
		t.Errorf("the window confined after its lock shows the cursor named %q, want text", name)
	}
	connection.inputChanges = connection.inputChanges[:0]
	connection.receive(packet[:])
	connection.read()
	if len(connection.inputChanges) != 0 {
		t.Errorf("the raw motion after the lock ended reported %+v, want nothing", connection.inputChanges)
	}
}

// TestARawMotionOfAPointerThatTellsWhereItIsMovesNoLockedWindow locks the
// cursor, then feeds the raw motion of a master pointer the server told
// reports where it is, as a tablet: no move is reported.
func TestARawMotionOfAPointerThatTellsWhereItIsMovesNoLockedWindow(t *testing.T) {
	connection, _ := openShownX11Window(t)
	if !connection.conn.Extensions().XInput.Present {
		t.Skip("the server has no XInput 2")
	}
	connection.windows[0].focused = true
	connection.setCursor(platform.Window{}, platform.CursorRequest{Mode: platform.CursorModeLocked})
	pumpCursorUntil(t, connection, func() bool { return connection.cursor.lockPlaced })
	connection.cursor.absolutePointers = append(connection.cursor.absolutePointers, 7)
	connection.inputChanges = connection.inputChanges[:0]

	var packet [x11RawMotionSize]byte
	makeX11RawMotion(packet[:], connection.conn.Extensions().XInput.Opcode, 7, 300, 200)
	connection.receive(packet[:])
	connection.read()

	// The server may tell the window crossings meanwhile, as the last test's connection,
	// whose grab held the pointer over the same place, goes: the raw motion's would be a
	// move.
	if slices.ContainsFunc(connection.inputChanges, func(change input.Change) bool { return change.Kind == input.ChangePointerMove }) {
		t.Errorf("the tablet's raw motion reported %+v, want no move", connection.inputChanges)
	}
}

// TestTheCursorIsWarpedWhereAskedAndItsMotionKnownToDrop warps the pointer
// into the window: the server puts it there, and the motion to there is
// the warp's, dropped once.
func TestTheCursorIsWarpedWhereAskedAndItsMotionKnownToDrop(t *testing.T) {
	connection, id := openShownX11Window(t)
	other := dialOtherClient(t)

	if err := connection.setCursorPosition(platform.Window{}, platform.Point{X: 10, Y: 20}); err != nil {
		t.Fatal(err)
	}
	if err := connection.conn.Roundtrip(); err != nil {
		t.Fatal(err)
	}

	if x, y := readPointer(t, other, id); x != 10 || y != 20 {
		t.Errorf("the pointer is at %d, %d, want 10, 20", x, y)
	}
	if !connection.dropsWarpMotion(id, 10.2, 19.8) {
		t.Error("the warp's motion is not dropped")
	}
	if connection.dropsWarpMotion(id, 10, 20) {
		t.Error("a motion after the warp's is dropped")
	}
	if err := connection.setCursorPosition(secondWindow, platform.Point{}); err == nil {
		t.Error("a warp in a window not open answered nil")
	}
}

// TestShowingCursorsMadeAndALockedPointersMotionAllocateNothing changes a
// window's cursor between shapes already made and hidden, and pumps a
// locked window through raw motion fed: once warm, none of it allocates.
func TestShowingCursorsMadeAndALockedPointersMotionAllocateNothing(t *testing.T) {
	useCursorTheme(t)
	connection, _ := openShownX11Window(t)
	if !connection.conn.Extensions().XInput.Present {
		t.Skip("the server has no XInput 2")
	}
	show := func() {
		for shape := platform.CursorShapeDefault; shape <= platform.CursorShapeWait; shape++ {
			connection.setCursor(platform.Window{}, platform.CursorRequest{Shape: shape, Hidden: shape%2 == 1})
		}
		connection.read()
		connection.holdCursor()
	}
	show()
	if allocations := testing.AllocsPerRun(20, show); allocations != 0 {
		t.Errorf("showing cursors made allocated %v times, want none", allocations)
	}

	connection.windows[0].focused = true
	connection.setCursor(platform.Window{}, platform.CursorRequest{Mode: platform.CursorModeLocked})
	pumpCursorUntil(t, connection, func() bool { return connection.cursor.lockPlaced })
	var packet [x11RawMotionSize]byte
	makeX11RawMotion(packet[:], connection.conn.Extensions().XInput.Opcode, x11VirtualCorePointer, 1, 2)
	const burst = 16
	pump := func() {
		for range burst {
			connection.receive(packet[:])
		}
		connection.read()
		connection.holdCursor()
		// The crossing the server sends as the window shown comes under the
		// pointer is reported beside them.
		moves := 0
		for _, change := range connection.inputChanges {
			if change.Kind == input.ChangePointerMove {
				moves++
			}
		}
		if moves != burst {
			t.Fatalf("the pump reported %+v, want the %d moves", connection.inputChanges, burst)
		}
		connection.inputChanges = connection.inputChanges[:0]
	}
	pump()
	if allocations := testing.AllocsPerRun(20, pump); allocations != 0 {
		t.Errorf("a pump through %d raw motions allocated %v times, want none", burst, allocations)
	}
}
