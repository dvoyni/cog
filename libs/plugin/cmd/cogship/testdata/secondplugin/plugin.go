// Package secondplugin is one of cogship's test plugins: it does nothing in a
// kernel, and carries a redist tree, a program for every system and a file for
// each of windows on amd64, linux on amd64 and on arm64, and darwin on arm64,
// which cogship lays beside the test game.
package secondplugin

import "github.com/dvoyni/cog/kernel"

// PluginName is the plugin's name.
const PluginName kernel.PluginName = "secondplugin"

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
