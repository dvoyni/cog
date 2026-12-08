//go:build amd64 || arm64

package host

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// nativeState is what Android's window system keeps of its one window:
// platform's name for it, the zero Window while none is open, whether Pump
// reported it open, the native window it last reported as its handle, 0
// while none or an empty one, the loss of the native window whose empty
// handle it reported and platform has not released, its window 0 for none,
// and the sizes and the safe area it last reported of it; and what the input
// source's next AppendChanges reports, in the order the pump decoded it, and
// whether AppendChanges was ever called.
type nativeState struct {
	window           platform.Window
	openReported     bool
	reportedHandle   uintptr
	unreleased       androidRecord
	reportedSizes    androidSizes
	reportedSafeArea platform.Rect
	inputChanges     []input.Change
	inputCollected   bool
}

// bindSystem binds Android's window system to platform.WindowsSocket and its
// input source to input.KeyboardMouseSocket, over p, which runs over
// platform.WindowSystemAndroid, and the on-screen keyboard to
// platform.OnScreenKeyboardSocket, makes the kernel's logger the one a native
// window's late release is logged through, and config's SessionEndTimeout
// how long an activity's finishing the game did not ask for is held. It
// fails no spawn.
func bindSystem(configurator *kernel.Configurator, p *Plugin, config *Config) error {
	p.system = platform.WindowSystemAndroid
	shownWindow.logger.Store(configurator.Logger())
	endingProgram.timeout.Store(int64(config.SessionEndTimeout))
	configurator.BindSocket(kernel.Fill[platform.WindowsSocket](androidWindows{unbuiltWindows: newUnbuiltWindows("Android"), plugin: p}))
	configurator.BindSocket(kernel.Fill[input.KeyboardMouseSocket](androidInput{plugin: p}))
	configurator.BindSocket(kernel.Fill[platform.OnScreenKeyboardSocket](androidOnScreenKeyboard{}))
	return nil
}

// startSystem does nothing: the activity's native window is the process's,
// told by NativeActivity's callbacks whether or not a plugin runs.
func startSystem(*Plugin) error { return nil }

// stopSystem forgets p's window and what the plugin reported of it,
// releasing the native window whose empty handle it reported, and leaving
// the activity's current native window as it is.
func stopSystem(p *Plugin) { forgetWindow(&p.native) }
