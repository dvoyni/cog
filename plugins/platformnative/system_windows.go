//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// bindSystem binds Windows's window system to platform.WindowsSocket and its
// input source to input.KeyboardMouseSocket, both over p, which runs over
// platform.WindowSystemWindows. It ignores config's LinuxWindowSystem, and
// fails no spawn.
func bindSystem(configurator *kernel.Configurator, p *Plugin, _ *Config) error {
	p.system = platform.WindowSystemWindows
	configurator.BindSocket[platform.WindowsSocket](win32Windows{unbuiltWindows: newUnbuiltWindows("Windows"), plugin: p})
	configurator.BindSocket[input.KeyboardMouseSocket](win32Input{plugin: p})
	return nil
}

// startSystem starts Windows for p, on the main thread, making the window
// class. Nothing is made yet, until Windows's windows are built.
func startSystem(*Plugin) error { return nil }

// stopSystem stops Windows for p, on the main thread, closing the window
// class. Nothing is closed yet, until Windows's windows are built.
func stopSystem(*Plugin) {}

// nativeState is what Windows's window system and input source share, nothing
// until Windows's windows are built.
type nativeState struct{}
