package ui

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// PluginName is ui's plugin name.
const PluginName kernel.PluginName = "ui"

// Config is ui's part of the kernel's config, under PluginName.
type Config struct {
	// TreeElements is how many elements each tree starts with, zero meaning
	// 1024. A tree grows past that, allocating, as more are declared.
	TreeElements int
	// FloatingPointPosition turns whole pixels off: places and sizes are then
	// as arithmetic leaves them, where they are otherwise whole framebuffer
	// pixels.
	FloatingPointPosition bool
}

// Plugin is ui: on each metronome.UpdateEvent it publishes ReactEvent and then
// DeclareEvent and lays out what was declared, and on each canvas.FrameEvent it
// draws what was laid out last. ID is the game's own type of element IDs.
type Plugin[ID comparable] struct{}

// NewPlugin returns ui for elements with IDs of type ID.
func NewPlugin[ID comparable]() *Plugin[ID] { return &Plugin[ID]{} }

// Name returns PluginName.
func (*Plugin[ID]) Name() kernel.PluginName { return PluginName }

// Dependencies names canvas, which ui draws through, and platform and render,
// whose windows and textures its cameras show it on; ui is listed after them, and
// a plugin that takes a Tree after ui.
func (*Plugin[ID]) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, render.PluginName, canvas.PluginName}
}

// Init installs Interactions and Handlers, with the private state of what is
// being declared, and subscribes to metronome.UpdateEvent and canvas.FrameEvent. A
// config of another type than *Config is a composition error, and panics.
func (*Plugin[ID]) Init(configurator *kernel.Configurator, config any) error {
	uiConfig := kernel.PluginConfigOrDefault[Config](config)
	configurator.InitResource(&declaringState[ID]{
		reporter:              reporter{logger: configurator.Logger()},
		treeElementCount:      uiConfig.TreeElements,
		floatingPointPosition: uiConfig.FloatingPointPosition,
	})
	configurator.InitResource[Interactions[ID]](&interactions[ID]{})
	openTask := configurator.RegisterTask2(openDeclaring[ID])
	layOutTask := configurator.RegisterTask4(layOut[ID])
	drawTask := configurator.RegisterTask2(draw[ID])
	configurator.InitResource(Handlers{
		Update: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			return update(ex, in, event, openTask, layOutTask)
		}),
		RecordFrame: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent) (canvas.FrameEvent, kernel.JobHandle) {
			return recordFrame(ex, in, event, drawTask)
		}),
	})
	return nil
}

// Start does nothing.
func (*Plugin[ID]) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin[ID]) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin[ID]) Destroy() error { return nil }
