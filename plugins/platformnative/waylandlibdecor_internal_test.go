//go:build linux && (amd64 || arm64)

package platformnative

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// connectThroughLibdecorForTest connects c to the compositor as
// connectForTest does, skipping the test where libdecor does not make the
// toplevels: where the compositor offers xdg-decoration, which keeps
// libdecor out, as the test checks, or where libdecor is missing.
func connectThroughLibdecorForTest(t *testing.T, c *waylandConnection) {
	t.Helper()
	connectForTest(t, c)
	if c.decorationManager != 0 {
		if c.libdecor != 0 {
			t.Error("libdecor runs where the compositor offers xdg-decoration, want it kept out")
		}
		t.Skip("the compositor offers xdg-decoration, which keeps libdecor out")
	}
	if c.libdecor == 0 {
		t.Skip("libdecor is missing")
	}
}

// TestAWaylandToplevelIsMadeByLibdecorWhereTheCompositorOffersNoXDGDecoration
// opens a window where the compositor offers no xdg-decoration, as weston,
// WSLg and Mutter do: libdecor makes its role, a frame in place of an
// xdg_surface and a toplevel of the plugin's own, configured before the
// open returns, at the size asked. Hidden and shown again twice, retitled
// while shown, it has its frame only while shown, and the compositor takes
// every request. The user's close through libdecor is reported as the
// window's close request.
func TestAWaylandToplevelIsMadeByLibdecorWhereTheCompositorOffersNoXDGDecoration(t *testing.T) {
	var c waylandConnection
	connectThroughLibdecorForTest(t, &c)
	var window platform.Window
	shown := platform.WindowEntry{Title: "platformnative libdecor", Size: platform.Size{Width: 320, Height: 240}}
	hidden := shown
	hidden.Hidden = true
	retitled := shown
	retitled.Title = "platformnative libdecor retitled"
	if err := c.openWindow(window, shown); err != nil {
		t.Fatal(err)
	}
	if opened := takeChanges(&c); len(opened) != 1 || opened[0].Kind != platform.WindowChangeOpened || opened[0].Size != shown.Size {
		t.Errorf("the open reported %v, want the window opened at %v", opened, shown.Size)
	}

	for cycle := range 2 {
		if opened := c.windows[0]; opened.libdecorFrame == 0 || opened.toplevel != 0 || opened.xdgSurface != 0 || !opened.configured || opened.size != shown.Size {
			t.Errorf("shown %d times, the window has the libdecor frame %#x, toplevel %#x and xdg_surface %#x, configured %v at %v, want a configured frame alone at %v", cycle+1, opened.libdecorFrame, opened.toplevel, opened.xdgSurface, opened.configured, opened.size, shown.Size)
		}
		if err := c.changeWindow(window, shown, retitled); err != nil {
			t.Fatal(err)
		}
		roundtripForTest(t, &c)
		if err := c.changeWindow(window, retitled, hidden); err != nil {
			t.Fatal(err)
		}
		roundtripForTest(t, &c)
		if frame := c.windows[0].libdecorFrame; frame != 0 {
			t.Errorf("the hidden window keeps the libdecor frame %#x, want none", frame)
		}
		if err := c.changeWindow(window, hidden, shown); err != nil {
			t.Fatal(err)
		}
		roundtripForTest(t, &c)
	}
	c.read()
	if changes := takeChanges(&c); slices.ContainsFunc(changes, func(change platform.WindowChange) bool { return change.Kind == platform.WindowChangeClosed }) {
		t.Errorf("hiding and showing reported %v, want no close", changes)
	}

	opened := c.windows[0]
	wayland.BufferLibdecorFrameClose(uintptr(opened.libdecorFrame), makeWaylandTag(waylandLibdecorFrameTag, opened.id))
	c.decode()
	if want := []platform.WindowChange{{Kind: platform.WindowChangeCloseRequested, Window: window}}; !slices.Equal(c.changes, want) {
		t.Errorf("libdecor's close reported %v, want %v", c.changes, want)
	}
}

