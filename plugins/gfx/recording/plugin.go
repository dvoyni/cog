package recording

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
)

// PluginName is the recording plugin's name.
const PluginName kernel.PluginName = "gfx/recording"

// Config is the recording plugin's part of the kernel's config, under
// PluginName.
type Config struct {
	// TakeInstance is handed the Instance Init binds, from Init, before any
	// plugin's Start: a test keeps it to read its recording and queue
	// answers, and may enable its timestamps or disable its recording there,
	// before gfx requests the adapter. Nil hands it to no one.
	TakeInstance func(instance *Instance)
}

// Plugin is the recording plugin: its Init binds gfx.BackendSocket to an
// Instance of its own, which draws nothing and records every call gfx makes.
type Plugin struct{}

// NewPlugin returns the recording plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none: the plugin reads no resource, and binds gfx's
// socket, which resolves after every Init.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init makes an Instance with an empty recording, hands it to
// Config.TakeInstance, and fills gfx.BackendSocket with it, so another
// backend listed beside it, such as wgpunative, fails the spawn naming both.
// A config of another type than *Config is a composition error, and panics.
func (*Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	instance := newInstance()
	if pluginConfig.TakeInstance != nil {
		pluginConfig.TakeInstance(instance)
	}
	configurator.BindSocket(kernel.Fill[gfx.BackendSocket](instance))
	return nil
}

// Start does nothing: gfx requests the adapter from its own Start.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing: gfx releases the device and the instance.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
