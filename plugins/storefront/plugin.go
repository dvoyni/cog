package storefront

import (
	"cmp"
	"fmt"
	"time"

	"github.com/dvoyni/cog/kernel"
)

// PluginName is storefront's plugin name.
const PluginName kernel.PluginName = "storefront"

// defaultStoreInterval is Config.StoreInterval when it is zero.
const defaultStoreInterval = 5 * time.Second

// Config is storefront's part of the kernel's config, under PluginName.
type Config struct {
	// StoreInterval is the shortest gap between two uploads; zero means 5 s.
	StoreInterval time.Duration
}

// Plugin is storefront: it declares the BackendSocket a backend binds, and
// installs Tasks and the Storefront resource. It publishes nothing and
// subscribes to nothing.
type Plugin struct{}

// NewPlugin returns storefront.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none. A plugin that uses storefront is listed after it,
// since its Init reads storefront's resources.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init declares the required BackendSocket, so a kernel no backend binds
// panics in Spawn, and installs the Storefront resource and Tasks, Pump
// registered and scheduled nowhere. A config of another type than *Config, or
// a negative StoreInterval, is a composition error, and panics.
func (*Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	if pluginConfig.StoreInterval < 0 {
		panic(fmt.Sprintf("storefront: Config.StoreInterval is %v, and it may not be negative", pluginConfig.StoreInterval))
	}
	configurator.InitResource[Storefront](newBoundStorefront(
		configurator.DeclareExclusiveSocket[BackendSocket](false),
		configurator.Logger(),
		cmp.Or(pluginConfig.StoreInterval, defaultStoreInterval),
	))
	configurator.InitResource(Tasks{Pump: configurator.RegisterTask1(pump)})
	return nil
}

// Start does nothing: the backend's socket resolves before any Start, so the
// Storefront resource answers from any job scheduled from here on.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
