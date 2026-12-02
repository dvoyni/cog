package rendertest_test

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// callerPlugin stands in for mcp: it makes a capability.Caller in Init, which
// declares mcp's socket, so render binds its capabilities as it does in a game
// that lists mcp, and calls none.
type callerPlugin struct{}

func (*callerPlugin) Name() kernel.PluginName { return "mcp" }

func (*callerPlugin) Dependencies() []kernel.PluginName { return nil }

func (*callerPlugin) Init(configurator *kernel.Configurator, _ any) error {
	capability.NewCaller(configurator)
	return nil
}

func (*callerPlugin) Start(*kernel.Kernel) error { return nil }

func (*callerPlugin) Stop(*kernel.Kernel) error { return nil }

func (*callerPlugin) Destroy() error { return nil }
