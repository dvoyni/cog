//go:build linux && (amd64 || arm64)

package platformnative

import (
	"encoding/binary"
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
	"github.com/dvoyni/cog/plugins/platformnative/internal/xvfb"
)

// The core requests the tests of the scale and the monitors make as a
// settings daemon and the server do.
const (
	opcodeSetSelectionOwner = 22
	opcodeSendEvent         = 25
)

// atomString is the predefined atom of the type STRING, Latin-1 text, which
// RESOURCE_MANAGER holds.
const atomString x11.Atom = 31

// makeX11Settings answers the value of an _XSETTINGS_SETTINGS property
// holding each of integers, by name, in the server's order, as a settings
// daemon writes it.
func makeX11Settings(integers map[string]int32) []byte {
	settings := binary.LittleEndian.AppendUint32(nil, 0) // little-endian
	settings = binary.LittleEndian.AppendUint32(settings, 1)
	settings = binary.LittleEndian.AppendUint32(settings, uint32(len(integers)))
	for name, value := range integers {
		settings = append(settings, 0, 0) // an integer
		settings = binary.LittleEndian.AppendUint16(settings, uint16(len(name)))
		settings = append(settings, name...)
		settings = append(settings, make([]byte, -len(name)&3)...)
		settings = binary.LittleEndian.AppendUint32(settings, 1)
		settings = binary.LittleEndian.AppendUint32(settings, uint32(value))
	}
	return settings
}

// writeX11Settings writes settings, an _XSETTINGS_SETTINGS value, on
// window, as other, a settings daemon, does, waiting until the server has
// handled it.
func writeX11Settings(t *testing.T, other *x11.Conn, window uint32, property x11.Atom, settings []byte) {
	t.Helper()
	if err := other.ChangePropertyString(window, property, property, string(settings)); err != nil {
		t.Fatal(err)
	}
	if err := other.Roundtrip(); err != nil {
		t.Fatal(err)
	}
}

