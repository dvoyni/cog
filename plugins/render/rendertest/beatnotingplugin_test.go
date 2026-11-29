package rendertest_test

import (
	"fmt"
	"sync"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/render"
)

// beatNotingPlugin is the test's plugin: a task of its own notes each
// metronome.UpdateEvent, and another each render.FrameEvent after Ready, in
// the order the two run.
type beatNotingPlugin struct {
	mutex sync.Mutex
	// beats holds each beat noted, as its event's kind and its tick; the test
	// reads it once Step has returned.
	beats []string
}

func (*beatNotingPlugin) Name() kernel.PluginName { return "beat noting plugin" }

func (*beatNotingPlugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{render.PluginName}
}

func (p *beatNotingPlugin) Init(configurator *kernel.Configurator, _ any) error {
	noteUpdate := configurator.RegisterTask0(func(_ *kernel.Kernel, event metronome.UpdateEvent) kernel.NoResult {
		p.note("update", event.Tick)
		return kernel.NoResult{}
	})
	noteFrame := configurator.RegisterTask0(func(_ *kernel.Kernel, event render.FrameEvent) kernel.NoResult {
		p.note("frame", event.Tick)
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
		return event, ex.Schedule(noteUpdate, event, in).Handle()
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event render.FrameEvent) (render.FrameEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(noteFrame, event, event.Ready).Handle())
	})
	return nil
}

func (*beatNotingPlugin) Start(*kernel.Kernel) error { return nil }

func (*beatNotingPlugin) Stop(*kernel.Kernel) error { return nil }

func (*beatNotingPlugin) Destroy() error { return nil }

func (p *beatNotingPlugin) note(kind string, tick uint64) {
	p.mutex.Lock()
	defer p.mutex.Unlock()
	p.beats = append(p.beats, fmt.Sprintf("%s %d", kind, tick))
}
