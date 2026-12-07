//go:build linux && (amd64 || arm64)

package wayland_test

import (
	"errors"
	"os"
	"slices"
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// The tags the tests give the proxies they listen to.
const (
	registryTag = iota + 1
	wmBaseTag
	xdgSurfaceTag
	toplevelTag
)

// connect connects to the compositor WAYLAND_DISPLAY names, disconnecting
// as the test ends, and skips the test where there is none.
func connect(t *testing.T) wayland.Display {
	t.Helper()
	if os.Getenv("WAYLAND_DISPLAY") == "" {
		t.Skip("WAYLAND_DISPLAY is not set")
	}
	if err := wayland.Load(); err != nil {
		t.Skip(err)
	}
	display, err := wayland.Connect()
	if errors.Is(err, wayland.ErrNoCompositor) {
		t.Skip(err)
	}
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() {
		wayland.ClearEvents()
		display.Disconnect()
	})
	return display
}

// roundtrip waits for the compositor to handle every request made, failing
// the test where the connection broke, and answers the events dispatched,
// taken from the buffer.
func roundtrip(t *testing.T, display wayland.Display) []wayland.Event {
	t.Helper()
	if err := display.Roundtrip(); err != nil {
		t.Fatal(err)
	}
	events := slices.Clone(wayland.Events())
	wayland.ClearEvents()
	return events
}

// global is one global the compositor announced.
type global struct {
	name    uint32
	iface   string
	version uint32
}

// listGlobals answers the globals the compositor announces through registry,
// given registryTag.
func listGlobals(t *testing.T, display wayland.Display, registry wayland.Proxy) []global {
	t.Helper()
	var globals []global
	for _, event := range roundtrip(t, display) {
		if event.Tag != registryTag || event.Opcode != wayland.RegistryGlobal {
			t.Fatalf("the registry's roundtrip dispatched %+v, want its globals alone", event)
		}
		globals = append(globals, global{event.Uint(0), string(event.Bytes(1)), event.Uint(2)})
	}
	return globals
}

// bind binds the global of iface the compositor announced among globals at
// the lower of its version and the interface table's, failing the test
// where it announced none.
func bind(t *testing.T, registry wayland.Proxy, globals []global, iface wayland.Interface, name string) wayland.Proxy {
	t.Helper()
	index := slices.IndexFunc(globals, func(g global) bool { return g.iface == name })
	if index < 0 {
		t.Fatalf("the compositor announces no %s among %v", name, globals)
	}
	return wayland.Bind(registry, globals[index].name, iface, min(globals[index].version, iface.Version()))
}

// toplevel is a toplevel the tests open.
type toplevel struct {
	surface, xdgSurface, toplevel wayland.Proxy
}

// openToplevel connects, binds wl_compositor and xdg_wm_base, and opens a
// toplevel, committing it with no buffer, and answers it with the
// connection, before its first configure has come.
func openToplevel(t *testing.T) (wayland.Display, toplevel) {
	t.Helper()
	display := connect(t)
	registry := display.GetRegistry()
	wayland.Listen(registry, registryTag)
	globals := listGlobals(t, display, registry)
	compositor := bind(t, registry, globals, wayland.CompositorInterface, "wl_compositor")
	wmBase := bind(t, registry, globals, wayland.WMBaseInterface, "xdg_wm_base")
	wayland.Listen(wmBase, wmBaseTag)
	var opened toplevel
	opened.surface = wayland.CreateSurface(compositor)
	opened.xdgSurface = wayland.GetXDGSurface(wmBase, opened.surface)
	wayland.Listen(opened.xdgSurface, xdgSurfaceTag)
	opened.toplevel = wayland.GetToplevel(opened.xdgSurface)
	wayland.Listen(opened.toplevel, toplevelTag)
	wayland.SetTitle(opened.toplevel, "wayland test")
	wayland.Commit(opened.surface)
	t.Cleanup(func() {
		wayland.DestroyToplevel(opened.toplevel)
		wayland.DestroyXDGSurface(opened.xdgSurface)
		wayland.DestroySurface(opened.surface)
		wayland.DestroyWMBase(wmBase)
		wayland.Destroy(compositor)
		wayland.Destroy(registry)
		if err := display.Roundtrip(); err != nil {
			t.Errorf("destroying the toplevel broke the connection: %v", err)
		}
	})
	return display, opened
}

