package ui_test

import (
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/render/rendertest"
	"github.com/dvoyni/cog/plugins/ui"
)

// inspectionAgent stands in for mcp in the tests of ui_inspection: it makes a
// capability.Caller in Init, which declares mcp's socket so ui binds the capability, and
// keeps the kernel in Start, for armCall to call it in. It sends the job arming each call
// on armJobs.
type inspectionAgent struct {
	caller  *capability.Caller
	kernel  *kernel.Kernel
	armJobs chan kernel.JobHandle
}

func newInspectionAgent() *inspectionAgent {
	return &inspectionAgent{armJobs: make(chan kernel.JobHandle, 16)}
}

func (*inspectionAgent) Name() kernel.PluginName { return "agent" }

func (*inspectionAgent) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{ui.PluginName}
}

func (a *inspectionAgent) Init(configurator *kernel.Configurator, _ any) error {
	a.caller = capability.NewCaller(configurator)
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.InspectionCallEvent) (ui.InspectionCallEvent, kernel.JobHandle) {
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

// call calls ui_inspection with request, as an agent does, and answers what it answered.
func (a *inspectionAgent) call(request ui.InspectionRequest) inspectionAnswer {
	response, err := a.caller.Call[capability.InspectionResponse](a.kernel, ui.PluginName, "inspection", request)
	return inspectionAnswer{response: response, err: err}
}

// armCall calls ui_inspection with request on a goroutine of its own, as an agent does,
// and returns once ui has armed the call, answering where the call's answer arrives.
func (a *inspectionAgent) armCall(t *testing.T, request ui.InspectionRequest) <-chan inspectionAnswer {
	t.Helper()
	answers := make(chan inspectionAnswer, 1)
	go func() { answers <- a.call(request) }()
	select {
	case job := <-a.armJobs:
		armed := kernel.NewSignal()
		a.kernel.Notify(armed, job)
		select {
		case <-armed.C():
		case <-time.After(rendertest.Timeout):
			t.Fatal("ui never armed the call")
		}
	case <-time.After(rendertest.Timeout):
		t.Fatal("the call published nothing to arm it")
	}
	return answers
}

// receiveAnswer answers what answers delivers, failing the test when nothing comes within
// rendertest.Timeout.
func receiveAnswer(t *testing.T, answers <-chan inspectionAnswer) inspectionAnswer {
	t.Helper()
	select {
	case answer := <-answers:
		return answer
	case <-time.After(rendertest.Timeout):
		t.Fatal("ui_inspection never answered")
		return inspectionAnswer{}
	}
}

// inspectionAnswer is what one call of ui_inspection answered.
type inspectionAnswer struct {
	response capability.InspectionResponse
	err      error
}
