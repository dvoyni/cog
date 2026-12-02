package mcp_test

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// bindingProvider is a fake providing plugin whose Init runs bind, for a test
// whose capabilities are its own.
type bindingProvider struct {
	name kernel.PluginName
	bind func(c *kernel.Configurator)
}

func (p bindingProvider) Name() kernel.PluginName { return p.name }

func (bindingProvider) Dependencies() []kernel.PluginName { return nil }

func (p bindingProvider) Init(c *kernel.Configurator, _ any) error {
	p.bind(c)
	return nil
}

func (bindingProvider) Start(*kernel.Kernel) error { return nil }

func (bindingProvider) Stop(*kernel.Kernel) error { return nil }

func (bindingProvider) Destroy() error { return nil }

// bindAnswer answers a bind binding a Task named name, described by
// description, of requests Req and responses Resp, with options, which
// answers the zero response.
func bindAnswer[Req, Resp any](name, description string, options ...capability.Option) func(c *kernel.Configurator) {
	return func(c *kernel.Configurator) {
		c.BindSocketIfDeclared(capability.Task(c, name, description,
			func(*kernel.Access) func(k *kernel.Kernel, request Req) (Resp, error) {
				return func(k *kernel.Kernel, request Req) (Resp, error) {
					var response Resp
					return response, nil
				}
			}, options...))
	}
}
