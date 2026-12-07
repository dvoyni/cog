//go:build linux && (amd64 || arm64)

package platformnative

import (
	"os"
	"os/exec"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
	"github.com/dvoyni/cog/plugins/platformnative/internal/xvfb"
)

// The modes of a crossing a grab makes: taking the pointer, and giving it
// back.
const (
	x11NotifyGrab   = 1
	x11NotifyUngrab = 2
)

// The core events of buttons XTEST's FakeInput makes the server's devices
// send, beside its motion, xtestMotionNotify.
const (
	xtestButtonPress   = 4
	xtestButtonRelease = 5
)

// openX11PointerWindow connects p, a new plugin, to the X server as its
// start on X11 does, disconnected as the test ends, and opens firstWindow
// in it, hidden, skipping where DISPLAY is not set. It answers p, with no
// window change left to report, and its input collected, as input does.
func openX11PointerWindow(t *testing.T) *Plugin {
	t.Helper()
	if os.Getenv("DISPLAY") == "" {
		t.Skip("DISPLAY is not set")
	}
	if err := SettleX11WindowManager(); err != nil {
		t.Fatal(err)
	}
	p := NewPlugin()
	connection := &p.native.x11
	if err := connection.connect(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(connection.disconnect)
	hidden := testX11Window
	hidden.Hidden = true
	if err := connection.openWindow(firstWindow, hidden); err != nil {
		t.Fatal(err)
	}
	connection.changes = connection.changes[:0]
	connection.inputCollected = true
	return p
}

// x11Enter is the change of the pointer entering firstWindow at position.
func x11Enter(position platform.Point) input.Change {
	return input.Change{Kind: input.ChangePointerEnter, Window: firstWindow, Position: position}
}

// x11Scroll is the change of a scroll by lines over firstWindow at
// position, with no modifier in force.
func x11Scroll(lines, position platform.Point) input.Change {
	return input.Change{Kind: input.ChangeScroll, Window: firstWindow, ScrollDelta: lines, ScrollLines: true, Position: position}
}

// TestAScrollTheServerEmulatesFromAnotherIsDropped turns a touchpad, whose
// scroll valuators the server also sends as a wheel's buttons, marked
// emulated, then a mouse's wheel, whose button the server also sends as the
// scroll valuators' motion, marked emulated, then the touchpad again: each
// turn scrolls once, and the touchpad's second from where the emulated
// motion left its valuator.
func TestAScrollTheServerEmulatesFromAnotherIsDropped(t *testing.T) {
	p := openX11PointerWindow(t)
	position := platform.Point{X: 10, Y: 20}

	MakeX11Wheel(p, firstWindow, platform.Point{Y: 1}, position)
	feedX11DeviceEvent(p, 0, x11.XIButtonPress, x11ButtonWheelDown, x11.XIPointerEmulated, false, false)
	feedX11DeviceEvent(p, 0, x11.XIButtonRelease, x11ButtonWheelDown, x11.XIPointerEmulated, false, false)
	feedX11DeviceEvent(p, 0, x11.XIButtonPress, x11ButtonWheelUp, 0, false, false)
	madeX11Pointer.vertical -= madeX11ScrollIncrement
	feedX11DeviceEvent(p, 0, x11.XIMotion, 0, x11.XIPointerEmulated, false, true)
	feedX11DeviceEvent(p, 0, x11.XIButtonRelease, x11ButtonWheelUp, 0, false, false)
	MakeX11Wheel(p, firstWindow, platform.Point{Y: 0.5}, position)

	want := []input.Change{x11Enter(position), x11Scroll(platform.Point{Y: 1}, position), x11Scroll(platform.Point{Y: -1}, position), x11Scroll(platform.Point{Y: 0.5}, position)}
	if changes := takeInput(&p.native.x11); !slices.Equal(changes, want) {
		t.Errorf("the turns reported %+v, want %+v", changes, want)
	}
}

// TestAScrollValuatorsFirstValueInAWindowEnteredScrollsNothing turns the
// touchpad in the window, leaves it, turns it ten lines over another
// client's window, and enters again: the first value the valuator carries
// after the enter only sets where the next scrolls from.
func TestAScrollValuatorsFirstValueInAWindowEnteredScrollsNothing(t *testing.T) {
	p := openX11PointerWindow(t)

	MakeX11Wheel(p, firstWindow, platform.Point{Y: 1}, platform.Point{})
	MakeX11Cross(p, firstWindow, false)
	madeX11Pointer.vertical += 10 * madeX11ScrollIncrement
	MakeX11Cross(p, firstWindow, true)
	feedX11DeviceEvent(p, 0, x11.XIMotion, 0, 0, false, true)
	madeX11Pointer.vertical += madeX11ScrollIncrement
	feedX11DeviceEvent(p, 0, x11.XIMotion, 0, 0, false, true)

	want := []input.Change{
		x11Enter(platform.Point{}), x11Scroll(platform.Point{Y: 1}, platform.Point{}),
		{Kind: input.ChangePointerLeave, Window: firstWindow},
		x11Enter(platform.Point{}), x11Scroll(platform.Point{Y: 1}, platform.Point{}),
	}
	if changes := takeInput(&p.native.x11); !slices.Equal(changes, want) {
		t.Errorf("the turns reported %+v, want %+v", changes, want)
	}
}

// TestACrossingAGrabMakesIsDropped has a grab take the pointer from the
// window it entered, and give it back: neither crossing is the pointer's.
func TestACrossingAGrabMakesIsDropped(t *testing.T) {
	p := openX11PointerWindow(t)
	id := p.native.x11.windows[0].id

	MakeX11Cross(p, firstWindow, true)
	feedX11Crossing(p, id, x11.XILeave, x11NotifyGrab, [2]uint32{})
	feedX11Crossing(p, id, x11.XIEnter, x11NotifyUngrab, [2]uint32{})
	MakeX11Cross(p, firstWindow, false)

	want := []input.Change{x11Enter(platform.Point{}), {Kind: input.ChangePointerLeave, Window: firstWindow}}
	if changes := takeInput(&p.native.x11); !slices.Equal(changes, want) {
		t.Errorf("the crossings reported %+v, want %+v", changes, want)
	}
}

// TestTheMotionAWarpMakesIsDropped warps the pointer in the window it
// entered, and feeds the motion the server sends of the warp, then a move
// of a pixel: the warp's motion reports nothing, and the move is from where
// the warp put the pointer.
func TestTheMotionAWarpMakesIsDropped(t *testing.T) {
	p := openX11PointerWindow(t)

	MakeX11Cross(p, firstWindow, true)
	if err := p.native.x11.setCursorPosition(firstWindow, platform.Point{X: 50, Y: 60}); err != nil {
		t.Fatal(err)
	}
	MakeX11Motion(p, firstWindow, platform.Point{X: 50, Y: 60})
	MakeX11Motion(p, firstWindow, platform.Point{X: 51, Y: 60})

	want := []input.Change{
		x11Enter(platform.Point{}),
		{Kind: input.ChangePointerMove, Window: firstWindow, Position: platform.Point{X: 51, Y: 60}, PointerDelta: platform.Point{X: 1}},
	}
	if changes := takeInput(&p.native.x11); !slices.Equal(changes, want) {
		t.Errorf("the warp and the move reported %+v, want %+v", changes, want)
	}
}

// TestTheServersPointerIsReportedOnAnXServerOfItsOwn has XTEST move the
// server's pointer into a shown window, click its right button and turn
// its wheel down a notch, as a user does, on an X server of the test's own,
// where no window of another test's covers it: the plugin reports the
// enter, the click where it was and the scroll by a line, from the XInput 2
// events the server sends. It runs again in a process of its own on Xvfb,
// skipping where there is none, and skips where the server has no XTEST.
func TestTheServersPointerIsReportedOnAnXServerOfItsOwn(t *testing.T) {
	if os.Getenv(ownXServerVariable) == "" {
		display := xvfb.Start(t)
		test := exec.Command(os.Args[0], "-test.run=^TestTheServersPointerIsReportedOnAnXServerOfItsOwn$", "-test.count=1", "-test.v")
		environment := slices.DeleteFunc(os.Environ(), func(variable string) bool { return strings.HasPrefix(variable, "WAYLAND_DISPLAY=") })
		test.Env = append(environment, "DISPLAY="+display, ownXServerVariable+"=1")
		output, err := test.CombinedOutput()
		switch {
		case err != nil:
			t.Errorf("the test on an X server of its own failed: %v\n%s", err, output)
		case strings.Contains(string(output), "--- SKIP"):
			t.Skipf("the test on an X server of its own skipped:\n%s", output)
		case !strings.Contains(string(output), "--- PASS: TestTheServersPointerIsReportedOnAnXServerOfItsOwn"):
			t.Errorf("the process on an X server of its own ran no test:\n%s", output)
		}
		return
	}
	// Shown, as no window manager runs on the server, the window sits at the
	// root's origin.
	connection, _ := openX11WindowAs(t, testX11Window)
	connection.inputCollected = true
	other := dialOtherClient(t)
	if !other.Extensions().XTest.Present {
		t.Skip("the X server has no XTEST")
	}
	for _, made := range [...]struct{ kind, detail uint8 }{
		{xtestMotionNotify, 0},
		{xtestButtonPress, 3}, {xtestButtonRelease, 3},
		{xtestButtonPress, x11ButtonWheelDown}, {xtestButtonRelease, x11ButtonWheelDown},
	} {
		e := other.Begin(other.Extensions().XTest.Opcode, xtestFakeInput)
		e.Uint8(made.kind)
		e.Uint8(made.detail) // a motion's: absolute
		e.Pad(2)
		e.Uint32(0) // now
		e.Uint32(other.Setup().Screen.Root)
		e.Pad(8)
		e.Uint16(10)
		e.Uint16(20)
		e.Pad(7)
		e.Uint8(0) // the core device
		if _, err := other.Send(); err != nil {
			t.Fatal(err)
		}
	}
	if err := other.Roundtrip(); err != nil {
		t.Fatal(err)
	}

	position := platform.Point{X: 10, Y: 20}
	want := []input.Change{
		{Kind: input.ChangePointerEnter, Position: position},
		{Kind: input.ChangeKey, Key: input.KeyMouseRight, Pressed: true, Position: position},
		{Kind: input.ChangeKey, Key: input.KeyMouseRight, Position: position},
		{Kind: input.ChangeScroll, ScrollDelta: platform.Point{Y: 1}, ScrollLines: true, Position: position},
	}
	var changes []input.Change
	readUntil(t, connection, other, func() bool {
		changes = append(changes, takeInput(connection)...)
		return len(changes) >= len(want)
	})
	if !slices.Equal(changes, want) {
		t.Errorf("the pointer moved in, clicked and turned reported %+v, want %+v", changes, want)
	}
}

// TestAPumpThroughPointerEventsAllocatesNothing makes the pointer entering
// the window, moving, clicking, turning a touchpad diagonally and leaving,
// as the driver does, fed to the decoder, then reads and decodes them, once
// warm: none of it allocates.
func TestAPumpThroughPointerEventsAllocatesNothing(t *testing.T) {
	p := openX11PointerWindow(t)
	connection := &p.native.x11
	var reported int
	pump := func() {
		MakeX11Cross(p, firstWindow, true)
		MakeX11Motion(p, firstWindow, platform.Point{X: 30, Y: 40})
		MakeX11Button(p, firstWindow, input.KeyMouseLeft, true, platform.Point{X: 30, Y: 40})
		MakeX11Button(p, firstWindow, input.KeyMouseLeft, false, platform.Point{X: 31, Y: 41})
		MakeX11Wheel(p, firstWindow, platform.Point{X: 2.5, Y: -0.25}, platform.Point{X: 31, Y: 41})
		MakeX11Cross(p, firstWindow, false)
		connection.read()
		reported = len(connection.inputChanges)
		connection.inputChanges = connection.inputChanges[:0]
	}
	for range 8 {
		pump()
	}

	allocations := testing.AllocsPerRun(100, pump)

	if reported != 7 {
		t.Errorf("a burst reported %d input changes, want 7: an enter, a move, a press, a move, the release, a scroll and the leave", reported)
	}
	if allocations != 0 {
		t.Errorf("a pump through pointer events allocated %v times once warm, want none", allocations)
	}
}
