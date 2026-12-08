//go:build amd64 || arm64

package host

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/host/internal/appkit"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// bindSystem loads AppKit, failing the spawn where it cannot, and binds
// macOS's window system to platform.WindowsSocket and its input source to
// input.KeyboardMouseSocket, both over p, which runs over
// platform.WindowSystemMacOS, holding a session end for config's
// SessionEndTimeout. It ignores config's LinuxWindowSystem.
func bindSystem(configurator *kernel.Configurator, p *Plugin, config *Config) error {
	if err := appkit.Load(); err != nil {
		return err
	}
	p.system = platform.WindowSystemMacOS
	p.native.sessionEnd = sessionEnd{timeout: config.SessionEndTimeout}
	configurator.BindSocket(kernel.Fill[platform.WindowsSocket](appKitWindows{unbuiltWindows: newUnbuiltWindows("macOS"), plugin: p}))
	configurator.BindSocket(kernel.Fill[input.KeyboardMouseSocket](appKitInput{plugin: p}))
	return nil
}

// nativeState is what macOS's window system and input source share.
type nativeState struct {
	// windows is every window open, in the order they opened.
	windows []appKitWindow
	// lastTag is the tag the last window opened was given, each window's
	// delegate telling its notices by its own.
	lastTag uintptr
	// pointer is the tag of the window the pointer last entered, 0 while
	// it is in none.
	pointer uintptr
	// opened is the windows opened since the last pump, reported by the
	// next.
	opened []platform.WindowChange
	// closedLayers are the layers of the windows closed since the last pump,
	// and releasedLayers those of the windows closed before it, which the
	// next pump releases: gfx lets go of a window's surface as platform
	// publishes its close, after the pump that follows it.
	closedLayers, releasedLayers []uintptr
	// inputChanges is what the input source's next AppendChanges reports, in
	// the order the pump read it, and inputCollected whether AppendChanges
	// has run once, before which nothing is kept.
	inputChanges   []input.Change
	inputCollected bool
	// labels are the labels of the current keyboard layout, by key, as the
	// pump last read them.
	labels [input.KeyMouseLeft]rune
	// sessionEnd is the end of the user's session the system waits on.
	sessionEnd sessionEnd
}

// startSystem starts macOS for p, on the main thread, making the
// application, which every kernel of the process shares, and reading the
// keyboard layout's labels.
func startSystem(p *Plugin) error {
	appkit.StartApplication()
	p.native.readLabels()
	return nil
}

// stopSystem stops macOS for p, on the main thread, closing every window it
// left open and releasing every layer it made, and letting a session end it
// held proceed, which ends the process. The application stays, for the next
// kernel of the process.
func stopSystem(p *Plugin) {
	state := &p.native
	for index, open := range state.windows {
		state.windows[index].releaseCursor()
		open.native.Close()
		state.closedLayers = append(state.closedLayers, open.native.Layer())
	}
	state.windows, state.opened = nil, nil
	state.releaseLayers()
	state.releaseLayers()
	if state.sessionEnd.proceed(0) {
		appkit.EndSession()
	}
}

// releaseLayers releases the layers of the windows closed before the last
// pump, and keeps those closed since for the next call.
func (state *nativeState) releaseLayers() {
	for _, layer := range state.releasedLayers {
		appkit.Release(layer)
	}
	state.releasedLayers, state.closedLayers = state.closedLayers, state.releasedLayers[:0]
}
