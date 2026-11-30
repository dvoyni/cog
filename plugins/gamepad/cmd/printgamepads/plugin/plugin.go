// Package plugin is cmd/printgamepads' own plugin, listed after input: on each
// metronome.UpdateEvent it runs platform's pump and input's ProcessInput, and
// prints what the gamepads did.
package plugin

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
)

// PluginName is the plugin's name.
const PluginName kernel.PluginName = "printgamepads"

// Plugin is the command's plugin: it schedules the pump and ProcessInput, and
// then the task printing what the gamepads did. It has no Config.
type Plugin struct{}

// NewPlugin returns the plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names platform and input, whose tasks the plugin schedules.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName}
}

// Init installs the gamepads printed and Handlers, and subscribes the update to
// metronome.UpdateEvent.
func (*Plugin) Init(configurator *kernel.Configurator, _ any) error {
	platformTasks, _ := configurator.Resource[platform.Tasks]()
	inputTasks, _ := configurator.Resource[input.Tasks]()
	configurator.InitResource(&printedGamepads{})
	printTask := configurator.RegisterTask2(printGamepads)
	configurator.InitResource(Handlers{
		Update: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, beat metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, in)
			processed := ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle())
			return beat, ex.Schedule(printTask, kernel.NoArg{}, processed.Handle()).Handle()
		}),
	})
	return nil
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
