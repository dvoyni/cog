package ecs

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// PluginName is the ECS plugin's name.
const PluginName kernel.PluginName = "ecs"

// Plugin is the ECS. It is built empty, as every plugin is: worlds are
// registered by the plugins that use them, given after it. It binds mcp's
// capabilities world, entity, spawn, despawn and update, which an agent calls
// as ecs_world, ecs_entity, ecs_spawn, ecs_despawn and ecs_update, when a
// plugin declares mcp's socket.
type Plugin struct {
	// worlds is every world registered in the kernel, which RegisterWorld
	// adds to through the registry and ecs's capabilities find worlds in.
	worlds worldList
}

// registry is the ECS's kernel resource, which RegisterWorld finds to know
// the ECS plugin is initialized, and through which it adds each world to the
// plugin's list.
type registry struct {
	worlds *worldList
}

// NewPlugin returns the ECS plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies answers none: the ECS reads no other plugin's resource.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init installs the registry, and binds the read-only capabilities world,
// entity and query and the writes spawn, despawn and update with
// BindSocketIfDeclared, so a kernel that lists no mcp drops them.
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	configurator.InitResource(&registry{worlds: &p.worlds})
	capabilities := agentCapabilities{plugin: p}
	configurator.BindSocketIfDeclared(capability.Func(worldCapabilityName, worldDescription, capabilities.answerWorld, capability.ReadOnly()))
	configurator.BindSocketIfDeclared(capability.Func(entityCapabilityName, entityDescription, capabilities.answerEntity, capability.ReadOnly()))
	configurator.BindSocketIfDeclared(capability.Func(queryCapabilityName, queryDescription, capabilities.answerQuery, capability.ReadOnly()))
	configurator.BindSocketIfDeclared(capability.Func(spawnCapabilityName, spawnDescription, capabilities.answerSpawn))
	configurator.BindSocketIfDeclared(capability.Func(despawnCapabilityName, despawnDescription, capabilities.answerDespawn))
	configurator.BindSocketIfDeclared(capability.Func(updateCapabilityName, updateDescription, capabilities.answerUpdate))
	return nil
}

// Start does nothing: the ECS publishes nothing of its own accord.
func (*Plugin) Start(kernel *kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(kernel *kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