// TestAConnectionThroughLibdecorThatBreaksWithEventsQueuedReportsEveryWindowClosed
// breaks the connection with a window's libdecor frame open, binding a
// global the compositor never offered just after asking for a registry,
// whose globals the compositor sends before its error: libwayland
// dispatches the error first and leaves them queued, which libdecor's
// dispatch would loop over for ever. The pump returns, reports the window
// closed, and holds no connection after.
func TestAConnectionThroughLibdecorThatBreaksWithEventsQueuedReportsEveryWindowClosed(t *testing.T) {
	var c waylandConnection
	connectThroughLibdecorForTest(t, &c)
	var window platform.Window
	if err := c.openWindow(window, platform.WindowEntry{Title: "platformnative libdecor broken", Size: platform.Size{Width: 320, Height: 240}}); err != nil {
		t.Fatal(err)
	}
	c.changes = c.changes[:0]

	registry := c.display.GetRegistry()
	wayland.Bind(c.registry, 0x7FFFFFFF, wayland.CompositorInterface, 1)
	if err := c.display.Roundtrip(); err == nil {
		t.Fatal("the compositor took a bind of a global it never offered")
	}
	wayland.Destroy(registry)
	read := make(chan struct{})
	go func() {
		c.read()
		close(read)
	}()
	select {
	case <-read:
	case <-time.After(10 * time.Second):
		panic("the pump did not return in 10s from reading the broken connection through libdecor")
	}

	if want := []platform.WindowChange{{Kind: platform.WindowChangeClosed, Window: window}}; !slices.Equal(c.changes, want) {
		t.Errorf("the broken connection reported %v, want %v", c.changes, want)
	}
	if c.display != 0 || c.libdecor != 0 {
		t.Errorf("the plugin holds the broken connection %#x and libdecor's context %#x still, want neither", c.display, c.libdecor)
	}
}

// TestALibdecorFramesConfigureResizesTheWindow feeds a window's libdecor
// frame configures, as libdecor's callback buffers them: a size configured
// is the window's, reported resized, and one leaving the size to the window
// keeps the size it has, the compositor taking the frame's commits of
// them.
func TestALibdecorFramesConfigureResizesTheWindow(t *testing.T) {
	var c waylandConnection
	connectThroughLibdecorForTest(t, &c)
	var window platform.Window
	if err := c.openWindow(window, platform.WindowEntry{Size: platform.Size{Width: 320, Height: 240}}); err != nil {
		t.Fatal(err)
	}
	c.changes = c.changes[:0]
	opened := c.windows[0]
	tag := makeWaylandTag(waylandLibdecorFrameTag, opened.id)
	scale := opened.reported.scale

	for _, step := range []struct {
		configured, want platform.Size
		resized          bool
	}{
		{platform.Size{Width: 400, Height: 300}, platform.Size{Width: 400, Height: 300}, true},
		{platform.Size{}, platform.Size{Width: 400, Height: 300}, false},
	} {
		wayland.BufferLibdecorFrameConfigure(tag, opened.libdecorFrame, int32(step.configured.Width), int32(step.configured.Height), 0)
		c.decode()
		roundtripForTest(t, &c)
		var want []platform.WindowChange
		if step.resized {
			want = []platform.WindowChange{{Kind: platform.WindowChangeResize, Window: window, Size: step.want, FramebufferSize: c.measure(&c.windows[0]).framebuffer, Scale: scale}}
		}
		if changes := takeChanges(&c); !slices.Equal(changes, want) || c.windows[0].size != step.want {
			t.Errorf("a frame configured at %v left the window at %v, reporting %v, want it at %v, reporting %v", step.configured, c.windows[0].size, changes, step.want, want)
		}
	}
}

// TestALibdecorFramesConfigureIsKeptWithItsStates checks what a libdecor
// frame's configure keeps of its window states: fullscreen, and whether its
// size is a demand, as maximized, fullscreen and tiled windows' are, and an
// active window's is not.
func TestALibdecorFramesConfigureIsKeptWithItsStates(t *testing.T) {
	const windowStateActive = 1
	for _, configure := range []struct {
		state                 uint32
		fullscreen, demanding bool
	}{
		{0, false, false},
		{windowStateActive, false, false},
		{wayland.LibdecorWindowStateMaximized, false, true},
		{wayland.LibdecorWindowStateFullscreen | windowStateActive, true, true},
		{wayland.LibdecorWindowStateTiledLeft, false, true},
		{wayland.LibdecorWindowStateTiledBottom, false, true},
	} {
		var w waylandWindow
		w.keepLibdecorConfigure(640, 480, configure.state)
		if want := (waylandConfigure{size: platform.Size{Width: 640, Height: 480}, fullscreen: configure.fullscreen, demanding: configure.demanding}); w.configuring != want {
			t.Errorf("a frame configure in the state %#x kept %+v, want %+v", configure.state, w.configuring, want)
		}
	}
}
