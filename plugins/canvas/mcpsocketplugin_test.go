package canvas_test

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// mcpSocketPlugin declares mcp's socket in the broker's place and keeps it,
// so a test reads what canvas bound to it.
type mcpSocketPlugin struct {
	testPlugin
	socket kernel.Socket[capability.Socket]
}

func (*mcpSocketPlugin) Name() kernel.PluginName { return "mcp" }

func (p *mcpSocketPlugin) Init(configurator *kernel.Configurator, _ any) error {
	p.socket = configurator.DeclareSocket[capability.Socket](true)
	return nil
}
