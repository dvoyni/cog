//go:build amd64 || arm64

package host

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// nativeState is what Android's window system keeps of its one window:
// platform's name for it, the zero Window while none is open, whether Pump
// reported it open and its first native handle, and the sizes it last
// reported of it.
type nativeState struct {
	window         platform.Window
	openReported   bool
	handleReported bool
	reportedSizes  androidSizes
}

// bindSystem binds Android's window system to platform.WindowsSocket, over p,
// which runs over platform.WindowSystemAndroid. It binds no input source yet,
// ignores config, and fails no spawn.
func bindSystem(configurator *kernel.Configurator, p *Plugin, _ *Config) error {
	p.system = platform.WindowSystemAndroid
	configurator.BindSocket(kernel.Fill[platform.WindowsSocket](androidWindows{unbuiltWindows: newUnbuiltWindows("Android"), plugin: p}))
	return nil
}

// startSystem does nothing: the activity's native window is the process's,
// told by NativeActivity's callbacks whether or not a plugin runs.
func startSystem(*Plugin) error { return nil }

// stopSystem forgets p's window and what the plugin reported of it, leaving
// the activity's native window as it is.
func stopSystem(p *Plugin) { p.native = nativeState{} }
