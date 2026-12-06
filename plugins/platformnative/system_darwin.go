//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// bindSystem binds macOS's window system to platform.WindowsSocket and its
// input source to input.KeyboardMouseSocket, both over p, which runs over
// platform.WindowSystemMacOS. It ignores config's LinuxWindowSystem, and fails
// no spawn.
func bindSystem(configurator *kernel.Configurator, p *Plugin, _ *Config) error {
	p.system = platform.WindowSystemMacOS
	configurator.BindSocket[platform.WindowsSocket](appKitWindows{unbuiltWindows: newUnbuiltWindows("macOS"), plugin: p})
	configurator.BindSocket[input.KeyboardMouseSocket](appKitInput{plugin: p})
	return nil
}

// startSystem starts macOS for p, on the main thread, making the application.
// Nothing is made yet, until macOS's windows are built.
func startSystem(*Plugin) error { return nil }

// stopSystem stops macOS for p, on the main thread, closing the application.
// Nothing is closed yet, until macOS's windows are built.
func stopSystem(*Plugin) {}

// systemState is what macOS's window system shares with its input source:
// nothing yet, until its windows are built.
type systemState struct{}