func TestTheRegistryAnnouncesTheCompositorsGlobalsWithTheirNames(t *testing.T) {
	display := connect(t)
	registry := display.GetRegistry()
	wayland.Listen(registry, registryTag)
	t.Cleanup(func() { wayland.Destroy(registry) })

	globals := listGlobals(t, display, registry)

	for _, name := range []string{"wl_compositor", "xdg_wm_base"} {
		if !slices.ContainsFunc(globals, func(g global) bool { return g.iface == name && g.name != 0 && g.version > 0 }) {
			t.Errorf("the globals announced are %v, want %s among them", globals, name)
		}
	}
}

// TestAToplevelIsConfiguredAfterItsFirstCommit opens a toplevel as the
// plugin does, and acknowledges the configure the compositor answers its
// first commit with, which the toplevel's own configure comes before.
func TestAToplevelIsConfiguredAfterItsFirstCommit(t *testing.T) {
	display, opened := openToplevel(t)

	events := roundtrip(t, display)

	configure := slices.IndexFunc(events, func(e wayland.Event) bool {
		return e.Tag == xdgSurfaceTag && e.Opcode == wayland.XDGSurfaceConfigure
	})
	toplevelConfigure := slices.IndexFunc(events, func(e wayland.Event) bool {
		return e.Tag == toplevelTag && e.Opcode == wayland.ToplevelConfigure
	})
	if configure < 0 || toplevelConfigure < 0 || toplevelConfigure > configure {
		t.Fatalf("the first commit dispatched %+v, want the toplevel's configure, then the xdg_surface's", events)
	}
	if events[configure].Proxy != opened.xdgSurface || events[toplevelConfigure].Proxy != opened.toplevel {
		t.Errorf("the configures name %v and %v, want %v and %v", events[toplevelConfigure].Proxy, events[configure].Proxy, opened.toplevel, opened.xdgSurface)
	}
	if width, height := events[toplevelConfigure].Int(0), events[toplevelConfigure].Int(1); width < 0 || height < 0 {
		t.Errorf("the toplevel's configure asks %dx%d, want a size or 0x0", width, height)
	}
	wayland.AckConfigure(opened.xdgSurface, events[configure].Uint(0))
	wayland.Commit(opened.surface)
	roundtrip(t, display)
}

// TestRequestsAndAnIdleReadAllocateNothing gates the requests a pump makes,
// a window's change among them, and a Read with nothing to read: neither
// allocates.
func TestRequestsAndAnIdleReadAllocateNothing(t *testing.T) {
	display, opened := openToplevel(t)
	for _, event := range roundtrip(t, display) {
		if event.Tag == xdgSurfaceTag {
			wayland.AckConfigure(opened.xdgSurface, event.Uint(0))
		}
	}
	wayland.Commit(opened.surface)
	roundtrip(t, display)

	if allocations := testing.AllocsPerRun(100, func() {
		wayland.SetTitle(opened.toplevel, "wayland test, retitled")
		wayland.SetAppID(opened.toplevel, "wayland.test")
		wayland.SetFullscreen(opened.toplevel)
		wayland.UnsetFullscreen(opened.toplevel)
		wayland.Commit(opened.surface)
	}); !raceEnabled && allocations != 0 {
		t.Errorf("a request allocates %v times, want none", allocations)
	}
	if allocations := testing.AllocsPerRun(100, func() {
		if err := display.Read(); err != nil {
			t.Fatal(err)
		}
		wayland.ClearEvents()
	}); !raceEnabled && allocations != 0 {
		t.Errorf("an idle Read allocates %v times, want none", allocations)
	}
	roundtrip(t, display)
}

// fedConfigure is the memory, shaped as libwayland's, of the configure
// TestAnEventFedToTheDispatcherIsBufferedWithItsArrayCopied feeds Dispatch
// by address. It is a package variable, which never moves: a local would
// live on the test's stack, which the runtime copies elsewhere as it grows,
// leaving the addresses fed pointing at freed memory.
var fedConfigure struct {
	states    [2]uint32
	array     struct{ size, alloc, data uintptr }
	arguments [3]uint64
}

