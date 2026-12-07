package headless

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
)

// PluginName is the plugin's name.
const PluginName kernel.PluginName = "input/headless"

// Config is the plugin's part of the kernel's config, under PluginName: where
// it hands the keyboard and mouse and the gamepads it binds, for the test to
// play.
type Config struct {
	// TakeKeyboardMouse is handed the keyboard and mouse the plugin binds to
	// input.KeyboardMouseSocket, from Init; nil hands it to no one.
	TakeKeyboardMouse func(keyboardMouse *KeyboardMouse)
	// TakeGamepads is handed the gamepads the plugin binds to
	// input.GamepadSocket, from Init; nil hands them to no one.
	TakeGamepads func(gamepads *Gamepads)
}

// Plugin is the headless input plugin: its Init binds input's sockets to a
// keyboard and mouse and to gamepads without a device, which a test plays.
type Plugin struct{}

// NewPlugin returns the headless input plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none: binding input's sockets is no dependency, since
// bindings resolve after every Init, and Init reads no other plugin's resource.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init makes a keyboard and mouse and gamepads, binds them to
// input.KeyboardMouseSocket and input.GamepadSocket with kernel.Fill, refusing
// either socket bound before, as by host or gamepad, and hands them to
// Config.TakeKeyboardMouse and Config.TakeGamepads. A config of another type
// than *Config is a composition error, and panics.
func (*Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	keyboardMouse := newKeyboardMouse()
	gamepads := newGamepads()
	configurator.BindSocket(kernel.Fill[input.KeyboardMouseSocket](keyboardMouse))
	configurator.BindSocket(kernel.Fill[input.GamepadSocket](gamepads))
	if pluginConfig.TakeKeyboardMouse != nil {
		pluginConfig.TakeKeyboardMouse(keyboardMouse)
	}
	if pluginConfig.TakeGamepads != nil {
		pluginConfig.TakeGamepads(gamepads)
	}
	return nil
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
