// Package gogpu is the plugin that gives a Cog kernel a real GPU: it
// implements gfx's backend over our gogpu fork, driving the fork's HostLoop
// from the kernel's main thread.
package gogpu

import (
	"runtime"
	"sync"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	host "github.com/dvoyni/gogpu"
)

// PluginName is the gogpu plugin's name.
const PluginName kernel.PluginName = "gogpu"

// Plugin is the gogpu plugin. Its Init binds gfx.BackendSocket,
// platform.WindowsSocket and input.KeyboardMouseSocket to an instance, a
// window system and an input source of its own, each over the plugin, which
// holds what they share, platform.OnScreenKeyboardSocket to the windows'
// keyboard, which Android alone opens, and platform.URLSocket to a URL
// opener: the instance starts the
// fork's HostLoop at gfx's adapter request and stops it at gfx's release of
// the instance, which Init pins to the main thread.
type Plugin struct {
	// loop is the fork's HostLoop, which the instance starts at the adapter
	// request; nil before it and after the instance's Release.
	loop *host.HostLoop
	// app is the fork's App the loop drives, which labels the keys; nil while
	// loop is.
	app *host.App
	// nativeSystem is the window system the loop opens its windows in, as
	// the instance works it out when it starts the loop.
	nativeSystem platform.WindowSystem
	// adapter is the adapter the instance answered when it started the loop,
	// which it answers again to a recovery's request; nil while loop is.
	adapter *adapter
	// windows maps each window the window system opened to gogpu's; the
	// instance makes it with the loop, and the device reads it.
	windows map[platform.Window]*host.Window
	// windowsMutex is held while windows is made, changed and forgotten, and
	// by the on-screen keyboard as it reads it, from any thread; the rest
	// read it unlocked, on the main thread or under gfx's locks, where it does
	// not change. coveredAreas is read and written under it alone.
	windowsMutex sync.Mutex
	// coveredAreas holds the area the on-screen keyboard covers in each open
	// window, in window space, as gogpu's insets last told it: empty while
	// the keyboard is closed. The instance makes it with windows.
	coveredAreas map[platform.Window]platform.Rect
	// monitors holds what the monitor each open window is on measures, as
	// gogpu last answered it, for each window whose monitor gogpu can tell;
	// the instance makes it with windows.
	monitors map[platform.Window]platform.MonitorMetrics
	// changes is what the window system's next Pump reports, in the order it
	// happened.
	changes []platform.WindowChange
	// inputChanges is what the input source's next AppendChanges reports, the
	// focus changes among the keys, in the order it happened.
	inputChanges []input.Change
	// pumpedInputChangeCount is how many of inputChanges the last Pump left
	// for AppendChanges, and inputCollected whether AppendChanges was ever
	// called.
	pumpedInputChangeCount int
	inputCollected         bool
}

// Config is the gogpu plugin's part of the kernel's config, under
// PluginName.
type Config struct {
	// Backend is the graphics API the adapter is requested on. Zero is
	// gogpu's choice on this system, GL excluded: Metal on macOS, Vulkan
	// elsewhere. GL and the browser's WebGPU are never chosen: asking for
	// either fails the adapter's request.
	Backend gfx.Backend
	// MainWindow is the window opened at start, through platform's
	// WindowManager like any other. The zero entry opens none.
	MainWindow platform.WindowEntry
	// HardwareAdapterOnly fails the adapter's request where Backend finds no
	// hardware adapter, as on a machine with no GPU. Unset, the request
	// answers wgpu's software adapter there, which draws on the CPU, many
	// times slower; its AdapterInfo's DeviceType is gfx.DeviceTypeCPU.
	HardwareAdapterOnly bool
}

// NewPlugin returns the gogpu plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names gfx, whose Tasks Init pins, and platform, whose
// WindowManager it opens the main window in. input is listed too, before it or
// after: Spawn panics when no plugin declares the socket Init binds.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{gfx.PluginName, platform.PluginName}
}

// Init binds an instance to gfx.BackendSocket, a window system to
// platform.WindowsSocket, its input source to input.KeyboardMouseSocket, the
// windows' keyboard, which Android alone opens, to
// platform.OnScreenKeyboardSocket and a URL
// opener to platform.URLSocket, over package desktop on Windows, macOS and
// Linux and over JNI on Android, and pins to the main thread gfx's tasks the HostLoop or the OS requires
// there: acquire and present, which begin and end frames through the HostLoop, the device's recovery and release, and on
// Windows the surfaces' configure, and on Vulkan their release. It then opens
// Config.MainWindow in platform's WindowManager, which the first
// ProcessEvents run applies. A config of another type than *Config is a
// composition error, and panics.
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	gogpuConfig := kernel.PluginConfigOrDefault[Config](config)
	configurator.BindSocket[gfx.BackendSocket](instance{plugin: p, config: *gogpuConfig})
	configurator.BindSocket[platform.WindowsSocket](windowSystem{plugin: p})
	configurator.BindSocket[input.KeyboardMouseSocket](inputSource{plugin: p})
	configurator.BindSocket[platform.OnScreenKeyboardSocket](onScreenKeyboard{plugin: p})
	configurator.BindSocket[platform.URLSocket](urlOpener{})
	tasks, _ := configurator.Resource[gfx.Tasks]()
	configurator.PinToMainThread(tasks.AcquireFramebuffers)
	configurator.PinToMainThread(tasks.PresentFramebuffers)
	configurator.PinToMainThread(tasks.RecoverDevice)
	configurator.PinToMainThread(tasks.ReleaseDevice)
	if runtime.GOOS == "windows" {
		configurator.PinToMainThread(tasks.ConfigureSurfaces)
		if gogpuConfig.Backend != gfx.BackendDX12 {
			configurator.PinToMainThread(tasks.ReleaseSurface)
			configurator.PinToMainThread(tasks.ReleaseOpenSurfaces)
		}
	}
	if gogpuConfig.MainWindow != (platform.WindowEntry{}) {
		manager, _ := configurator.Resource[*platform.WindowManager]()
		manager.Open(gogpuConfig.MainWindow)
	}
	return nil
}

// Start does nothing: the HostLoop starts at gfx's adapter request.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing: the HostLoop stops at gfx's release of the instance.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
