//go:build linux && (amd64 || arm64)

package platformnative

import (
	"encoding/binary"
	"os"
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// connectForTest connects c to the compositor, skipping the test where
// WAYLAND_DISPLAY is not set, and disconnects it as the test ends.
func connectForTest(t *testing.T, c *waylandConnection) {
	t.Helper()
	skipWithoutWayland(t)
	if err := c.connect(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(c.disconnect)
}

// roundtripForTest waits for the compositor to answer every request sent,
// failing the test where it answered one with a protocol error.
func roundtripForTest(t *testing.T, c *waylandConnection) {
	t.Helper()
	if err := c.display.Roundtrip(); err != nil {
		t.Fatalf("the compositor answered with a protocol error: %v", err)
	}
}

// TestAWaylandWindowIsHiddenAndShownAgainWithoutAProtocolError hides a
// window and shows it again, twice, retitled while hidden and while shown:
// the compositor takes every request, the window has its role only while
// shown, and each show waits for its first configure.
func TestAWaylandWindowIsHiddenAndShownAgainWithoutAProtocolError(t *testing.T) {
	var c waylandConnection
	connectForTest(t, &c)
	var window platform.Window
	shown := platform.WindowEntry{Title: "platformnative shown", Size: platform.Size{Width: 320, Height: 240}}
	if err := c.openWindow(window, shown); err != nil {
		t.Fatal(err)
	}
	hidden := shown
	hidden.Hidden, hidden.Title = true, "platformnative hidden"
	retitled := shown
	retitled.Title = "platformnative retitled"

	for range 2 {
		if err := c.changeWindow(window, shown, hidden); err != nil {
			t.Fatal(err)
		}
		roundtripForTest(t, &c)
		if opened := c.windows[0]; opened.toplevel != 0 || opened.xdgSurface != 0 || opened.libdecorFrame != 0 || opened.title != hidden.Title {
			t.Errorf("the hidden window has toplevel %#x, xdg_surface %#x and libdecor frame %#x, titled %q, want none, titled %q", opened.toplevel, opened.xdgSurface, opened.libdecorFrame, opened.title, hidden.Title)
		}
		if err := c.changeWindow(window, hidden, shown); err != nil {
			t.Fatal(err)
		}
		roundtripForTest(t, &c)
		if opened := c.windows[0]; opened.toplevel == 0 && opened.libdecorFrame == 0 || !opened.configured || opened.title != shown.Title {
			t.Errorf("the shown window has toplevel %#x, libdecor frame %#x, configured %v, titled %q, want a configured toplevel or frame titled %q", opened.toplevel, opened.libdecorFrame, opened.configured, opened.title, shown.Title)
		}
		if err := c.changeWindow(window, shown, retitled); err != nil {
			t.Fatal(err)
		}
		roundtripForTest(t, &c)
		if err := c.changeWindow(window, retitled, shown); err != nil {
			t.Fatal(err)
		}
	}
	c.read()

	if slices.ContainsFunc(c.changes, func(change platform.WindowChange) bool { return change.Kind == platform.WindowChangeClosed }) {
		t.Errorf("hiding and showing reported %v, want no close", c.changes)
	}
}

// lastConfiguredFullscreen answers whether the last xdg_toplevel.configure
// the dispatcher buffered, or the last libdecor frame's configure, carries
// the fullscreen state, and whether it buffered one, leaving the buffer as
// it is.
func lastConfiguredFullscreen() (fullscreen, configured bool) {
	events := wayland.Events()
	for index := len(events) - 1; index >= 0; index-- {
		switch event := &events[index]; {
		case event.Tag&0xFF == waylandToplevelTag && event.Opcode == wayland.ToplevelConfigure:
			for array := event.Bytes(2); len(array) >= 4; array = array[4:] {
				fullscreen = fullscreen || binary.NativeEndian.Uint32(array) == waylandStateFullscreen
			}
			return fullscreen, true
		case event.Tag&0xFF == waylandLibdecorFrameTag && event.Opcode == wayland.LibdecorFrameConfigure:
			return event.Uint(2)&wayland.LibdecorWindowStateFullscreen != 0, true
		}
	}
	return false, false
}

// TestAWaylandWindowAsksForFullscreenAndLeavesIt checks the toplevel's
// configures as a window is set fullscreen and taken out of it: the
// compositor answers the first with a configure carrying the fullscreen
// state, and takes the second without a protocol error, answering it, if at
// all, with a configure lacking the state. Weston answers no unset_fullscreen
// of a window that drew no frame while fullscreen, and this one draws none:
// wgpunative's test of a window leaving fullscreen draws.
func TestAWaylandWindowAsksForFullscreenAndLeavesIt(t *testing.T) {
	var c waylandConnection
	connectForTest(t, &c)
	var window platform.Window
	windowed := platform.WindowEntry{Title: "platformnative fullscreen", Size: platform.Size{Width: 320, Height: 240}}
	if err := c.openWindow(window, windowed); err != nil {
		t.Fatal(err)
	}
	fullscreen := windowed
	fullscreen.Fullscreen = true

	if err := c.changeWindow(window, windowed, fullscreen); err != nil {
		t.Fatal(err)
	}
	roundtripForTest(t, &c)
	if fullscreen, configured := lastConfiguredFullscreen(); !configured || !fullscreen {
		t.Errorf("the compositor answered the fullscreen asked with a configure %v, fullscreen %v, want one with the fullscreen state", configured, fullscreen)
	}
	c.decode()

	if err := c.changeWindow(window, fullscreen, windowed); err != nil {
		t.Fatal(err)
	}
	roundtripForTest(t, &c)
	if fullscreen, configured := lastConfiguredFullscreen(); configured && fullscreen {
		t.Error("the compositor answered the fullscreen left with a configure with the fullscreen state, want none with it")
	}
}

// TestAWaylandWindowsSizeIsReportedAsAskedUnlessFullscreen checks that a
// size asked of a hidden window is reported as the window's, at the scale
// of the outputs, 1 on a compositor that tells none other, since Wayland
// leaves a window's size to the client, that one asked while the window is
// fullscreen is kept, and that it is reported as the window leaves
// fullscreen.
func TestAWaylandWindowsSizeIsReportedAsAskedUnlessFullscreen(t *testing.T) {
	var c waylandConnection
	connectForTest(t, &c)
	var window platform.Window
	small := platform.WindowEntry{Size: platform.Size{Width: 320, Height: 240}, Hidden: true}
	if err := c.openWindow(window, small); err != nil {
		t.Fatal(err)
	}
	c.changes = c.changes[:0]
	large := small
	large.Size = platform.Size{Width: 400, Height: 300}
	fullscreen := large
	fullscreen.Fullscreen = true
	fullscreenSmall := fullscreen
	fullscreenSmall.Size = small.Size
	zero := small
	zero.Size = platform.Size{}

	for _, step := range []struct {
		previous, next platform.WindowEntry
		want           []platform.WindowChange
	}{
		{small, large, []platform.WindowChange{{Kind: platform.WindowChangeResize, Window: window, Size: large.Size, FramebufferSize: large.Size, Scale: 1}}},
		{large, fullscreen, nil},
		{fullscreen, fullscreenSmall, nil},
		{fullscreenSmall, small, []platform.WindowChange{{Kind: platform.WindowChangeResize, Window: window, Size: small.Size, FramebufferSize: small.Size, Scale: 1}}},
		{small, zero, nil},
	} {
		if err := c.changeWindow(window, step.previous, step.next); err != nil {
			t.Fatal(err)
		}
		if !slices.Equal(c.changes, step.want) {
			t.Errorf("changing %+v to %+v reported %v, want %v", step.previous, step.next, c.changes, step.want)
		}
		c.changes = c.changes[:0]
	}
}

// TestTheActivationTokenGivenTheProcessIsTakenAtTheFirstShow checks that
// XDG_ACTIVATION_TOKEN is taken out of the environment as the first window
// is shown, as xdg-activation asks, whether or not the compositor offers
// xdg-activation to use it with.
func TestTheActivationTokenGivenTheProcessIsTakenAtTheFirstShow(t *testing.T) {
	var c waylandConnection
	connectForTest(t, &c)
	t.Setenv(activationTokenVariable, "platformnative test token")
	var window platform.Window
	if err := c.openWindow(window, platform.WindowEntry{Size: platform.Size{Width: 320, Height: 240}, Hidden: true}); err != nil {
		t.Fatal(err)
	}
	if _, set := os.LookupEnv(activationTokenVariable); !set {
		t.Fatal("XDG_ACTIVATION_TOKEN was taken as a hidden window opened, want it kept for the first show")
	}

	if err := c.changeWindow(window, platform.WindowEntry{Hidden: true}, platform.WindowEntry{}); err != nil {
		t.Fatal(err)
	}

	roundtripForTest(t, &c)
	if token, set := os.LookupEnv(activationTokenVariable); set {
		t.Errorf("XDG_ACTIVATION_TOKEN is %q after the first show, want it unset", token)
	}
}

// TestAWaylandWindowShownAsksForActivationAndActivatesWithTheTokenGiven
// checks, where the compositor offers xdg-activation, that a window shown
// asks for a token and activates itself with the one the compositor gives.
func TestAWaylandWindowShownAsksForActivationAndActivatesWithTheTokenGiven(t *testing.T) {
	var c waylandConnection
	connectForTest(t, &c)
	if c.activation == 0 {
		t.Skip("the compositor offers no xdg_activation_v1")
	}
	var window platform.Window
	if err := c.openWindow(window, platform.WindowEntry{Size: platform.Size{Width: 320, Height: 240}}); err != nil {
		t.Fatal(err)
	}
	if c.windows[0].activationToken == 0 {
		t.Fatal("the window shown asked for no activation token")
	}

	roundtripForTest(t, &c)
	c.decode()
	roundtripForTest(t, &c)

	if c.windows[0].activationToken != 0 {
		t.Error("the compositor gave the window no activation token, or the window did not activate itself with it")
	}
}
