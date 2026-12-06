package render_test

import (
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

// inspectionAgent stands in for mcp in the tests of render_inspection: it
// makes a capability.Caller in Init, which declares mcp's socket so render
// binds the capability, and keeps the kernel in Start, for armCall to call
// it in. It records a command list labelled scene in every frame, sends the
// job arming each call on armJobs, and keeps each inspection delivered, by
// its frame's tick, as render's InspectedEvent delivers it.
type inspectionAgent struct {
	caller  *capability.Caller
	kernel  *kernel.Kernel
	armJobs chan kernel.JobHandle
	// mutex guards delivered.
	mutex     sync.Mutex
	delivered map[uint64]deliveredInspection
}

func newInspectionAgent() *inspectionAgent {
	return &inspectionAgent{armJobs: make(chan kernel.JobHandle, 4), delivered: map[uint64]deliveredInspection{}}
}

func (*inspectionAgent) Name() kernel.PluginName { return "agent" }

func (*inspectionAgent) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{render.PluginName}
}

func (a *inspectionAgent) Init(configurator *kernel.Configurator, _ any) error {
	a.caller = capability.NewCaller(configurator)
	record := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, frame render.Frame) kernel.NoResult {
		list := frame.BeginCommandList("scene", 1)
		list.End()
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event render.FrameEvent) (render.FrameEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(record, kernel.NoArg{}, event.Ready).Handle())
	})
	keep := configurator.RegisterTask1(func(k *kernel.Kernel, event render.InspectedEvent, frame render.Frame) kernel.NoResult {
		inspection, err := frame.ReadInspection(event)
		if err != nil {
			k.Logger().LogErr(err)
		}
		a.mutex.Lock()
		a.delivered[event.Beat.Tick] = deliveredInspection{beat: event.Beat, text: inspection.String()}
		a.mutex.Unlock()
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event render.InspectedEvent) (render.InspectedEvent, kernel.JobHandle) {
		return event, ex.Schedule(keep, event, in).Handle()
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event render.InspectionCallEvent) (render.InspectionCallEvent, kernel.JobHandle) {
		a.armJobs <- in
		return event, in
	})
	return nil
}

func (a *inspectionAgent) Start(k *kernel.Kernel) error {
	a.kernel = k
	return nil
}

func (*inspectionAgent) Stop(*kernel.Kernel) error { return nil }

func (*inspectionAgent) Destroy() error { return nil }

// armCall calls render_inspection with request on a goroutine of its own,
// as an agent does, and returns once render has armed the call, answering
// where the call's answer arrives.
func (a *inspectionAgent) armCall(t *testing.T, request render.InspectionRequest) <-chan inspectionAnswer {
	t.Helper()
	answers := make(chan inspectionAnswer, 1)
	go func() {
		response, err := a.caller.Call[capability.InspectionResponse](a.kernel, render.PluginName, "inspection", request)
		answers <- inspectionAnswer{response: response, err: err}
	}()
	select {
	case job := <-a.armJobs:
		armed := kernel.NewSignal()
		a.kernel.Notify(armed, job)
		select {
		case <-armed.C():
		case <-time.After(rendertest.Timeout):
			t.Fatal("render never armed the call")
		}
	case <-time.After(rendertest.Timeout):
		t.Fatal("the call published nothing to arm it")
	}
	return answers
}

// inspection answers the inspection delivered of the frame of tick, waiting
// for it, and fails the test when none is within rendertest.Timeout. render
// answers a call beside InspectedEvent's jobs, not after them, so the
// inspection may be kept only after the call's answer arrives.
func (a *inspectionAgent) inspection(t *testing.T, tick uint64) deliveredInspection {
	t.Helper()
	deadline := time.Now().Add(rendertest.Timeout)
	for {
		a.mutex.Lock()
		delivered, ok := a.delivered[tick]
		a.mutex.Unlock()
		if ok {
			return delivered
		}
		if time.Now().After(deadline) {
			t.Fatalf("no inspection of beat %d was delivered within %v", tick, rendertest.Timeout)
		}
		time.Sleep(time.Millisecond)
	}
}

// deliveredInspection is an inspection InspectedEvent delivered: its beat and
// its text.
type deliveredInspection struct {
	beat metronome.Beat
	text string
}

// inspectionAnswer is what one call of render_inspection answered.
type inspectionAnswer struct {
	response capability.InspectionResponse
	err      error
}
