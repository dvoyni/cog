// Package plugin is cmd/steamcheck's own plugin, listed after storefront and
// platformnative: it binds storefrontsteam's backend on Steam's test app 480,
// overrides platform's on-screen keyboard and URL opener with Steam's, and,
// once platformnative has opened the window, prints the language and the
// player's name, and on a button each unlocks an achievement, sets a stat,
// shows and hides Steam's keyboard through platform, shows a store page, and
// opens a web page through platform.
package plugin

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/storefront"
	"github.com/dvoyni/cog/plugins/storefrontsteam"
)

// PluginName is the plugin's name.
const PluginName kernel.PluginName = "steamcheck"

// steamTestAppID is Spacewar, the app Steam gives every developer to test
// with, which any Steam account may run.
const steamTestAppID = 480

// Config is the plugin's part of the kernel's config, under PluginName.
type Config struct {
	// Supervisor is quit when the player asks to close the window. It must
	// not be nil.
	Supervisor *kernel.Supervisor
	// ResetStats clears the stats and achievements the Steam account holds
	// for app 480 as Steam opens, as storefrontsteam.Config.ResetStats does,
	// so that the achievement can be unlocked, and its popup seen, again.
	ResetStats bool
}

// Plugin is the command's plugin: it binds the backend over Steam, overrides
// platform's on-screen keyboard and URL opener with Steam's, and schedules platform's pump, input's ProcessInput, what the buttons pressed
// ask and storefront's pump on each update beat, and the window's clear on
// each frame.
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

// Init opens Steam on app 480 with storefrontsteam.NewBackend and binds the
// backend to storefront.BackendSocket, answering NewBackend's error, which is
// storefrontsteam.ErrRelaunching when Steam starts the app again; overrides
// platform.OnScreenKeyboardSocket, which nothing on the desktop binds, and
// platform.URLSocket, which platformnative binds, with storefrontsteam's
// NewOnScreenKeyboard and NewURLOpener; installs the check's state and
// Handlers; and subscribes the handlers Handlers holds. A
// config of another type than *Config, or a nil Config.Supervisor, is a
// composition error, and panics.
func (*Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	if pluginConfig.Supervisor == nil {
		panic("steamcheck: Config.Supervisor is nil")
	}
	backend, err := storefrontsteam.NewBackend(storefrontsteam.Config{AppID: steamTestAppID, ResetStats: pluginConfig.ResetStats})
	if err != nil {
		return err
	}
	configurator.BindSocket[storefront.BackendSocket](backend)
	configurator.OverrideSocket[platform.OnScreenKeyboardSocket](storefrontsteam.NewOnScreenKeyboard())
	configurator.OverrideSocket[platform.URLSocket](storefrontsteam.NewURLOpener())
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
			supervisor.Quit()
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
