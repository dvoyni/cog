//go:build windows || linux || darwin

package steamworkshop

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/storefront"
)

// boundSockets are what the plugin bound, as the plugins declaring storefront's
// and platform's sockets get them: the last binding's answer of each.
type boundSockets struct {
	backend   storefront.BackendSocket
	keyboard  platform.OnScreenKeyboardSocket
	urlOpener platform.URLSocket
}

// spawn spawns a kernel listing before, the plugin over steam with config,
// and a plugin declaring the sockets the plugin binds, and answers what it
// bound and Spawn's error. The supervisor quits when the test ends. It calls
// no t.Fatal, so a test may call it from any goroutine.
func spawn(t *testing.T, config Config, steam *fakeSteam, before ...kernel.Plugin) (boundSockets, error) {
	var bound boundSockets
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(supervisor.Terminate)
	plugins := slices.Concat(before, []kernel.Plugin{&Plugin{loadSteamAPI: steam.load}, &socketDeclarer{bound: &bound}})
	_, err := supervisor.Spawn(map[kernel.PluginName]any{PluginName: &config}, 1, plugins...)
	return bound, err
}

// mustSpawn spawns the plugin over steam with config, in the process as the
// test's calls so far left it, listed after a system's plugin whose URL
// opener is steam's Open, as a game lists it after host, and answers what it
// bound, failing the test on an error.
func mustSpawn(t *testing.T, config Config, steam *fakeSteam) boundSockets {
	t.Helper()
	bound, err := spawn(t, config, steam, systemURLPlugin{opener: steam})
	if err != nil {
		t.Fatalf("Spawn answered %v", err)
	}
	return bound
}

// systemURLPlugin binds platform's URL socket as a system's plugin, such as
// host, does: with kernel.Fill of opener.
type systemURLPlugin struct {
	opener platform.URLSocket
}

func (systemURLPlugin) Name() kernel.PluginName { return "system" }

func (systemURLPlugin) Dependencies() []kernel.PluginName { return nil }

func (p systemURLPlugin) Init(c *kernel.Configurator, _ any) error {
	c.BindSocket(kernel.Fill(p.opener))
	return nil
}

func (systemURLPlugin) Start(*kernel.Kernel) error { return nil }

func (systemURLPlugin) Stop(*kernel.Kernel) error { return nil }

func (systemURLPlugin) Destroy() error { return nil }

// socketDeclarer declares storefront's and platform's sockets the plugin
// binds, each optional, as storefront and platform do, and puts in bound
// what each answers once the bindings resolve.
type socketDeclarer struct {
	bound     *boundSockets
	backend   kernel.ExclusiveSocket[storefront.BackendSocket]
	keyboard  kernel.ExclusiveSocket[platform.OnScreenKeyboardSocket]
	urlOpener kernel.ExclusiveSocket[platform.URLSocket]
}

func (*socketDeclarer) Name() kernel.PluginName { return "declarer" }

func (*socketDeclarer) Dependencies() []kernel.PluginName { return nil }

func (d *socketDeclarer) Init(c *kernel.Configurator, _ any) error {
	d.backend = c.DeclareExclusiveSocket[storefront.BackendSocket](true)
	d.keyboard = c.DeclareExclusiveSocket[platform.OnScreenKeyboardSocket](true)
	d.urlOpener = c.DeclareExclusiveSocket[platform.URLSocket](true)
	return nil
}

func (d *socketDeclarer) Start(*kernel.Kernel) error {
	d.bound.backend = d.backend.Get()
	d.bound.keyboard = d.keyboard.Get()
	d.bound.urlOpener = d.urlOpener.Get()
	return nil
}

func (*socketDeclarer) Stop(*kernel.Kernel) error { return nil }

func (*socketDeclarer) Destroy() error { return nil }
