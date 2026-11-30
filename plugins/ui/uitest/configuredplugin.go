package uitest

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/ui"
)

// configuredPlugin is ui, initialized with the config the harness was spawned with
// in place of the kernel's, which rendertest's harness fills for its own plugins
// alone.
type configuredPlugin[ID comparable] struct {
	*ui.Plugin[ID]
	config *ui.Config
}

// Init initializes ui with the harness's config.
func (p configuredPlugin[ID]) Init(configurator *kernel.Configurator, _ any) error {
	return p.Plugin.Init(configurator, p.config)
}
