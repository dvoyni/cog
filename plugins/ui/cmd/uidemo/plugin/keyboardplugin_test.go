package plugin_test

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
)

// keyboardPlugin binds platform's headless on-screen keyboard, as a phone's covers the screen.
type keyboardPlugin struct {
	keyboard *headless.OnScreenKeyboard
}

func (keyboardPlugin) Name() kernel.PluginName { return "on-screen keyboard" }

func (keyboardPlugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName}
}

func (p keyboardPlugin) Init(configurator *kernel.Configurator, _ any) error {
	configurator.BindSocket(kernel.Fill[platform.OnScreenKeyboardSocket](p.keyboard))
	return nil
}

func (keyboardPlugin) Start(*kernel.Kernel) error { return nil }

func (keyboardPlugin) Stop(*kernel.Kernel) error { return nil }

func (keyboardPlugin) Destroy() error { return nil }
