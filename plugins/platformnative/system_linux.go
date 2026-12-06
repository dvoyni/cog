//go:build amd64 || arm64

package platformnative

import (
	"os"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// bindSystem picks X11 or Wayland by config's LinuxWindowSystem and the
// start order over the session probeSession finds, and binds that system's
// window system to platform.WindowsSocket and its input source to
// input.KeyboardMouseSocket, both over p. It answers the start order's error,
// which fails the spawn.
func bindSystem(configurator *kernel.Configurator, p *Plugin, config *Config) error {
	system, err := startOrder(probeSession(), config.LinuxWindowSystem)
	if err != nil {
		return err
	}
	p.system = system
	if system == platform.WindowSystemX11 {
		configurator.BindSocket[platform.WindowsSocket](x11Windows{unbuiltWindows: newUnbuiltWindows("X11"), plugin: p})
		configurator.BindSocket[input.KeyboardMouseSocket](x11Input{plugin: p})
		return nil
	}
	configurator.BindSocket[platform.WindowsSocket](waylandWindows{unbuiltWindows: newUnbuiltWindows("Wayland"), plugin: p})
	configurator.BindSocket[input.KeyboardMouseSocket](waylandInput{plugin: p})
	return nil
}

// probeSession answers what the plugin finds of the session at start, which
// the start order picks by: WAYLAND_DISPLAY and DISPLAY as set. Until the
// Wayland binding is built, it takes a compositor to answer wherever
// WAYLAND_DISPLAY is set, offering no global, and libdecor to load nowhere,
// so that the start order picks X11 wherever DISPLAY is set and Wayland
// otherwise.
func probeSession() linuxSession {
	session := linuxSession{waylandDisplay: os.Getenv("WAYLAND_DISPLAY"), display: os.Getenv("DISPLAY")}
	session.compositorAnswered = session.waylandDisplay != ""
	return session
}

// startSystem starts p's window system, X11 or Wayland, on the main thread,
// making its connection. Nothing is made yet, until their windows are built.
func startSystem(*Plugin) error { return nil }

// stopSystem stops p's window system, X11 or Wayland, on the main thread,
// closing its connection. Nothing is closed yet, until their windows are
// built.
func stopSystem(*Plugin) {}

// systemState is what X11 or Wayland's window system shares with its input source:
// nothing yet, until its windows are built.
type systemState struct{}
