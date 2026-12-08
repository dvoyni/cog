// Package plugin is cmd/steamcheck's own plugin, listed after storefront and
// the steamworkshop plugin, which binds storefront's backend and platform's
// on-screen keyboard and URL opener: once host has opened the window, it
// prints the language and the player's name, and on a button each unlocks
// an achievement, sets a stat, shows and hides Steam's keyboard through
// platform, shows a store page, and opens a web page through platform. It
// binds nothing.
package plugin

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/storefront"
)

// PluginName is the plugin's name.
const PluginName kernel.PluginName = "steamcheck"

// Config is the plugin's part of the kernel's config, under PluginName.
type Config struct {
	// Supervisor is terminated when the player asks to close the window. It
	// must not be nil.
	Supervisor *kernel.Supervisor
}

// Plugin is the command's plugin: it schedules platform's pump, input's
// ProcessInput, what the buttons pressed ask and storefront's pump on each
// update beat, and the window's clear on each frame.
type Plugin struct{}

// NewPlugin returns the plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names platform, input and storefront, whose tasks the plugin
// schedules.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName, storefront.PluginName}
}

// Init installs the check's state and Handlers, and subscribes the handlers
// Handlers holds. A config of another type than *Config, or a nil
// Config.Supervisor, is a composition error, and panics.
func (*Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	if pluginConfig.Supervisor == nil {
		panic("steamcheck: Config.Supervisor is nil")
	}
	platformTasks, _ := configurator.Resource[platform.Tasks]()
	processEvents := platformTasks.ProcessEvents
	inputTasks, _ := configurator.Resource[input.Tasks]()
	processInput := inputTasks.ProcessInput
	storefrontTasks, _ := configurator.Resource[storefront.Tasks]()
	pumpStorefront := storefrontTasks.Pump
	configurator.InitResource(&checkState{})
	beginTask := configurator.RegisterTask3(beginCheck)
	actTask := configurator.RegisterTask6(act)
	printTextTask := configurator.RegisterTask0(printText)
	clearTask := configurator.RegisterTask2(clearWindow)
	supervisor := pluginConfig.Supervisor
	configurator.InitResource(Handlers{
		Begin: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.WindowOpenedEvent) (platform.WindowOpenedEvent, kernel.JobHandle) {
			return event, ex.Schedule(beginTask, event.Window, in).Handle()
		}),
		Update: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, beat metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			pump := ex.Schedule(processEvents, kernel.NoArg{}, in)
			processed := ex.Schedule(processInput, kernel.NoArg{}, pump.Handle())
			acted := ex.Schedule(actTask, kernel.NoArg{}, processed.Handle())
			return beat, ex.Schedule(pumpStorefront, beat.Delta+beat.Lost, acted.Handle()).Handle()
		}),
		PrintText: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event input.TextEvent) (input.TextEvent, kernel.JobHandle) {
			return event, ex.Schedule(printTextTask, event.Char, in).Handle()
		}),
		Clear: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event render.FrameEvent) (render.FrameEvent, kernel.JobHandle) {
			return event, ex.Join(in, ex.Schedule(clearTask, event, event.Ready).Handle())
		}),
		Quit: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.CloseRequestedEvent) (platform.CloseRequestedEvent, kernel.JobHandle) {
			supervisor.Terminate()
			return event, in
		}),
	})
	return nil
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing: storefront makes the last upload and closes the
// backend.
func (*Plugin) Destroy() error { return nil }
