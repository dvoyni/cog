package canvastest_test

import (
	"sync/atomic"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/metronome"
)

// updateCountingPlugin is the test's plugin: a task of its own counts each
// metronome.UpdateEvent.
type updateCountingPlugin struct {
	updateCount atomic.Int32
}

func (*updateCountingPlugin) Name() kernel.PluginName { return "update counting plugin" }

func (*updateCountingPlugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{canvas.PluginName}
}

func (p *updateCountingPlugin) Init(configurator *kernel.Configurator, _ any) error {
	countUpdate := configurator.RegisterTask0(func(*kernel.Kernel, metronome.UpdateEvent) kernel.NoResult {
		p.updateCount.Add(1)
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
		return event, ex.Schedule(countUpdate, event, in).Handle()
	})
	return nil
}

func (*updateCountingPlugin) Start(*kernel.Kernel) error { return nil }

func (*updateCountingPlugin) Stop(*kernel.Kernel) error { return nil }

func (*updateCountingPlugin) Destroy() error { return nil }
