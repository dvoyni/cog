// Package plugin is androidtest's test game's own plugin, listed after input:
// it prints a line for each event platform and input publish, and on each
// metronome.UpdateEvent runs platform's pump and input's ProcessInput, and
// then acts on the keys its tests press.
package plugin

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
)

// PluginName is the plugin's name.
const PluginName kernel.PluginName = "androidtestgame"

// Plugin is the test game's plugin: it prints the events, schedules the pump
// and ProcessInput, and then the task acting on the keys pressed. It has no
// Config.
type Plugin struct{}

// NewPlugin returns the plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names platform and input, whose tasks the plugin schedules
// and whose events it prints.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName}
}

// Init subscribes a printing handler to each event platform and input
// publish, installs Handlers, and subscribes the update to
// metronome.UpdateEvent.
func (*Plugin) Init(configurator *kernel.Configurator, _ any) error {
	platformTasks, _ := configurator.Resource[platform.Tasks]()
	processEvents := platformTasks.ProcessEvents
	inputTasks, _ := configurator.Resource[input.Tasks]()
	processInput := inputTasks.ProcessInput
	configurator.Subscribe(printEvent[platform.WindowOpenedEvent])
	configurator.Subscribe(printEvent[platform.NativeHandleEvent])
	configurator.Subscribe(printEvent[platform.WindowClosedEvent])
	configurator.Subscribe(printEvent[platform.CloseRequestedEvent])
	configurator.Subscribe(printEvent[platform.ResizeEvent])
	configurator.Subscribe(printEvent[platform.SafeAreaEvent])
	configurator.Subscribe(printEvent[platform.OrientationEvent])
	configurator.Subscribe(printEvent[platform.ApplicationSuspendedEvent])
	configurator.Subscribe(printEvent[platform.ApplicationResumedEvent])
	configurator.Subscribe(printEvent[platform.LowMemoryEvent])
	configurator.Subscribe(printEvent[platform.FocusEvent])
	configurator.Subscribe(printEvent[input.KeyEvent])
	configurator.Subscribe(printEvent[input.TextEvent])
	configurator.Subscribe(printEvent[input.LayoutChangedEvent])
	configurator.Subscribe(printEvent[input.PointerEnterEvent])
	configurator.Subscribe(printEvent[input.PointerLeaveEvent])
	actTask := configurator.RegisterTask4(act)
	configurator.InitResource(Handlers{
		Update: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, beat metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			pump := ex.Schedule(processEvents, kernel.NoArg{}, in)
			processed := ex.Schedule(processInput, kernel.NoArg{}, pump.Handle())
			return beat, ex.Schedule(actTask, kernel.NoArg{}, processed.Handle()).Handle()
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
