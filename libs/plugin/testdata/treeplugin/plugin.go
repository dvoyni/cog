// Package treeplugin is libs/plugin's test plugin: it does nothing in a kernel,
// and carries a redist tree with a file in every platform folder and kind, so
// that the tests find each.
package treeplugin

import "github.com/dvoyni/cog/kernel"

// PluginName is the plugin's name.
const PluginName kernel.PluginName = "treeplugin"

// Plugin carries the tree beside this file. It has no Config. Its methods have
// value receivers, so the methods of *Plugin are wrappers Go generates, which
// libs/plugin skips when it looks for this file's folder.
type Plugin struct{}

// NewPlugin returns the plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none.
func (Plugin) Dependencies() []kernel.PluginName { return nil }

// Init does nothing.
func (Plugin) Init(*kernel.Configurator, any) error { return nil }

// Start does nothing.
func (Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (Plugin) Destroy() error { return nil }
