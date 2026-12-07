package plugin_test

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
)

// windowsPlugin keeps platform's headless windows the harness binds, for a test to give a
// window a safe area, as a phone's cutout and bars take one.
type windowsPlugin struct {
	windows **headless.Windows
}

func (windowsPlugin) Name() kernel.PluginName { return "windows" }

func (windowsPlugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName}
}

func (p windowsPlugin) Init(configurator *kernel.Configurator, _ any) error {
	configurator.OverrideSocket(func(socket platform.WindowsSocket, _, _ bool) platform.WindowsSocket {
		*p.windows = socket.(*headless.Windows)
		return socket
	})
	return nil
}

func (windowsPlugin) Start(*kernel.Kernel) error { return nil }

func (windowsPlugin) Stop(*kernel.Kernel) error { return nil }

func (windowsPlugin) Destroy() error { return nil }
