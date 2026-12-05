//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// PluginName is the wgpunative plugin's name.
const PluginName kernel.PluginName = "wgpunative"

// Plugin is the wgpunative plugin. Its Init loads wgpu-native; it binds no
// socket yet.
type Plugin struct{}

// Config is the wgpunative plugin's part of the kernel's config, under
// PluginName. Backend and HardwareAdapterOnly are read once the plugin binds
// gfx's backend, which it does not yet.
type Config struct {
	// LibraryDir is the folder wgpu-native is loaded from, the plugin joining
	// the system's file name to it: wgpu_native.dll, libwgpu_native.so or
	// libwgpu_native.dylib. Empty, or a folder without it, loads the copy
	// beside the executable, or in a .app's Contents/Frameworks, or else the
	// copy the build embeds, written once to the user's cache folder; a build
	// tagged nolibraries embeds none.
	LibraryDir string
	// Backend is the graphics API the adapter is requested on. Zero is
	// wgpu-native's choice.
	Backend gfx.Backend
	// HardwareAdapterOnly fails the adapter's request where Backend finds no
	// hardware adapter. Unset, the request falls back to the software adapter,
	// WARP or lavapipe, where there is no hardware.
	HardwareAdapterOnly bool
}

// NewPlugin returns the wgpunative plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none: Init reads no other plugin's resource.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init loads wgpu-native, once for the process, from where Config.LibraryDir
// says, and fails the spawn with an error naming the file when it finds none,
// when the file is another version than v29.0.1.1, or when another file is
// already loaded. A config of another type than *Config is a composition
// error, and panics.
func (*Plugin) Init(_ *kernel.Configurator, config any) error {
	return wgpu.Load(kernel.PluginConfigOrDefault[Config](config).LibraryDir)
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing: wgpu-native stays loaded for the process.
func (*Plugin) Destroy() error { return nil }
