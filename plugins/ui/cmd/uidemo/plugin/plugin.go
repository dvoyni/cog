// Package plugin is cmd/uidemo's own plugin, listed after ui: on each update it pumps
// platform and processes input before ui, notes what the player did, and declares the
// screen its Config names; it binds the keys that navigate as the window opens, closes the
// window when asked to, and quits once it has closed.
package plugin

import (
	"fmt"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/filesystems"
	"github.com/dvoyni/cog/plugins/ui"
)

// PluginName is the plugin's name.
const PluginName kernel.PluginName = "uidemo"

// Config is the plugin's part of the kernel's config, under PluginName.
type Config struct {
	// Supervisor is terminated once a window has closed; nil terminates
	// nothing.
	Supervisor *kernel.Supervisor
	// Screen names the screen shown, the first where it is empty. Init fails where
	// no screen has the name, listing those there are.
	Screen string
}

// Plugin is the command's plugin: it declares the screen Config names.
type Plugin struct{}

// NewPlugin returns the plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names platform and input, whose tasks the plugin schedules and whose
// keyboard gamepad it maps, canvas, whose Assets it makes its materials through, and ui,
// whose Tree, Interactions and Inspector it takes.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName, canvas.PluginName, ui.PluginName}
}

// Init installs the screen shown, what the screens are declared with and Handlers, mounts
// its resource files, the pictures, and its embedded shaders, and subscribes to metronome.UpdateEvent, ordered before
// ui's handler of it, ui.ReactEvent, ui.DeclareEvent, ui.InspectedEvent, platform.WindowOpenedEvent,
// platform.CloseRequestedEvent and platform.WindowClosedEvent.
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	demoConfig := kernel.PluginConfigOrDefault[Config](config)
	shown, ok := findScreen(demoConfig.Screen)
	if !ok {
		return fmt.Errorf("uidemo: no screen is named %q: there are %v", demoConfig.Screen, listScreenNames())
	}
	configurator.InitResource(&shown)
	configurator.InitResource(&demoState{
		drags:      makeDragsState(),
		tooltips:   makeTooltipsState(),
		settings:   makeSettingsState(),
		textFields: makeTextFieldsState(),
		passwords:  makePasswordsState(),
		multiline:  makeMultilineState(),
	})
	shaders, err := makeShaderFS()
	if err != nil {
		return err
	}
	configurator.AttachSocket(platform.ReadMountSocket{FS: shaders})
	resources, err := filesystems.NewResourceFS(p)
	if err != nil {
		return err
	}
	configurator.AttachSocket(platform.ReadMountSocket{FS: resources})
	platformTasks, _ := configurator.Resource[platform.Tasks]()
	inputTasks, _ := configurator.Resource[input.Tasks]()
	processEvents := platformTasks.ProcessEvents
	processInput := inputTasks.ProcessInput
	reactTask := configurator.RegisterTask3(react)
	bindKeysTask := configurator.RegisterTask2(bindKeys)
	declareTask := configurator.RegisterTask4(declare)
	declareInspectionTask := configurator.RegisterTask4(declareInspection)
	readInspectionTask := configurator.RegisterTask2(readInspection)
	closeWindowTask := configurator.RegisterTask1(closeWindow)
	supervisor := demoConfig.Supervisor
	handlers := Handlers{
		Update: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			return update(ex, in, event, processEvents, processInput)
		}),
		React: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
			return reactOnEvent(ex, in, event, reactTask)
		}),
		Declare: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent) (ui.DeclareEvent, kernel.JobHandle) {
			return declareOnEvent(ex, in, event, declareTask)
		}),
		BindKeys: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.WindowOpenedEvent) (platform.WindowOpenedEvent, kernel.JobHandle) {
			return bindKeysOnOpen(ex, in, event, bindKeysTask)
		}),
		DeclareInspection: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent) (ui.DeclareEvent, kernel.JobHandle) {
			return declareOnEvent(ex, in, event, declareInspectionTask)
		}),
		ReadInspection: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.InspectedEvent) (ui.InspectedEvent, kernel.JobHandle) {
			return readInspectionOnEvent(ex, in, event, readInspectionTask)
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
