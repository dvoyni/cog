package render_test

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// mcpSocketPlugin declares mcp's socket in the broker's place and keeps it,
// so a test reads what render bound to it.
type mcpSocketPlugin struct {
	socket kernel.Socket[capability.Socket]
}

func (*mcpSocketPlugin) Name() kernel.PluginName { return "mcp" }

func (*mcpSocketPlugin) Dependencies() []kernel.PluginName { return nil }

func (p *mcpSocketPlugin) Init(configurator *kernel.Configurator, _ any) error {
	p.socket = configurator.DeclareSocket[capability.Socket](true)
	return nil
}

func (*mcpSocketPlugin) Start(*kernel.Kernel) error { return nil }

func (*mcpSocketPlugin) Stop(*kernel.Kernel) error { return nil }

func (*mcpSocketPlugin) Destroy() error { return nil }
