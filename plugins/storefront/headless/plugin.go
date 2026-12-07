package headless

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/storefront"
)

// PluginName is the headless plugin's name, its path.
const PluginName kernel.PluginName = "storefront/headless"

// Config is the headless plugin's part of the kernel's config, under
// PluginName.
type Config struct {
	// TakeBackend is handed the backend the plugin binds, from its Init, so
	// that whoever set it, such as a test, reaches it; nil hands it to nobody.
	TakeBackend func(backend *Backend)
}

// Plugin binds storefront's BackendSocket to a Backend, over no storefront.
// It installs no resource, publishes nothing and subscribes to nothing.
type Plugin struct{}

// NewPlugin returns the headless plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none: storefront's socket is bound once every Init has
// run, wherever the plugin is listed.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init fills storefront's BackendSocket with a Backend, and hands it to
// Config.TakeBackend when it is set. Another backend bound before it fails
// the spawn, as kernel.Fill refuses a bound socket. A config of another type
// than *Config is a composition error, and panics.
func (*Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	backend := &Backend{}
	configurator.BindSocket(kernel.Fill[storefront.BackendSocket](backend))
	if pluginConfig.TakeBackend != nil {
		pluginConfig.TakeBackend(backend)
	}
	return nil
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing: storefront closes the backend.
func (*Plugin) Destroy() error { return nil }