// TestTheScaleIsXftDPIThenTheXSettingsThenGDKScaleAndFollowsThem starts an
// X server of the test's own, since its resources and settings are every
// client's, with GDK_SCALE 3, and Xft.dpi 120 in the root's
// RESOURCE_MANAGER and a scale of 2 in the XSETTINGS of a settings daemon,
// as a desktop sets them: a window opens at 1.25, Xft.dpi's 120 over 96.
// The plugin follows each change the desktop makes, the window keeping its
// pixels and reported at their size in window space at each new scale: the
// resources deleted, the settings' 2; their Xft/DPI alone, 1.5; settings
// with neither, GDK_SCALE's 3; and Xft.dpi 96 written, 1.
func TestTheScaleIsXftDPIThenTheXSettingsThenGDKScaleAndFollowsThem(t *testing.T) {
	t.Setenv("DISPLAY", xvfb.Start(t))
	t.Setenv("GDK_SCALE", "3")
	daemon := dialOtherClient(t)
	root := daemon.Setup().Screen.Root
	atoms := make([]x11.Atom, 2)
	if err := daemon.InternAtoms([]string{"_XSETTINGS_S0", "_XSETTINGS_SETTINGS"}, atoms); err != nil {
		t.Fatal(err)
	}
	selection := atoms[0]
	settingsProperty := atoms[1]
	settingsWindow, err := daemon.NewID()
	if err != nil {
		t.Fatal(err)
	}
	if err := daemon.CreateWindow(settingsWindow, root, 1, 1, 0); err != nil {
		t.Fatal(err)
	}
	writeX11Settings(t, daemon, settingsWindow, settingsProperty, makeX11Settings(map[string]int32{"Gdk/WindowScalingFactor": 2, "Xft/DPI": 120 * 1024}))
	e := daemon.Begin(opcodeSetSelectionOwner, 0)
	e.Uint32(settingsWindow)
	e.Uint32(uint32(selection))
	e.Uint32(0) // now
	if _, err := daemon.Send(); err != nil {
		t.Fatal(err)
	}
	if err := daemon.ChangePropertyString(root, x11.AtomResourceManager, atomString, "Xcursor.theme:\tAdwaita\nXft.dpi:\t120\n"); err != nil {
		t.Fatal(err)
	}
	if err := daemon.Roundtrip(); err != nil {
		t.Fatal(err)
	}
	connection := &x11Connection{}
	if err := connection.connect(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(connection.disconnect)
	pixels := platform.Size{Width: 400, Height: 300}

	if err := connection.openWindow(platform.Window{}, platform.WindowEntry{Size: platform.Size{Width: 320, Height: 240}, Hidden: true}); err != nil {
		t.Fatal(err)
	}
	if opened := connection.changes; len(opened) != 1 || opened[0].Size != (platform.Size{Width: 320, Height: 240}) || opened[0].FramebufferSize != pixels || opened[0].Scale != 1.25 {
		t.Fatalf("the window opened as %v, want 320x240 at 1.25, its framebuffer %v", opened, pixels)
	}
	connection.changes = connection.changes[:0]
	for _, step := range []struct {
		name   string
		change func()
		want   platform.WindowChange
	}{
		{"the resources deleted", func() {
			e := daemon.Begin(opcodeDeleteProperty, 0)
			e.Uint32(root)
			e.Uint32(uint32(x11.AtomResourceManager))
			if _, err := daemon.Send(); err != nil {
				t.Fatal(err)
			}
			if err := daemon.Roundtrip(); err != nil {
				t.Fatal(err)
			}
		}, platform.WindowChange{Size: platform.Size{Width: 200, Height: 150}, Scale: 2}},
		{"the settings' Xft/DPI alone", func() {
			writeX11Settings(t, daemon, settingsWindow, settingsProperty, makeX11Settings(map[string]int32{"Xft/DPI": 144 * 1024}))
		}, platform.WindowChange{Size: platform.Size{Width: 267, Height: 200}, Scale: 1.5}},
		{"settings with neither", func() {
			writeX11Settings(t, daemon, settingsWindow, settingsProperty, makeX11Settings(nil))
		}, platform.WindowChange{Size: platform.Size{Width: 133, Height: 100}, Scale: 3}},
		{"Xft.dpi 96 written", func() {
			if err := daemon.ChangePropertyString(root, x11.AtomResourceManager, atomString, "Xft.dpi:\t96\n"); err != nil {
				t.Fatal(err)
			}
			if err := daemon.Roundtrip(); err != nil {
				t.Fatal(err)
			}
		}, platform.WindowChange{Size: pixels, Scale: 1}},
	} {
		step.change()
		readTwice(t, connection)

		want := step.want
		want.Kind = platform.WindowChangeResize
		want.FramebufferSize = pixels
		if !slices.Equal(connection.changes, []platform.WindowChange{want}) {
			t.Errorf("after %s the plugin reported %v, want %v", step.name, connection.changes, want)
		}
		connection.changes = connection.changes[:0]
		if metrics, known := connection.monitorMetrics(platform.Window{}); !known || metrics.Scale != want.Scale {
			t.Errorf("after %s the window's monitor is %v, known %v, want it at the window's scale, %v", step.name, metrics, known, want.Scale)
		}
	}
}

// TestAWindowsMonitorIsTheOneHoldingItsCentre gives the plugin two monitors
// side by side, as RandR tells them, and has the window moved from the
// first to the second, as a window manager does: its monitor is the first
// as it opens, at the top left of the screen, and the second once its centre
// is there.
func TestAWindowsMonitorIsTheOneHoldingItsCentre(t *testing.T) {
	connection, id := openX11Window(t)
	other := dialOtherClient(t)
	connection.monitors = append(connection.monitors[:0], x11.Monitor{Width: 400, Height: 720}, x11.Monitor{X: 400, Width: 880, Height: 720})
	check := func(when string, want platform.MonitorMetrics) {
		t.Helper()
		if metrics, known := connection.monitorMetrics(platform.Window{}); !known || metrics != want {
			t.Errorf("%s the window's monitor is %v, known %v, want %v", when, metrics, known, want)
		}
	}
	check("as it opens", platform.MonitorMetrics{Size: platform.Size{Width: 400, Height: 720}, Scale: 1})

	configureWindow(t, other, id, 300, 100, testX11Window.Size)
	readTwice(t, connection)

	check("moved with its centre on the second", platform.MonitorMetrics{Size: platform.Size{Width: 880, Height: 720}, Scale: 1})
}

// TestTheMonitorsAreReadAgainAsTheScreenChanges gives the plugin a monitor
// the server has none of, and sends the root the ConfigureNotify the server
// sends as RandR changes the screen: the plugin reads the server's
// monitors again, which are none of the one it was given. RandR's own
// notifies have them read again too, which no client can make a server
// send: Xvfb delivers none sent with SendEvent.
func TestTheMonitorsAreReadAgainAsTheScreenChanges(t *testing.T) {
	connection, _ := openX11Window(t)
	if !connection.conn.HasMonitors() {
		t.Skip("the server's RandR tells no monitors")
	}
	other := dialOtherClient(t)
	root := other.Setup().Screen.Root
	made := x11.Monitor{X: 1, Y: 2, Width: 3, Height: 4}
	connection.monitors = append(connection.monitors[:0], made)

	e := other.Begin(opcodeSendEvent, 0) // not propagated
	e.Uint32(root)
	e.Uint32(x11.EventMaskStructureNotify)
	e.Uint8(x11.KindConfigureNotify)
	e.Pad(3)
	e.Uint32(root) // the event's window
	e.Uint32(root) // the window configured
	e.Pad(20)
	if _, err := other.Send(); err != nil {
		t.Fatal(err)
	}
	if err := other.Roundtrip(); err != nil {
		t.Fatal(err)
	}
	readTwice(t, connection)

	if len(connection.monitors) == 0 || slices.Contains(connection.monitors, made) {
		t.Errorf("the plugin holds the monitors %v, want the server's", connection.monitors)
	}
}
