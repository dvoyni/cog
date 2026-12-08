package uitest

import "github.com/dvoyni/cog/kernel"

// configuredPlugin is a plugin the harness lists, ui or input/headless,
// initialized with the config the harness gives it in place of the kernel's,
// which rendertest's harness fills for its own plugins alone.
type configuredPlugin struct {
	kernel.Plugin
	config any
}

// Init initializes the plugin with the harness's config.
func (p configuredPlugin) Init(configurator *kernel.Configurator, _ any) error {
	return p.Plugin.Init(configurator, p.config)
}
