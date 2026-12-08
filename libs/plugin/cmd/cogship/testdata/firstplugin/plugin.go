// Package firstplugin is one of cogship's test plugins: it does nothing in a
// kernel, and carries a redist tree, a licence notice for every system, a
// library for each of windows, linux, darwin and android, and one for windows
// on arm64 alone, which cogship lays beside the test game or in its APK.
package firstplugin

import "github.com/dvoyni/cog/kernel"

// PluginName is the plugin's name.
const PluginName kernel.PluginName = "firstplugin"

// Plugin carries the tree beside this file. It has no Config.
type Plugin struct{}

// NewPlugin returns the plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init does nothing.
func (*Plugin) Init(*kernel.Configurator, any) error { return nil }

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
