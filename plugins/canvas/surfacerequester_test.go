package canvas_test

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/render"
)

// surfaceRequester is a test plugin asking every window's surface for
// request on the first render.FrameEvent, from a task after Ready, so the
// frames after it draw into framebuffers configured with it.
type surfaceRequester struct {
	testPlugin
	request render.SurfaceRequest
}

func (*surfaceRequester) Name() kernel.PluginName { return "surface requester" }

func (r *surfaceRequester) Init(configurator *kernel.Configurator, _ any) error {
	requestSurface := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, surface render.Surface) kernel.NoResult {
		surface.Request(r.request)
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event render.FrameEvent) (render.FrameEvent, kernel.JobHandle) {
		if event.Tick != 1 {
			return event, in
		}
		return event, ex.Join(in, ex.Schedule(requestSurface, kernel.NoArg{}, event.Ready).Handle())
	})
	return nil
}
