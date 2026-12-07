//go:build linux && (amd64 || arm64)

package platformnative

import (
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// firstConstraint is the constraint the tests' connection holds of the
// first window's pointer, holding no compositor: a proxy no request is sent
// to.
const firstConstraint wayland.Proxy = 0x30

// relativeArguments holds the arguments of the relative pointer's motion a
// test sends.
var relativeArguments [6]uint64

// newConstrainedConnection answers newPointerConnection's connection, with
// the pointer in the first window at 10, 20, which a constraint of mode
// holds, not yet in force, and its changes taken.
func newConstrainedConnection(t *testing.T, mode platform.CursorMode) *waylandConnection {
	t.Helper()
	c := newPointerConnection(t)
	first := &c.windows[0]
	first.cursor.Mode = mode
	first.constraint = firstConstraint
	first.constrained = mode
	sendPointer(c, wayland.PointerEnter, 0, uint64(firstSurface), fixed(10), fixed(20))
	takeKeyboardChanges(c)
	return c
}

// sendConstraint feeds the dispatcher the first window's constraint taking
// effect, its locked or confined, or leaving it, its unlocked or
// unconfined, of iface, as libwayland calls it as the compositor sends it,
// and decodes it.
func sendConstraint(c *waylandConnection, iface wayland.Interface, inForce bool) {
	opcode := uint32(wayland.ConstraintDeactivated)
	if inForce {
		opcode = wayland.ConstraintActivated
	}
	wayland.Dispatch(makeWaylandTag(waylandConstraintTag, 1), uintptr(firstConstraint), uintptr(opcode), iface.Event(opcode), uintptr(unsafe.Pointer(&relativeArguments)))
	c.decode()
}

// sendRelativeMotion feeds the dispatcher the relative pointer's motion by
// delta, accelerated to accelerated, and decodes it.
func sendRelativeMotion(c *waylandConnection, accelerated, delta platform.Point) {
	relativeArguments = [6]uint64{0, 0, fixed(accelerated.X), fixed(accelerated.Y), fixed(delta.X), fixed(delta.Y)}
	wayland.Dispatch(waylandRelativePointerTag, 0, wayland.RelativePointerMotion, wayland.RelativePointerInterface.Event(wayland.RelativePointerMotion), uintptr(unsafe.Pointer(&relativeArguments)))
	c.decode()
}

func TestTheCursorShownIsTheOneAskedOfTheWindowThePointerEntered(t *testing.T) {
	c := newPointerConnection(t)
	c.setCursor(firstWindow, platform.CursorRequest{Shape: platform.CursorShapeText})
	c.setCursor(secondWindow, platform.CursorRequest{Shape: platform.CursorShapeWait, Hidden: true})
	check := func(after string, want waylandShownCursor) {
		t.Helper()
		if c.cursor.shown != want {
			t.Errorf("%s the pointer was given %+v, want %+v", after, c.cursor.shown, want)
		}
	}

	sendPointer(c, wayland.PointerEnter, 0, uint64(firstSurface), fixed(1), fixed(2))
	check("entering the first window", waylandShownCursor{shape: platform.CursorShapeText, visible: true})
	sendPointer(c, wayland.PointerEnter, 0, uint64(secondSurface), fixed(1), fixed(2))
	check("entering the second window", waylandShownCursor{shape: platform.CursorShapeWait})
	c.setCursor(firstWindow, platform.CursorRequest{Shape: platform.CursorShapeMove})
	check("the first window's change with the pointer in the second", waylandShownCursor{shape: platform.CursorShapeWait})
	c.setCursor(secondWindow, platform.CursorRequest{Shape: platform.CursorShapePointer})
	check("the second window's change with the pointer in it", waylandShownCursor{shape: platform.CursorShapePointer, visible: true})
}

func TestAConstraintsEffectIsTheModeInForceAndALockHidesTheCursor(t *testing.T) {
	for _, constraint := range []struct {
		mode  platform.CursorMode
		iface wayland.Interface
	}{
		{platform.CursorModeConfined, wayland.ConfinedPointerInterface},
		{platform.CursorModeLocked, wayland.LockedPointerInterface},
	} {
		c := newConstrainedConnection(t, constraint.mode)
		check := func(after string, want platform.CursorMode, visible bool) {
			t.Helper()
			if got := c.effectiveCursorMode(firstWindow); got != want {
				t.Errorf("mode %d: %s the mode in force is %d, want %d", constraint.mode, after, got, want)
			}
			if c.cursor.shown.visible != visible {
				t.Errorf("mode %d: %s the cursor is visible %v, want %v", constraint.mode, after, c.cursor.shown.visible, visible)
			}
		}

		check("before the compositor told a thing", platform.CursorModeNormal, true)
		sendConstraint(c, constraint.iface, true)
		check("as the constraint took effect", constraint.mode, constraint.mode != platform.CursorModeLocked)
		sendConstraint(c, constraint.iface, false)
		check("as the constraint left effect", platform.CursorModeNormal, true)
		c.windows[0].constraint = 0x40
		sendConstraint(c, constraint.iface, true)
		check("as a constraint destroyed since took effect", platform.CursorModeNormal, true)
	}
}

func TestALockedPointersMovesAreItsUnacceleratedMotionWithThePointerKeptInPlace(t *testing.T) {
	c := newConstrainedConnection(t, platform.CursorModeLocked)
	sendRelativeMotion(c, platform.Point{X: 6, Y: -8}, platform.Point{X: 3, Y: -4})
	sendPointer(c, wayland.PointerMotion, 0, fixed(11), fixed(21))
	sendPointer(c, wayland.PointerFrame)
	unlocked := []input.Change{{Kind: input.ChangePointerMove, Window: firstWindow, Position: platform.Point{X: 11, Y: 21}, PointerDelta: platform.Point{X: 1, Y: 1}}}
	checkChanges(t, c, "a relative motion and a motion with the lock out of force", unlocked...)

	sendConstraint(c, wayland.LockedPointerInterface, true)
	sendRelativeMotion(c, platform.Point{X: 6, Y: -8}, platform.Point{X: 3, Y: -4.5})
	sendPointer(c, wayland.PointerMotion, 0, fixed(30), fixed(40))
	sendPointer(c, wayland.PointerFrame)

	checkChanges(t, c, "a relative motion and a motion with the lock in force",
		input.Change{Kind: input.ChangePointerMove, Window: firstWindow, Position: platform.Point{X: 11, Y: 21}, PointerDelta: platform.Point{X: 3, Y: -4.5}})
}

func TestTheMotionAWaylandWarpMakesIsDropped(t *testing.T) {
	c := newPointerConnection(t)
	sendPointer(c, wayland.PointerEnter, 0, uint64(firstSurface), fixed(10), fixed(20))
	takeKeyboardChanges(c)
	c.pointer.warped = true
	c.pointer.warp = platform.Point{X: 50, Y: 60}

	sendPointer(c, wayland.PointerMotion, 0, fixed(50), fixed(60))
	sendPointer(c, wayland.PointerMotion, 0, fixed(52), fixed(63))
	c.pointer.warped = true
	c.pointer.warp = platform.Point{X: 5, Y: 6}
	sendPointer(c, wayland.PointerMotion, 0, fixed(54), fixed(66))

	checkChanges(t, c, "the warp's motion, a motion after it, and a motion elsewhere than another warp",
		input.Change{Kind: input.ChangePointerMove, Window: firstWindow, Position: platform.Point{X: 52, Y: 63}, PointerDelta: platform.Point{X: 2, Y: 3}},
		input.Change{Kind: input.ChangePointerMove, Window: firstWindow, Position: platform.Point{X: 54, Y: 66}, PointerDelta: platform.Point{X: 2, Y: 3}})
}

func TestAWarpWithoutAPointerIsRefused(t *testing.T) {
	c := newPointerConnection(t)
	if err := c.warpCursor(firstWindow, platform.Point{X: 1, Y: 2}); err != errWaylandWarpNoPointer {
		t.Errorf("a warp with no pointer answered %v, want %v", err, errWaylandWarpNoPointer)
	}
	var closed platform.Window
	if err := c.warpCursor(closed, platform.Point{}); err != errWaylandWarpNotOpen {
		t.Errorf("a warp in a window not open answered %v, want %v", err, errWaylandWarpNotOpen)
	}
}

// TestALockedPointersMovesAllocateNothing gates the driver's making of a
// locked pointer's moves, the relative pointer's motion and the motion it
// drops, and their decoding, at zero allocations once warm. It skips where
// libwayland does not load.
func TestALockedPointersMovesAllocateNothing(t *testing.T) {
	p := NewPlugin()
	c := &p.native.wayland
	if err := wayland.Load(); err != nil {
		t.Skip(err)
	}
	c.windows = []waylandWindow{{window: firstWindow, id: 1, surface: firstSurface, constraint: firstConstraint, constrained: platform.CursorModeLocked, held: platform.CursorModeLocked}}
	c.cursor.relativeManager = 0x50
	MakeWaylandCross(p, firstWindow, true)
	source := waylandInput{plugin: p}
	changes := make([]input.Change, 0, 16)
	cycle := func() {
		MakeWaylandMotion(p, firstWindow, platform.Point{X: 30, Y: 40}, platform.Point{X: 2, Y: -1})
		c.decode()
		changes = source.AppendChanges(changes[:0])
	}
	for range 8 {
		cycle()
	}

	allocations := testing.AllocsPerRun(100, cycle)

	if len(changes) != 1 || changes[0].PointerDelta != (platform.Point{X: 2, Y: -1}) {
		t.Errorf("a locked move reported %v, want one move by 2, -1", changes)
	}
	if allocations != 0 {
		t.Errorf("making and decoding a locked move allocated %v times once warm, want none", allocations)
	}
}

// TestEveryShapeHasACursorInTheSystemsTheme loads the cursor theme the
// plugin draws cursors from where the compositor offers no cursor-shape-v1,
// and finds an image for each of platform's shapes, its own or the default
// cursor's, logging the shapes the theme draws as the default. It skips
// where the compositor offers cursor-shape-v1 or libwayland-cursor is
// missing.
func TestEveryShapeHasACursorInTheSystemsTheme(t *testing.T) {
	skipWithoutWayland(t)
	var connection waylandConnection
	if err := connection.connect(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(connection.disconnect)
	if connection.cursor.surface == 0 {
		t.Skip("the compositor offers cursor-shape-v1, or libwayland-cursor did not load")
	}
	theme := connection.cursor.findTheme(connection.cursor.themeSize)
	if theme == 0 {
		t.Fatal("the system's cursor theme did not load")
	}
	defaultImage, _ := findCursorImage(theme, platform.CursorShapeDefault)
	for shape := platform.CursorShapeDefault; int(shape) < len(waylandCursorNames); shape++ {
		image, found := findCursorImage(theme, shape)
		if !found || image.Width <= 0 || image.Height <= 0 {
			t.Errorf("the theme has no image of the shape %d, %v, nor of the default cursor", shape, waylandCursorNames[shape])
		}
		if shape != platform.CursorShapeDefault && image == defaultImage {
			t.Logf("the theme draws the shape %d, %v, as the default cursor", shape, waylandCursorNames[shape])
		}
	}
	if err := connection.display.Roundtrip(); err != nil {
		t.Errorf("loading the theme broke the connection: %v", err)
	}
}

// TestTheCursorIsShownHeldAndMovedWithoutAProtocolError gives the
// compositor's pointer every shape over a window shown, hidden, then
// confines, locks and frees it, warps it free and confined, and hides and
// shows the window locked, with a round trip after each, which a protocol
// error fails: the pointer's enter is fed to the dispatcher, as no client
// can move the pointer. It skips where the compositor offers no pointer, as
// weston's headless backend.
func TestTheCursorIsShownHeldAndMovedWithoutAProtocolError(t *testing.T) {
	skipWithoutWayland(t)
	var connection waylandConnection
	if err := connection.connect(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(connection.disconnect)
	if connection.pointer.proxy == 0 {
		t.Skip("the compositor offers no pointer")
	}
	cursor := &connection.cursor
	t.Logf("the compositor offers cursor-shape-v1 %v, pointer-constraints %v, relative-pointer %v and pointer-warp %v", cursor.shapeManager != 0, cursor.constraints != 0, cursor.relativeManager != 0, cursor.warp != 0)
	var window platform.Window
	entry := platform.WindowEntry{Title: "platformnative test", Size: platform.Size{Width: 320, Height: 240}}
	if err := connection.openWindow(window, entry); err != nil {
		t.Fatal(err)
	}
	roundtrip := func(after string) {
		t.Helper()
		if err := connection.display.Roundtrip(); err != nil {
			t.Fatalf("%s the connection broke: %v", after, err)
		}
		connection.decode()
	}
	pointerArguments = [4]uint64{0, uint64(connection.windows[0].surface), fixed(10), fixed(20)}
	wayland.Dispatch(waylandPointerTag, uintptr(connection.pointer.proxy), wayland.PointerEnter, wayland.PointerInterface.Event(wayland.PointerEnter), uintptr(unsafe.Pointer(&pointerArguments)))
	connection.decode()

	for shape := platform.CursorShapeDefault; int(shape) < len(waylandCursorShapes); shape++ {
		connection.setCursor(window, platform.CursorRequest{Shape: shape, Hidden: shape%3 == 2})
		roundtrip("giving the pointer a shape")
	}
	for _, mode := range []platform.CursorMode{platform.CursorModeConfined, platform.CursorModeLocked, platform.CursorModeConfined, platform.CursorModeNormal} {
		connection.setCursor(window, platform.CursorRequest{Mode: mode})
		roundtrip("constraining the pointer")
		if connection.cursor.constraints != 0 && (connection.windows[0].constraint != 0) != (mode != platform.CursorModeNormal) {
			t.Errorf("the mode %d left the window's constraint %v", mode, connection.windows[0].constraint)
		}
	}
	if err := connection.warpCursor(window, platform.Point{X: 30, Y: 40}); err != nil {
		t.Log(err)
	}
	roundtrip("warping the pointer")
	connection.setCursor(window, platform.CursorRequest{Mode: platform.CursorModeConfined})
	roundtrip("confining the pointer after a warp")
	if err := connection.warpCursor(window, platform.Point{X: 30, Y: 40}); err != nil {
		t.Log(err)
	}
	roundtrip("warping the pointer confined")
	connection.setCursor(window, platform.CursorRequest{Mode: platform.CursorModeLocked})
	if err := connection.changeWindow(window, entry, platform.WindowEntry{Title: entry.Title, Size: entry.Size, Hidden: true}); err != nil {
		t.Fatal(err)
	}
	roundtrip("hiding the window locked")
	if err := connection.changeWindow(window, platform.WindowEntry{Title: entry.Title, Size: entry.Size, Hidden: true}, entry); err != nil {
		t.Fatal(err)
	}
	roundtrip("showing the window locked")
	if connection.cursor.constraints != 0 && connection.windows[0].constrained != platform.CursorModeLocked {
		t.Errorf("the window shown again is constrained for the mode %d, want Locked", connection.windows[0].constrained)
	}
}
