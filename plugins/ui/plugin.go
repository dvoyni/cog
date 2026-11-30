package ui

import (
	"time"

	"github.com/dvoyni/cog/kernel"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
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
	// DragThreshold is how far the pointer moves from where a button was pressed, in
	// the window's points, before it drags a draggable element, and how far apart the
	// presses of a double click may be, zero meaning 4. Below zero it panics.
	DragThreshold float32
	// DoubleClickTime is how long after the press of a click the press of another makes
	// that one a double click, zero meaning 500 ms. Below zero it panics.
	DoubleClickTime time.Duration
}

// Plugin is ui: on each metronome.UpdateEvent it applies what the player did to the
// trees laid out last, publishes ReactEvent and then DeclareEvent and lays out what was
// declared, and on each canvas.FrameEvent it draws what was laid out last. ID is the game's own type of element IDs.
type Plugin[ID comparable] struct{}

// NewPlugin returns ui for elements with IDs of type ID.
func NewPlugin[ID comparable]() *Plugin[ID] { return &Plugin[ID]{} }

// Name returns PluginName.
func (*Plugin[ID]) Name() kernel.PluginName { return PluginName }

// Dependencies names canvas, which ui draws through, platform and render, whose windows
// and textures its cameras show it on, and input, whose pointer it follows; ui is listed
// after them, and a plugin that takes a Tree after ui.
func (*Plugin[ID]) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName, render.PluginName, canvas.PluginName}
}

// Init installs Interactions, Inspector and Handlers, with the private state of what is
// being declared, of what the player did since the last update and of the cursor shapes
// shown, and subscribes to metronome.UpdateEvent, canvas.FrameEvent, canvas.InspectedEvent,
// input's KeyEvent, PointerEnterEvent and PointerLeaveEvent, platform's WindowClosedEvent and
// FocusEvent, and its own private event delivering inspections. A config of another type than
// *Config is a composition error, and panics.
func (*Plugin[ID]) Init(configurator *kernel.Configurator, config any) error {
	uiConfig := kernel.PluginConfigOrDefault[Config](config)
	request := &inspectionRequest{}
	configurator.InitResource(&declaringState[ID]{
		reporter:              reporter{logger: configurator.Logger(), request: request},
		treeElementCount:      uiConfig.TreeElements,
		floatingPointPosition: uiConfig.FloatingPointPosition,
	})
	installed := &interactions[ID]{}
	installed.state.SetDragThreshold(uiConfig.DragThreshold)
	installed.state.SetDoubleClickTime(uiConfig.DoubleClickTime)
	configurator.InitResource[Interactions[ID]](installed)
	configurator.InitResource(&Inspector[ID]{request: request})
	configurator.InitResource(&inputQueue{})
	configurator.InitResource(&cursorShower{})
	collectTask := configurator.RegisterTask1(collectInput)
	applyInputTask := configurator.RegisterTask4(applyInput[ID])
	openTask := configurator.RegisterTask2(openDeclaring[ID])
	layOutTask := configurator.RegisterTask7(layOut[ID])
	exchangeTask := configurator.RegisterTask2(exchange[ID])
	showCursorsTask := configurator.RegisterTask3(showCursors[ID])
	drawTask := configurator.RegisterTask5(draw[ID])
	matchInspectionTask := configurator.RegisterTask2(matchInspection[ID])
	dropInspectionTask := configurator.RegisterTask1(dropInspection[ID])
	configurator.InitResource(Handlers{
		Update: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			return update(ex, in, event, applyInputTask, openTask, layOutTask, exchangeTask, showCursorsTask)
		}),
		RecordFrame: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent) (canvas.FrameEvent, kernel.JobHandle) {
			return recordFrame(ex, in, event, drawTask)
		}),
		CollectKey: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event input.KeyEvent) (input.KeyEvent, kernel.JobHandle) {
			return collectKey(ex, in, event, collectTask)
		}),
		CollectPointerEnter: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event input.PointerEnterEvent) (input.PointerEnterEvent, kernel.JobHandle) {
			return collectWindowEvent(ex, in, event, engine.InputEventPointerEnter, event.Window, collectTask)
		}),
		CollectPointerLeave: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event input.PointerLeaveEvent) (input.PointerLeaveEvent, kernel.JobHandle) {
			return collectWindowEvent(ex, in, event, engine.InputEventPointerLeave, event.Window, collectTask)
		}),
		CollectWindowClose: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.WindowClosedEvent) (platform.WindowClosedEvent, kernel.JobHandle) {
			return collectWindowEvent(ex, in, event, engine.InputEventWindowClose, event.Window, collectTask)
		}),
		CollectFocus: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.FocusEvent) (platform.FocusEvent, kernel.JobHandle) {
			return collectFocus(ex, in, event, collectTask)
		}),
		DeliverInspection: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.InspectedEvent) (canvas.InspectedEvent, kernel.JobHandle) {
			return deliverInspection(ex, in, event, matchInspectionTask)
		}),
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event inspectionDeliveryEvent) (inspectionDeliveryEvent, kernel.JobHandle) {
		return publishInspection(ex, in, event, dropInspectionTask)
	})
	return nil
}

// Start does nothing.
func (*Plugin[ID]) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin[ID]) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin[ID]) Destroy() error { return nil }
