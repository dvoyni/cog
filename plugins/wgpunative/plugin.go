//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"sync"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// PluginName is the wgpunative plugin's name.
const PluginName kernel.PluginName = "wgpunative"

// Plugin is the wgpunative plugin. Its Init loads wgpu-native and binds
// gfx.BackendSocket to an instance of its own over the plugin, which holds
// what the instance and its adapters share.
type Plugin struct {
	// config is a copy of the Config Init was given.
	config Config
	// logger is the kernel's, which each device's uncaptured errors go to.
	logger *kernel.Logger
	// mutex is held by every call the instance, its adapters and the
	// windows' surfaces make, through caller: the adapter's request, its
	// device's, their releases, and each surface's creation, configuration,
	// acquire, present and release. It guards surfaces too.
	mutex sync.Mutex
	// caller makes those calls, freed at the instance's Release.
	caller wgpu.Caller
	// instance is wgpu-native's instance, created at the first adapter
	// request, zero until then and after the instance's Release.
	instance wgpu.Instance
	// surfaces holds each window's surface, from its CreateSurface to its
	// ReleaseSurface.
	surfaces map[platform.Window]*surface
}

// Config is the wgpunative plugin's part of the kernel's config, under
// PluginName.
type Config struct {
	// LibraryDir is the folder wgpu-native is loaded from, the plugin joining
	// the system's file name to it: wgpu_native.dll, libwgpu_native.so or
	// libwgpu_native.dylib. Empty, or a folder without it, loads the copy
	// beside the executable, or in a .app's Contents/Frameworks, or else the
	// copy the build embeds, written once to the user's cache folder; a build
	// tagged nolibraries embeds none.
	LibraryDir string
	// Backend is the graphics API the adapter is requested on: Vulkan, Metal
	// or DX12. Zero is wgpu-native's choice among them. GL, the browser's
	// WebGPU and gfx.BackendSoftware are never chosen: asking for one fails
	// the adapter's request.
	Backend gfx.Backend
	// HardwareAdapterOnly fails the adapter's request where Backend finds no
	// hardware adapter, an adapter whose type is CPU counting as none: Vulkan
	// lists lavapipe beside the GPUs, and answers it where it is the only
	// device. Unset, the request answers the software adapter where there is
	// no hardware: that CPU adapter, or else the one it asks for again, WARP
	// on DX12; Metal has none.
	HardwareAdapterOnly bool
	// FrameLatency is the most frames each window's surface queues ahead of
	// the display, wgpu's desired maximum frame latency. Zero is 2, wgpu's
	// default.
	FrameLatency uint32
}

// NewPlugin returns the wgpunative plugin.
func NewPlugin() *Plugin { return &Plugin{surfaces: map[platform.Window]*surface{}} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names gfx, whose BackendSocket Init binds and whose Tasks it
// pins.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{gfx.PluginName}
}

// Init loads wgpu-native, once for the process, from where Config.LibraryDir
// says, and fails the spawn with an error naming the file when it finds none,
// when the file is another version than v29.0.1.1, or when another file is
// already loaded. It then binds an instance to gfx.BackendSocket, and pins to
// the main thread gfx's tasks that touch a surface or the device's lifetime:
// the surfaces' creation, configuration, acquire, present and releases, and
// the device's recovery and release. A config of another type than *Config
// is a composition error, and panics.
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	p.config = *kernel.PluginConfigOrDefault[Config](config)
	if err := wgpu.Load(p.config.LibraryDir); err != nil {
		return err
	}
	p.logger = configurator.Logger()
	configurator.BindSocket(kernel.Fill[gfx.BackendSocket](instance{plugin: p}))
	tasks, _ := configurator.Resource[gfx.Tasks]()
	configurator.PinToMainThread(tasks.CreateSurface)
	configurator.PinToMainThread(tasks.ConfigureSurfaces)
	configurator.PinToMainThread(tasks.AcquireFramebuffers)
	configurator.PinToMainThread(tasks.PresentFramebuffers)
	configurator.PinToMainThread(tasks.ReleaseSurface)
	configurator.PinToMainThread(tasks.ReleaseOpenSurfaces)
	configurator.PinToMainThread(tasks.RecoverDevice)
	configurator.PinToMainThread(tasks.ReleaseDevice)
	return nil
}

// Start does nothing: the instance is created at gfx's adapter request.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing: gfx releases the device and the instance.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing: wgpu-native stays loaded for the process.
func (*Plugin) Destroy() error { return nil }
