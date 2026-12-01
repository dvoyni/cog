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
type Plugin struct {
	// state is what the Storefront resource's value works on, kept for
	// Destroy to make the last upload and close the backend through; the
	// plugin never holds the resource.
	state *boundStorefront
	// started is whether Start ran, so that Destroy leaves the backend alone
	// after a spawn that failed before it.
	started bool
}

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
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	if pluginConfig.StoreInterval < 0 {
		panic(fmt.Sprintf("storefront: Config.StoreInterval is %v, and it may not be negative", pluginConfig.StoreInterval))
	}
	p.state = newBoundStorefront(
		configurator.DeclareExclusiveSocket[BackendSocket](false),
		configurator.Logger(),
		cmp.Or(pluginConfig.StoreInterval, defaultStoreInterval),
	)
	configurator.InitResource[Storefront](p.state)
	configurator.InitResource(Tasks{Pump: configurator.RegisterTask1(pump)})
	return nil
}

// Start only notes that the spawn got this far, for Destroy: the backend's
// socket resolves before any Start, so the Storefront resource answers from
// any job scheduled from here on.
func (p *Plugin) Start(*kernel.Kernel) error {
	p.started = true
	return nil
}

// Stop does nothing: a beat published after it may still run a job that
// unlocks something, which Destroy uploads.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy ends the backend, after the kernel's last job: it uploads once if
// something is pending, whatever Config.StoreInterval says and never trying
// again, and then calls the backend's Close, the last call it gets. It takes
// no lock, since no job runs. A failed upload is warned of as the pump warns
// of one, and Destroy answers nil. After a spawn that failed before Start,
// Destroy does neither, and the backend stays open.
func (p *Plugin) Destroy() error {
	if p.started {
		p.state.destroy()
	}
	return nil
}
