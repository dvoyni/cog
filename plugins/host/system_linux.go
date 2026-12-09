//go:build !android && (amd64 || arm64)

package host

import (
	"os"
	"slices"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/plugin"
	"github.com/dvoyni/cog/plugins/host/internal/wayland"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// bindSystem picks X11 or Wayland by config's LinuxWindowSystem and the
// start order over the session probeSession finds, and binds that system's
// window system to platform.WindowsSocket, its input source to
// input.KeyboardMouseSocket and its device's sleep to
// platform.DeviceSleepSocket, all over p, whose Wayland connection keeps
// config's PlainLinuxDecorations. It answers the start order's error, which
// fails the spawn.
func bindSystem(configurator *kernel.Configurator, p *Plugin, config *Config) error {
	system, err := startOrder(probeSession(), config.LinuxWindowSystem)
	if err != nil {
		return err
	}
	p.system = system
	p.native.inputMethodTimeout = config.InputMethodTimeout
	if system == platform.WindowSystemX11 {
		configurator.BindSocket(kernel.Fill[platform.WindowsSocket](x11Windows{unbuiltWindows: newUnbuiltWindows("X11"), plugin: p}))
		configurator.BindSocket(kernel.Fill[input.KeyboardMouseSocket](x11Input{plugin: p}))
		configurator.BindSocket(kernel.Fill[platform.DeviceSleepSocket](x11DeviceSleep{plugin: p}))
		return nil
	}
	p.native.wayland.plainDecorations = config.PlainLinuxDecorations
	configurator.BindSocket(kernel.Fill[platform.WindowsSocket](waylandWindows{unbuiltWindows: newUnbuiltWindows("Wayland"), plugin: p}))
	configurator.BindSocket(kernel.Fill[input.KeyboardMouseSocket](waylandInput{plugin: p}))
	configurator.BindSocket(kernel.Fill[platform.DeviceSleepSocket](waylandDeviceSleep{plugin: p}))
	return nil
}

// probeSession answers what the plugin finds of the session at start, which
// the start order picks by: WAYLAND_DISPLAY and DISPLAY as set, and where
// WAYLAND_DISPLAY is, whether a compositor answers there and the globals it
// offers, and where it offers no xdg-decoration, whether the system's
// libdecor loads.
func probeSession() linuxSession {
	session := linuxSession{waylandDisplay: os.Getenv("WAYLAND_DISPLAY"), display: os.Getenv("DISPLAY")}
	if session.waylandDisplay != "" {
		session.compositorAnswered, session.globals = probeWayland()
	}
	if session.compositorAnswered && !slices.Contains(session.globals, decorationGlobal) {
		session.libdecorLoads = wayland.LoadLibdecor() == nil
	}
	return session
}

// nativeState is what Linux's window system and input source share: the
// connection to the X server or to the Wayland compositor, whichever the
// plugin runs over, and how long a key is held for an input method's
// answer, Config's InputMethodTimeout.
type nativeState struct {
	x11                x11Connection
	wayland            waylandConnection
	inputMethodTimeout time.Duration
}

// startSystem starts p's window system on the main thread: it reads the
// windows' icon cogship laid beside the executable, through plugin.Resource,
// on X11 it connects to the X server and opens the Xlib Display*, on Wayland
// it connects to the compositor and binds its globals, and on both it makes
// IBus's input context.
func startSystem(p *Plugin) error {
	icons := readWindowIcons(func(path string) (string, error) { return plugin.Resource(p, path) }, readAppID())
	if p.system == platform.WindowSystemX11 {
		p.native.x11.icons = icons
		if err := p.native.x11.connect(); err != nil {
			return err
		}
		p.native.x11.text.start(&p.native.x11, p.native.inputMethodTimeout)
		return nil
	}
	p.native.wayland.icons = icons
	if err := p.native.wayland.connect(); err != nil {
		return err
	}
	p.native.wayland.startText(p.native.inputMethodTimeout)
	return nil
}

// stopSystem stops p's window system on the main thread: it destroys the
// windows left open, lets the device sleep and disconnects.
func stopSystem(p *Plugin) {
	if p.system == platform.WindowSystemX11 {
		p.native.x11.disconnect()
		return
	}
	p.native.wayland.disconnect()
}
