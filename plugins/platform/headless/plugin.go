package headless

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// PluginName is the headless plugin's name, its path under plugins.
const PluginName kernel.PluginName = "platform/headless"

// Config is the plugin's part of the kernel's config, under PluginName: what
// its windows are made with, the operating system it answers, and where it
// hands its windows and its on-screen keyboard, for a test to play them.
type Config struct {
	// Windows is what the windows are made with.
	Windows WindowsOptions
	// OperatingSystem is the name platform's OperatingSystem answers, one of
	// platform's OperatingSystem… constants or a name of the test's own, so a
	// test pretends to be Android or iOS on a desktop. Empty, it answers
	// platform.OperatingSystemUnknown.
	OperatingSystem string
	// OperatingSystemVersion is the version platform's OperatingSystem
	// answers, such as 15, empty for none.
	OperatingSystemVersion string
	// DeviceModel and DeviceManufacturer are the device's model and maker
	// platform's OperatingSystem answers, such as moto g06 and motorola,
	// empty for none, as on a desktop.
	DeviceModel, DeviceManufacturer string
	// TakeWindows, unless nil, is handed the windows the plugin binds, from
	// its Init, so a test resizes them, gives them a safe area, a monitor and
	// the focus, and reads whether they are hidden.
	TakeWindows func(windows *Windows)
	// TakeOnScreenKeyboard, unless nil, is handed the on-screen keyboard the
	// plugin binds, from its Init, so a test reads the field it is shown
	// beside and sets the area it covers.
	TakeOnScreenKeyboard func(keyboard *OnScreenKeyboard)
}

// Plugin is the headless plugin: its Init makes windows and an on-screen
// keyboard without an operating system and fills platform's WindowsSocket
// and OnScreenKeyboardSocket with them, and its OperatingSystemSocket with
// the system Config names, for a test or a game with no window.
type Plugin struct{}

// NewPlugin returns the plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none: the plugin reads nothing of platform's, whose
// sockets it fills wherever platform is listed.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init makes the windows with Config.Windows, and the on-screen keyboard,
// fills platform.WindowsSocket and platform.OnScreenKeyboardSocket with them,
// and platform.OperatingSystemSocket with the system Config names, through
// kernel.Fill, which refuses a socket bound before, such as host's
// windows, failing the spawn naming both, and hands them to
// Config.TakeWindows and Config.TakeOnScreenKeyboard. A config of another
// type than *Config is a composition error, and panics.
func (*Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	windows := newWindows(pluginConfig.Windows)
	keyboard := newOnScreenKeyboard()
	configurator.BindSocket(kernel.Fill[platform.WindowsSocket](windows))
	configurator.BindSocket(kernel.Fill[platform.OnScreenKeyboardSocket](keyboard))
	configurator.BindSocket(kernel.Fill[platform.OperatingSystemSocket](operatingSystem{
		name:               pluginConfig.OperatingSystem,
		version:            pluginConfig.OperatingSystemVersion,
		deviceModel:        pluginConfig.DeviceModel,
		deviceManufacturer: pluginConfig.DeviceManufacturer,
	}))
	if pluginConfig.TakeWindows != nil {
		pluginConfig.TakeWindows(windows)
	}
	if pluginConfig.TakeOnScreenKeyboard != nil {
		pluginConfig.TakeOnScreenKeyboard(keyboard)
	}
	return nil
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
