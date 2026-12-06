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
// the start order picks by: WAYLAND_DISPLAY and DISPLAY as set, and where
// WAYLAND_DISPLAY is, whether a compositor answers there and the globals it
// offers. Until libdecor is bound, it takes libdecor to load nowhere.
func probeSession() linuxSession {
	session := linuxSession{waylandDisplay: os.Getenv("WAYLAND_DISPLAY"), display: os.Getenv("DISPLAY")}
	if session.waylandDisplay != "" {
		session.compositorAnswered, session.globals = probeWayland()
	}
	return session
}

// nativeState is what Linux's window system and input source share: on
// Wayland the connection to the compositor. X11 shares nothing yet, until
// its windows are built.
type nativeState struct {
	wayland waylandConnection
}

// startSystem starts p's window system on the main thread: on Wayland it
// connects to the compositor and binds its globals. X11 makes nothing yet,
// until its windows are built.
func startSystem(p *Plugin) error {
	if p.system == platform.WindowSystemWayland {
		return p.native.wayland.connect()
	}
	return nil
}

// stopSystem stops p's window system on the main thread: on Wayland it
// destroys the windows left open and disconnects. X11 closes nothing yet,
// until its windows are built.
func stopSystem(p *Plugin) {
	if p.system == platform.WindowSystemWayland {
		p.native.wayland.disconnect()
	}
}
