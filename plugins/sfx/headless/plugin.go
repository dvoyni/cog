package headless

import (
	"cmp"
	"fmt"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/sfx"
)

// PluginName is the headless backend's plugin name, its path under plugins.
const PluginName kernel.PluginName = "sfx/headless"

// defaultSampleRate is the rate the device reports when Config.SampleRate is
// zero.
const defaultSampleRate = 48000

// Config is the headless backend's part of the kernel's config, under
// PluginName. Its zero value is the default.
type Config struct {
	// SampleRate is the rate the device reports, so a test can assert a rate
	// with no device. Zero means 48000; a negative rate is a composition
	// error, and Init panics.
	SampleRate int
	// TakeBackend, when it is not nil, is handed the backend Init binds,
	// from Init, so a test reaches it.
	TakeBackend func(*Backend)
}

// Plugin is the headless backend's plugin: its Init binds sfx.BackendSocket
// to a Backend that plays nothing.
type Plugin struct{}

// NewPlugin returns the headless backend's plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none: binding sfx's socket is no dependency, since
// bindings resolve after every Init, and Init reads no other plugin's
// resource.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init makes a Backend whose device reports Config.SampleRate, binds
// sfx.BackendSocket to it with kernel.Fill, refusing a backend bound before,
// and hands it to Config.TakeBackend. A config of another type than *Config,
// or a negative SampleRate, is a composition error, and panics.
func (*Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	if pluginConfig.SampleRate < 0 {
		panic(fmt.Sprintf("headless: Config.SampleRate is %d, and it may not be negative", pluginConfig.SampleRate))
	}
	backend := newBackend(cmp.Or(pluginConfig.SampleRate, defaultSampleRate))
	configurator.BindSocket(kernel.Fill[sfx.BackendSocket](backend))
	if pluginConfig.TakeBackend != nil {
		pluginConfig.TakeBackend(backend)
	}
	return nil
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
