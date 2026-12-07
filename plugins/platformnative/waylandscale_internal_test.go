//go:build linux && (amd64 || arm64)

package platformnative

import (
	"encoding/binary"
	"slices"
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// fedArguments holds the arguments of the event feed feeds last.
var fedArguments [8]uint64

// feed feeds c's dispatcher the event opcode of iface with arguments, as
// libwayland calls it as the compositor sends it to proxy, given tag, and
// decodes it.
func feed(c *waylandConnection, tag uintptr, proxy wayland.Proxy, iface wayland.Interface, opcode uint32, arguments ...uint64) {
	copy(fedArguments[:], arguments)
	wayland.Dispatch(tag, uintptr(proxy), uintptr(opcode), iface.Event(opcode), uintptr(unsafe.Pointer(&fedArguments)))
	c.decode()
}

// feedOutputScale feeds c the output at index's wl_output.scale of scale,
// and where the compositor scales windows fractionally, as Mutter does,
// so that a window takes its output's mode's ratio to its logical size, its
// xdg_output.logical_size of its mode over scale, as such a compositor
// sends them for an output it scales by scale, and then its done.
func feedOutputScale(c *waylandConnection, index int, scale int32) {
	output := c.outputs[index]
	tag := makeWaylandTag(waylandOutputTag, output.name)
	feed(c, tag, output.proxy, wayland.OutputInterface, wayland.OutputScale, uint64(uint32(scale)))
	if c.scalesFractionally() {
		mode := output.size()
		feed(c, makeWaylandTag(waylandXDGOutputTag, output.name), output.xdgOutput, wayland.XDGOutputInterface, wayland.XDGOutputLogicalSize,
			uint64(uint32(int32(mode.Width)/scale)), uint64(uint32(int32(mode.Height)/scale)))
	}
	feed(c, tag, output.proxy, wayland.OutputInterface, wayland.OutputDone)
}

// feedSurface feeds c the wl_surface event opcode of its first window's
// surface with arguments.
func feedSurface(c *waylandConnection, opcode uint32, arguments ...uint64) {
	w := c.windows[0]
	feed(c, makeWaylandTag(waylandSurfaceTag, w.id), w.surface, wayland.SurfaceInterface, opcode, arguments...)
}

// openForScaleTest connects c and opens a hidden 320x240 window in it,
// skipping the test where the compositor offers no output, and answers the
// window, with c's changes taken.
func openForScaleTest(t *testing.T, c *waylandConnection) platform.Window {
	t.Helper()
	connectForTest(t, c)
	if len(c.outputs) == 0 {
		t.Skip("the compositor offers no wl_output")
	}
	var window platform.Window
	if err := c.openWindow(window, platform.WindowEntry{Size: platform.Size{Width: 320, Height: 240}, Hidden: true}); err != nil {
		t.Fatal(err)
	}
	c.changes = c.changes[:0]
	return window
}

// takeChanges answers c's changes, taking them.
func takeChanges(c *waylandConnection) []platform.WindowChange {
	changes := slices.Clone(c.changes)
	c.changes = c.changes[:0]
	return changes
}

// resizedTo answers the resize of window to size at scale, its framebuffer
// size times scale.
func resizedTo(window platform.Window, size platform.Size, scale float32) []platform.WindowChange {
	framebuffer := platform.Size{Width: int(float32(size.Width)*scale + 0.5), Height: int(float32(size.Height)*scale + 0.5)}
	return []platform.WindowChange{{Kind: platform.WindowChangeResize, Window: window, Size: size, FramebufferSize: framebuffer, Scale: scale}}
}

// TestAWaylandWindowOpensAtTheLargestScaleOfTheOutputsOnItsMonitor checks
// that a window that has entered no output yet opens at the largest scale
// of the outputs, the compositor's first output's scale made 2, with its
// framebuffer at its size times it, and that its monitor is that output, at
// its current mode's size, with the window's scale.
func TestAWaylandWindowOpensAtTheLargestScaleOfTheOutputsOnItsMonitor(t *testing.T) {
	var c waylandConnection
	connectForTest(t, &c)
	if len(c.outputs) == 0 {
		t.Skip("the compositor offers no wl_output")
	}
	feedOutputScale(&c, 0, 2)
	var window platform.Window

	if err := c.openWindow(window, platform.WindowEntry{Size: platform.Size{Width: 320, Height: 240}, Hidden: true}); err != nil {
		t.Fatal(err)
	}

	if len(c.changes) != 1 || c.changes[0].Kind != platform.WindowChangeOpened || c.changes[0].Size != (platform.Size{Width: 320, Height: 240}) ||
		c.changes[0].FramebufferSize != (platform.Size{Width: 640, Height: 480}) || c.changes[0].Scale != 2 {
		t.Errorf("the open reported %+v, want the window open at 320x240 with a framebuffer of 640x480 at scale 2", c.changes)
	}
	want := platform.MonitorMetrics{Size: c.outputs[0].size(), Scale: 2}
	if got, known := c.monitorMetrics(window); !known || got != want || want.Size.Width <= 0 {
		t.Errorf("the window's monitor is %+v, known %v, want the output's, %+v", got, known, want)
	}
}

// TestAWaylandWindowsScaleIsTheCompositorsPreferenceOrItsOutputs checks the
// order of the scale's sources, each fed as the compositor sends it: the
// fractional scale the compositor prefers, else the buffer scale it
// prefers, else the largest scale of the outputs the window entered, else
// of every output's. Each change of scale is reported once, as a resize
// with the framebuffer at the size times the scale.
func TestAWaylandWindowsScaleIsTheCompositorsPreferenceOrItsOutputs(t *testing.T) {
	var c waylandConnection
	window := openForScaleTest(t, &c)
	size := platform.Size{Width: 320, Height: 240}
	output := uint64(c.outputs[0].proxy)
	fractional := makeWaylandTag(waylandFractionalScaleTag, c.windows[0].id)

	for _, step := range []struct {
		name string
		feed func()
		want []platform.WindowChange
	}{
		{"an output's scale of 2", func() { feedOutputScale(&c, 0, 2) }, resizedTo(window, size, 2)},
		{"the output entered", func() { feedSurface(&c, wayland.SurfaceEnter, output) }, nil},
		{"a preferred buffer scale of 3", func() { feedSurface(&c, wayland.SurfacePreferredBufferScale, 3) }, resizedTo(window, size, 3)},
		{"a preferred fractional scale of 1.5", func() {
			feed(&c, fractional, 0, wayland.FractionalScaleInterface, wayland.FractionalScalePreferred, 180)
		}, resizedTo(window, size, 1.5)},
		{"a preferred buffer scale of 2", func() { feedSurface(&c, wayland.SurfacePreferredBufferScale, 2) }, nil},
		{"no preferred fractional scale", func() {
			feed(&c, fractional, 0, wayland.FractionalScaleInterface, wayland.FractionalScalePreferred, 0)
		}, resizedTo(window, size, 2)},
		{"no preferred buffer scale", func() { feedSurface(&c, wayland.SurfacePreferredBufferScale, 0) }, nil},
		{"the output's scale of 1", func() { feedOutputScale(&c, 0, 1) }, resizedTo(window, size, 1)},
		{"the output left", func() { feedSurface(&c, wayland.SurfaceLeave, output) }, nil},
	} {
		step.feed()
		if got := takeChanges(&c); !slices.Equal(got, step.want) {
			t.Errorf("%s reported %+v, want %+v", step.name, got, step.want)
		}
	}
	roundtripForTest(t, &c)
}

// TestAnOutputWithdrawnIsLeftByTheWindowsOnIt feeds the window's entering
// the output at scale 2 and the output's global withdrawn: the window takes
// the scale of the outputs left, of which there may be none, and is on the
// output no more.
func TestAnOutputWithdrawnIsLeftByTheWindowsOnIt(t *testing.T) {
	var c waylandConnection
	window := openForScaleTest(t, &c)
	output := c.outputs[0]
	feedSurface(&c, wayland.SurfaceEnter, uint64(output.proxy))
	feedOutputScale(&c, 0, 2)
	c.changes = c.changes[:0]
	others := len(c.outputs) - 1

	feed(&c, waylandRegistryTag, c.registry, wayland.RegistryInterface, wayland.RegistryGlobalRemove, uint64(output.name))

	if len(c.outputs) != others || len(c.windows[0].outputs) != 0 {
		t.Errorf("the outputs are %+v and the window is on %v after the output was withdrawn, want it gone", c.outputs, c.windows[0].outputs)
	}
	if others == 0 {
		if got := takeChanges(&c); !slices.Equal(got, resizedTo(window, platform.Size{Width: 320, Height: 240}, 1)) {
			t.Errorf("withdrawing the only output reported %+v, want the window back at scale 1", got)
		}
		if metrics, known := c.monitorMetrics(window); known {
			t.Errorf("the window's monitor is %+v with no output left, want none known", metrics)
		}
	}
	roundtripForTest(t, &c)
}

// TestAnOutputsScaleIsItsModesRatioToItsLogicalSizeWhereScalesAreFractional
// checks the scale a window takes on an output: its mode's width over its
// logical width, turned as its transform turns it, in 120ths, where the
// compositor scales windows fractionally, and otherwise its integer scale.
func TestAnOutputsScaleIsItsModesRatioToItsLogicalSizeWhereScalesAreFractional(t *testing.T) {
	c := waylandConnection{fractionalScaleManager: 1, viewporter: 1}
	for _, test := range []struct {
		output waylandOutput
		want   float32
	}{
		{waylandOutput{mode: platform.Size{Width: 2560, Height: 1600}, scale: 2, logical: platform.Size{Width: 1707, Height: 1067}}, 1.5},
		{waylandOutput{mode: platform.Size{Width: 1600, Height: 2560}, turned: true, scale: 2, logical: platform.Size{Width: 2048, Height: 1280}}, 1.25},
		{waylandOutput{mode: platform.Size{Width: 1920, Height: 1080}, scale: 2}, 2},
		{waylandOutput{mode: platform.Size{Width: 1920, Height: 1080}}, 1},
	} {
		if got := c.outputScale(&test.output); got != test.want {
			t.Errorf("an output of %+v scales by %v, want %v", test.output, got, test.want)
		}
	}

	c.fractionalScaleManager = 0
	output := waylandOutput{mode: platform.Size{Width: 2560, Height: 1600}, scale: 2, logical: platform.Size{Width: 1707, Height: 1067}}
	if got := c.outputScale(&output); got != 2 {
		t.Errorf("without fractional-scale an output of %+v scales by %v, want its integer scale, 2", output, got)
	}
}

// lastConfiguredSize answers the size the last xdg_toplevel.configure the
// dispatcher buffered asks, or the last libdecor frame's configure, its
// content's, leaving the buffer as it is.
func lastConfiguredSize() platform.Size {
	events := wayland.Events()
	for index := len(events) - 1; index >= 0; index-- {
		kind := events[index].Tag & 0xFF
		if kind == waylandToplevelTag && events[index].Opcode == wayland.ToplevelConfigure || kind == waylandLibdecorFrameTag && events[index].Opcode == wayland.LibdecorFrameConfigure {
			return platform.Size{Width: int(events[index].Int(0)), Height: int(events[index].Int(1))}
		}
	}
	return platform.Size{}
}

// statesOf answers states as xdg_toplevel.configure's array of them.
func statesOf(states ...uint32) []byte {
	array := make([]byte, 0, 4*len(states))
	for _, state := range states {
		array = binary.NativeEndian.AppendUint32(array, state)
	}
	return array
}

// TestAWaylandWindowTakesEachConfiguresSizeButKeepsTheSizeAskedOutOfFullscreen
// sets a shown window fullscreen, which the compositor answers with a
// configure of its output's size, which the window takes. A size asked
// meanwhile is kept, and as the window leaves fullscreen, the configure
// taking it out, made here as weston answers none for a window that never
// draws, restores it whatever size it suggests. A configure of a floating
// window, as the user resizes it, gives its size, and one of a maximized
// window gives its size until the window is restored, to the size asked
// while it was maximized.
func TestAWaylandWindowTakesEachConfiguresSizeButKeepsTheSizeAskedOutOfFullscreen(t *testing.T) {
	var c waylandConnection
	connectForTest(t, &c)
	var window platform.Window
	windowed := platform.WindowEntry{Title: "platformnative configure", Size: platform.Size{Width: 320, Height: 240}}
	if err := c.openWindow(window, windowed); err != nil {
		t.Fatal(err)
	}
	c.changes = c.changes[:0]
	fullscreen := windowed
	fullscreen.Fullscreen = true
	asked := platform.Size{Width: 400, Height: 300}
	fullscreenAsked := fullscreen
	fullscreenAsked.Size = asked
	windowedAsked := windowed
	windowedAsked.Size = asked

	if err := c.changeWindow(window, windowed, fullscreen); err != nil {
		t.Fatal(err)
	}
	roundtripForTest(t, &c)
	configured := lastConfiguredSize()
	c.decode()
	if configured.Width <= windowed.Size.Width || configured.Height <= windowed.Size.Height {
		t.Fatalf("the compositor answered the fullscreen asked with a configure of %v, want one of its output's size", configured)
	}
	if got := takeChanges(&c); !slices.Equal(got, resizedTo(window, configured, 1)) {
		t.Errorf("the fullscreen configure reported %+v, want the window at its size, %v", got, configured)
	}

	for _, step := range []struct {
		name string
		do   func() error
		want []platform.WindowChange
	}{
		{"a size asked while fullscreen", func() error { return c.changeWindow(window, fullscreen, fullscreenAsked) }, nil},
		{"leaving fullscreen", func() error { return c.changeWindow(window, fullscreenAsked, windowedAsked) }, nil},
		{"the configure out of fullscreen suggesting the size before", func() error {
			c.windows[0].keepConfigure(320, 240, nil)
			c.applyConfigure(0)
			return nil
		}, resizedTo(window, asked, 1)},
		{"the user's resize", func() error {
			c.windows[0].keepConfigure(500, 400, statesOf(4))
			c.applyConfigure(0)
			return nil
		}, resizedTo(window, platform.Size{Width: 500, Height: 400}, 1)},
		{"a maximize", func() error {
			c.windows[0].keepConfigure(800, 600, statesOf(waylandStateMaximized, 4))
			c.applyConfigure(0)
			return nil
		}, resizedTo(window, platform.Size{Width: 800, Height: 600}, 1)},
		{"a size asked while maximized", func() error { return c.changeWindow(window, windowedAsked, windowed) }, nil},
		{"the restore, choosing no size", func() error {
			c.windows[0].keepConfigure(0, 0, nil)
			c.applyConfigure(0)
			return nil
		}, resizedTo(window, windowed.Size, 1)},
	} {
		if err := step.do(); err != nil {
			t.Fatal(err)
		}
		if got := takeChanges(&c); !slices.Equal(got, step.want) {
			t.Errorf("%s reported %+v, want %+v", step.name, got, step.want)
		}
	}
	roundtripForTest(t, &c)
}
