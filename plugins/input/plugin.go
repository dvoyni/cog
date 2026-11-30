package input

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// PluginName is input's plugin name.
const PluginName kernel.PluginName = "input"

// Plugin is input: it declares the sockets the keyboard and mouse, and the
// gamepads, are bound to, installs the State, HiddenPointers, KeyboardGamepad,
// EditedTextFields and Tasks, and registers ProcessInput. It subscribes to nothing.
type Plugin struct{}

// NewPlugin returns input.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names platform, whose window state ProcessInput reads; input
// is listed after it.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName}
}

// Init declares the optional exclusive sockets of the keyboard and mouse and of
// the gamepads, and installs *State, *HiddenPointers, KeyboardGamepad,
// EditedTextFields and Tasks. ProcessInput is registered pinned to the main thread and scheduled nowhere. The kernel reports a socket
// bound twice.
func (*Plugin) Init(configurator *kernel.Configurator, _ any) error {
	configurator.InitResource(&State{})
	configurator.InitResource(&HiddenPointers{})
	configurator.InitResource[KeyboardGamepad](&keyboardGamepad{})
	configurator.InitResource[EditedTextFields](&editedTextFields{})
	configurator.InitResource(&changeProcessor{
		keyboardMouse: configurator.DeclareExclusiveSocket[KeyboardMouseSocket](true),
		gamepads:      configurator.DeclareExclusiveSocket[GamepadSocket](true),
	})
	tasks := Tasks{ProcessInput: configurator.RegisterTask6(processInput)}
	configurator.PinToMainThread(tasks.ProcessInput)
	configurator.InitResource(tasks)
	return nil
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
