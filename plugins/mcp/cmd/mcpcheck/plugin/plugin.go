// Package plugin is cmd/mcpcheck's own plugin, the game an agent checks mcp's tools
// on, listed after ui, sfx and ecs. It registers the ecs world Game with its
// Counter component, and spawns a counter as a window opens; on each update it
// pumps platform and processes input before ui, and counts every counter up by
// one. It declares a line for each counter and a button that plays a looping
// sound and stops it, as a gamepad's North button does, which Space presses on the
// keyboard gamepad; it flushes sfx each update. It closes the
// window when asked to, and quits once it has closed.
package plugin

import (
	"io/fs"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/ecs"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sfx"
	"github.com/dvoyni/cog/plugins/ui"
)

// PluginName is the plugin's name.
const PluginName kernel.PluginName = "mcpcheck"

// Config is the plugin's part of the kernel's config, under PluginName.
type Config struct {
	// Supervisor is terminated once a window has closed; nil terminates
	// nothing.
	Supervisor *kernel.Supervisor
}

// Plugin is the command's plugin: the game whose counters, button and sound the
// agent's tools see and change.
type Plugin struct{}

// NewPlugin returns the plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names platform and input, whose tasks the plugin schedules, ui,
// whose Tree, Interactions and Handlers it takes, sfx, whose Queue it plays on and
// whose Flush it schedules, and ecs, whose registry its world is registered in.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName, ui.PluginName, sfx.PluginName, ecs.PluginName}
}

// Init registers the world Game and its Counter component, mounts the sound,
// installs the sound's state and Handlers, and subscribes to metronome.UpdateEvent,
// ordered before ui's handler of it, ui.ReactEvent, ui.DeclareEvent, input.KeyEvent,
// platform.WindowOpenedEvent, platform.CloseRequestedEvent and
// platform.WindowClosedEvent.
func (*Plugin) Init(configurator *kernel.Configurator, config any) error {
	checkConfig := kernel.PluginConfigOrDefault[Config](config)
	ecs.RegisterWorld[Game](configurator, ecs.WorldOptions{Entities: 16})
	ecs.RegisterComponent[Game, Counter](configurator, CounterName)
	clips, err := fs.Sub(embeddedClips, "assets")
	if err != nil {
		return err
	}
	configurator.AttachSocket(platform.ReadMountSocket{FS: clips})
	configurator.InitResource(&soundState{})
	platformTasks, _ := configurator.Resource[platform.Tasks]()
	inputTasks, _ := configurator.Resource[input.Tasks]()
	sfxTasks, _ := configurator.Resource[sfx.Tasks]()
	processEvents := platformTasks.ProcessEvents
	processInput := inputTasks.ProcessInput
	flush := sfxTasks.Flush
	countUpTask := configurator.RegisterTask1(countUp)
	reactTask := configurator.RegisterTask3(react)
	declareTask := configurator.RegisterTask3(declare)
	toggleSoundTask := configurator.RegisterTask2(toggleSound)
	spawnCounterTask := configurator.RegisterTask1(spawnCounter)
	mapKeysTask := configurator.RegisterTask1(mapKeys)
	closeWindowTask := configurator.RegisterTask1(closeWindow)
	supervisor := checkConfig.Supervisor
	handlers := Handlers{
		Update: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			return update(ex, in, event, processEvents, processInput, countUpTask)
		}),
		React: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
			return reactOnEvent(ex, in, event, reactTask, flush)
		}),
		Declare: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent) (ui.DeclareEvent, kernel.JobHandle) {
			return declareOnEvent(ex, in, event, declareTask)
		}),
		ToggleSound: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event input.KeyEvent) (input.KeyEvent, kernel.JobHandle) {
			return toggleSoundOnNorth(ex, in, event, toggleSoundTask)
		}),
		Begin: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.WindowOpenedEvent) (platform.WindowOpenedEvent, kernel.JobHandle) {
			return begin(ex, in, event, spawnCounterTask, mapKeysTask)
		}),
		CloseWindow: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.CloseRequestedEvent) (platform.CloseRequestedEvent, kernel.JobHandle) {
			return closeWindowOnRequest(ex, in, event, closeWindowTask)
		}),
		Quit: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.WindowClosedEvent) (platform.WindowClosedEvent, kernel.JobHandle) {
			return quit(in, event, supervisor)
		}),
	}
	uiHandlers, _ := configurator.Resource[ui.Handlers]()
	configurator.OrderSubscriptions(handlers.Update, uiHandlers.Update)
	configurator.InitResource(handlers)
	return nil
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
