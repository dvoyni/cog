package uitest

import (
	"slices"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// readEvent has the harness's plugin read Interactions, between two beats.
type readEvent struct{}

// inspectionRequestEvent has the harness's plugin ask ui for an inspection, between two
// beats, so the next beat's frame is inspected.
type inspectionRequestEvent struct{}

// harnessPlugin is the harness's own plugin, listed right after ui: it binds the
// fake devices, pumps and processes input on each update before ui's handler of it,
// and its tasks call the function Harness.Declare gave with their tree and the one
// Harness.readInteractions gave with Interactions and the windows, and keep each update's
// interactions.
// It asks ui for the inspection Harness.Step asks for, and hands it each one delivered.
type harnessPlugin[ID comparable] struct {
	harness *Harness[ID]
}

// Name answers the harness plugin's name.
func (harnessPlugin[ID]) Name() kernel.PluginName { return "uitest" }

// Dependencies names ui, and platform and input, whose tasks it schedules.
func (harnessPlugin[ID]) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName, ui.PluginName}
}

// Init binds input's sockets to the fake devices; subscribes to
// metronome.UpdateEvent, ordered before ui's handler, to pump and process input;
// registers the declaring task, the keeping one and the reading one, and those asking for
// an inspection and reading it; and subscribes to ui.DeclareEvent and ui.ReactEvent, to
// schedule the first two after Ready, joined into the out dependency, to readEvent, and to
// inspectionRequestEvent and ui.InspectedEvent. The tasks' bodies stay closures, since they
// hand the test's functions the tree and Interactions, and the test the inspections.
func (p harnessPlugin[ID]) Init(configurator *kernel.Configurator, _ any) error {
	configurator.BindSocket[input.KeyboardMouseSocket](p.harness.keyboardMouse)
	configurator.BindSocket[input.GamepadSocket](p.harness.gamepads)
	platformTasks, _ := configurator.Resource[platform.Tasks]()
	inputTasks, _ := configurator.Resource[input.Tasks]()
	processEvents := platformTasks.ProcessEvents
	processInput := inputTasks.ProcessInput
	processing := configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
		pumped := ex.Schedule(processEvents, kernel.NoArg{}, in).Handle()
		return event, ex.Schedule(processInput, kernel.NoArg{}, pumped).Handle()
	})
	uiHandlers, _ := configurator.Resource[ui.Handlers]()
	configurator.OrderSubscriptions(processing, uiHandlers.Update)
	declare := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, tree ui.Tree[ID]) kernel.NoResult {
		p.harness.mutex.Lock()
		declare := p.harness.declare
		p.harness.mutex.Unlock()
		if declare != nil {
			declare(tree)
		}
		return kernel.NoResult{}
	})
	read := configurator.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, interactions kernel.Read[ui.Interactions[ID]], manager kernel.Read[*platform.WindowManager]) kernel.NoResult {
		p.harness.mutex.Lock()
		read := p.harness.read
		p.harness.mutex.Unlock()
		read(interactions.Get(), manager.Get())
		return kernel.NoResult{}
	})
	keep := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, interactions kernel.Read[ui.Interactions[ID]]) kernel.NoResult {
		if !p.harness.keepingNothing {
			p.harness.mutex.Lock()
			p.harness.interactions = append(p.harness.interactions, slices.Clone(interactions.Get().All()))
			p.harness.mutex.Unlock()
		}
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(keep, kernel.NoArg{}, event.Ready).Handle())
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent) (ui.DeclareEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(declare, kernel.NoArg{}, event.Ready).Handle())
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readEvent) (readEvent, kernel.JobHandle) {
		return event, ex.Schedule(read, kernel.NoArg{}, in).Handle()
	})
	requestInspection := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, inspector kernel.Read[*ui.Inspector[ID]]) kernel.NoResult {
		inspector.Get().RequestInspection()
		return kernel.NoResult{}
	})
	readInspection := configurator.RegisterTask1(func(k *kernel.Kernel, event ui.InspectedEvent, inspector kernel.Read[*ui.Inspector[ID]]) kernel.NoResult {
		if p.harness.keepingNothing {
			// A test's own plugin asked for it, and reads it.
			return kernel.NoResult{}
		}
		inspection, err := inspector.Get().ReadInspection(event)
		if err != nil {
			p.harness.t.Errorf("uitest: %v", err)
			return kernel.NoResult{}
		}
		select {
		case p.harness.deliveredInspections <- inspection:
		default:
			p.harness.t.Errorf("uitest: ui delivered the inspection of beat %d, which no Step waits for", event.Beat.Tick)
		}
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event inspectionRequestEvent) (inspectionRequestEvent, kernel.JobHandle) {
		return event, ex.Schedule(requestInspection, kernel.NoArg{}, in).Handle()
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.InspectedEvent) (ui.InspectedEvent, kernel.JobHandle) {
		return event, ex.Schedule(readInspection, event, in).Handle()
	})
	return nil
}

// Start hands the harness the kernel, which it publishes its reads into.
func (p harnessPlugin[ID]) Start(k *kernel.Kernel) error {
	p.harness.kernel = k
	return nil
}

// Stop does nothing.
func (harnessPlugin[ID]) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (harnessPlugin[ID]) Destroy() error { return nil }