// TestAnEventFedToTheDispatcherIsBufferedWithItsArrayCopied feeds Dispatch
// an xdg_toplevel.configure shaped as libwayland's, and reads it back,
// allocating nothing once the buffer has grown.
func TestAnEventFedToTheDispatcherIsBufferedWithItsArrayCopied(t *testing.T) {
	fedConfigure.states = [2]uint32{1, 4}
	states := fedConfigure.states[:]
	fedConfigure.array.size, fedConfigure.array.alloc, fedConfigure.array.data = 8, 8, uintptr(unsafe.Pointer(&states[0]))
	fedConfigure.arguments = [3]uint64{800, 600, uint64(uintptr(unsafe.Pointer(&fedConfigure.array)))}
	message := wayland.ToplevelInterface.Event(wayland.ToplevelConfigure)
	feed := func() {
		wayland.Dispatch(toplevelTag, 42, wayland.ToplevelConfigure, message, uintptr(unsafe.Pointer(&fedConfigure.arguments)))
	}
	feed()

	events := wayland.Events()
	if len(events) != 1 {
		t.Fatalf("the buffer holds %+v, want the event fed", events)
	}
	event := events[0]
	if event.Tag != toplevelTag || event.Proxy != 42 || event.Opcode != wayland.ToplevelConfigure || event.Int(0) != 800 || event.Int(1) != 600 {
		t.Errorf("the event buffered is %+v, want the configure of 800x600 fed", event)
	}
	if got := unsafe.Slice((*uint32)(unsafe.Pointer(unsafe.SliceData(event.Bytes(2)))), len(event.Bytes(2))/4); !slices.Equal(got, states) {
		t.Errorf("the configure's states are %v, want %v", got, states)
	}
	wayland.ClearEvents()
	if allocations := testing.AllocsPerRun(100, func() {
		feed()
		wayland.ClearEvents()
	}); !raceEnabled && allocations != 0 {
		t.Errorf("buffering an event allocates %v times, want none", allocations)
	}
}

// TestAnEventDispatchedByLibwaylandAllocatesNothing gates the event path
// through libwayland and purego's callback: the registry's globals, each an
// event through the dispatcher. It skips while purego's callbacks allocate.
func TestAnEventDispatchedByLibwaylandAllocatesNothing(t *testing.T) {
	display := connect(t)
	listed := 0
	allocations := testing.AllocsPerRun(10, func() {
		registry := display.GetRegistry()
		wayland.Listen(registry, registryTag)
		if err := display.Roundtrip(); err != nil {
			t.Fatal(err)
		}
		listed = len(wayland.Events())
		wayland.ClearEvents()
		wayland.Destroy(registry)
	})
	if listed == 0 {
		t.Fatal("the registry announced no global")
	}
	if raceEnabled {
		return
	}
	if perEvent := allocations / float64(listed); perEvent > 0 {
		t.Skipf("an event through libwayland allocates %.1f times, in purego's callback, until purego#562 is released", perEvent)
	}
}

// TestEveryProtocolTableBuiltInGoIsFilled checks that each extension
// protocol's interface table the package builds in Go is filled before any
// use: a table left empty names no interface, which libwayland aborts the
// process on as a global of it is bound.
func TestEveryProtocolTableBuiltInGoIsFilled(t *testing.T) {
	for _, table := range []struct {
		name    string
		iface   wayland.Interface
		version uint32
	}{
		{"xdg_wm_base", wayland.WMBaseInterface, 6},
		{"xdg_surface", wayland.XDGSurfaceInterface, 6},
		{"xdg_toplevel", wayland.ToplevelInterface, 6},
		{"xdg_activation_v1", wayland.ActivationInterface, 1},
		{"xdg_activation_token_v1", wayland.ActivationTokenInterface, 1},
		{"wp_viewporter", wayland.ViewporterInterface, 1},
		{"wp_viewport", wayland.ViewportInterface, 1},
		{"wp_fractional_scale_manager_v1", wayland.FractionalScaleManagerInterface, 1},
		{"wp_fractional_scale_v1", wayland.FractionalScaleInterface, 1},
		{"zxdg_output_manager_v1", wayland.XDGOutputManagerInterface, 3},
		{"zxdg_output_v1", wayland.XDGOutputInterface, 3},
		{"zxdg_decoration_manager_v1", wayland.DecorationManagerInterface, 1},
		{"zxdg_toplevel_decoration_v1", wayland.ToplevelDecorationInterface, 1},
		{"wp_cursor_shape_manager_v1", wayland.CursorShapeManagerInterface, 1},
		{"wp_cursor_shape_device_v1", wayland.CursorShapeDeviceInterface, 1},
		{"zwp_pointer_constraints_v1", wayland.PointerConstraintsInterface, 1},
		{"zwp_locked_pointer_v1", wayland.LockedPointerInterface, 1},
		{"zwp_confined_pointer_v1", wayland.ConfinedPointerInterface, 1},
		{"zwp_relative_pointer_manager_v1", wayland.RelativePointerManagerInterface, 1},
		{"zwp_relative_pointer_v1", wayland.RelativePointerInterface, 1},
		{"wp_pointer_warp_v1", wayland.PointerWarpInterface, 1},
	} {
		if got := table.iface.Version(); got != table.version {
			t.Errorf("%s's table is at version %d, want %d", table.name, got, table.version)
		}
	}
}

// TestAnOutputTellsItsModeScaleAndLogicalSize binds the compositor's first
// wl_output and its zxdg_output_v1, and reads what they send at once: the
// output's current mode, its scale, and its logical size.
func TestAnOutputTellsItsModeScaleAndLogicalSize(t *testing.T) {
	const outputTag, xdgOutputTag = 11, 12
	display := connect(t)
	registry := display.GetRegistry()
	wayland.Listen(registry, registryTag)
	globals := listGlobals(t, display, registry)
	output := bind(t, registry, globals, wayland.OutputInterface, "wl_output")
	wayland.Listen(output, outputTag)
	manager := bind(t, registry, globals, wayland.XDGOutputManagerInterface, "zxdg_output_manager_v1")
	xdgOutput := wayland.GetXDGOutput(manager, output)
	wayland.Listen(xdgOutput, xdgOutputTag)

	var mode, logical [2]int32
	scale := int32(0)
	for _, event := range roundtrip(t, display) {
		switch {
		case event.Tag == outputTag && event.Opcode == wayland.OutputMode && event.Uint(0)&wayland.OutputModeCurrent != 0:
			mode = [2]int32{event.Int(1), event.Int(2)}
		case event.Tag == outputTag && event.Opcode == wayland.OutputScale:
			scale = event.Int(0)
		case event.Tag == xdgOutputTag && event.Opcode == wayland.XDGOutputLogicalSize:
			logical = [2]int32{event.Int(0), event.Int(1)}
		}
	}

	if mode[0] <= 0 || mode[1] <= 0 || scale <= 0 || logical[0] <= 0 || logical[1] <= 0 {
		t.Errorf("the output's current mode is %v at scale %d, its logical size %v, want each told", mode, scale, logical)
	}
	wayland.DestroyXDGOutput(xdgOutput)
	wayland.DestroyXDGOutputManager(manager)
	wayland.ReleaseOutput(output)
	wayland.Destroy(registry)
	roundtrip(t, display)
}

// TestASurfaceIsScaledByItsViewportAndItsBufferScale gives a toplevel's
// surface a viewport's destination, a buffer scale and a window geometry,
// none of which the compositor answers with a protocol error before any
// buffer is attached.
func TestASurfaceIsScaledByItsViewportAndItsBufferScale(t *testing.T) {
	display, opened := openToplevel(t)
	roundtrip(t, display)
	registry := display.GetRegistry()
	wayland.Listen(registry, registryTag)
	viewporter := bind(t, registry, listGlobals(t, display, registry), wayland.ViewporterInterface, "wp_viewporter")

	viewport := wayland.GetViewport(viewporter, opened.surface)
	wayland.SetViewportDestination(viewport, 320, 240)
	wayland.SetBufferScale(opened.surface, 2)
	wayland.SetWindowGeometry(opened.xdgSurface, 320, 240)
	wayland.Commit(opened.surface)
	roundtrip(t, display)

	wayland.DestroyViewport(viewport)
	wayland.DestroyViewporter(viewporter)
	wayland.Destroy(registry)
	roundtrip(t, display)
}
