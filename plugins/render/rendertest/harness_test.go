package rendertest_test

import (
	"errors"
	"fmt"
	"slices"
	"sync"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

func TestAReportOfAKindTheTestExpectsFailsNothing(t *testing.T) {
	fake := &fakeTest{TB: t}
	h := rendertest.NewHarness(fake)
	h.ExpectReport(1)
	h.Spawn(nil, &firstFramePlugin[kernel.Read[gfx.Device]]{onFirstFrame: logErrors(render.Report{Kind: 1, Err: errors.New("render: an expected mistake")})})

	h.Step()

	if failures := fake.takeFailures(); len(failures) != 0 {
		t.Errorf("the harness failed the test with %q, want no failure", failures)
	}
}

func TestAReportOfAKindTheTestDidNotNameFailsIt(t *testing.T) {
	fake := &fakeTest{TB: t}
	h := rendertest.NewHarness(fake)
	h.ExpectReport(1)
	h.Spawn(nil, &firstFramePlugin[kernel.Read[gfx.Device]]{onFirstFrame: logErrors(
		render.Report{Kind: 1, Err: errors.New("render: an expected mistake")},
		fmt.Errorf("a wrapped %w", render.Report{Kind: 2, Err: errors.New("render: an unexpected mistake")}),
	)})

	h.Step()

	if failures := fake.takeFailures(); len(failures) != 1 {
		t.Errorf("the harness failed the test with %q, want one failure, for the report of kind 2", failures)
	}
}

func TestAnErrorThatIsNoReportFailsTheTest(t *testing.T) {
	fake := &fakeTest{TB: t}
	h := rendertest.NewHarness(fake)
	h.Spawn(nil, &firstFramePlugin[kernel.Read[gfx.Device]]{onFirstFrame: logErrors(errors.New("a plugin's failure"))})

	h.Step()

	if failures := fake.takeFailures(); len(failures) != 1 {
		t.Errorf("the harness failed the test with %q, want one failure", failures)
	}
}

func TestAnErrorTheTestExpectsFailsNothingAndAnotherStillFailsIt(t *testing.T) {
	fake := &fakeTest{TB: t}
	h := rendertest.NewHarness(fake)
	h.ExpectError(func(err error) bool {
		_, isPluginReport := errors.AsType[pluginReport](err)
		return isPluginReport
	})
	h.Spawn(nil, &firstFramePlugin[kernel.Read[gfx.Device]]{onFirstFrame: logErrors(
		pluginReport{text: "a plugin's expected mistake"},
		fmt.Errorf("a wrapped %w", pluginReport{text: "a plugin's expected mistake"}),
		errors.New("a plugin's failure"),
	)})

	h.Step()

	if failures := fake.takeFailures(); len(failures) != 1 {
		t.Errorf("the harness failed the test with %q, want one failure, for the error the test did not expect", failures)
	}
}

// focusNotingPlugin is the test's plugin: it notes each platform.FocusEvent.
type focusNotingPlugin struct {
	mutex  sync.Mutex
	events []platform.FocusEvent
}

func (*focusNotingPlugin) Name() kernel.PluginName { return "focus noting" }

func (*focusNotingPlugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName}
}

func (p *focusNotingPlugin) Init(configurator *kernel.Configurator, _ any) error {
	configurator.Subscribe(func(_ *kernel.Kernel, _ *kernel.Executor, in kernel.JobHandle, event platform.FocusEvent) (platform.FocusEvent, kernel.JobHandle) {
		p.mutex.Lock()
		defer p.mutex.Unlock()
		p.events = append(p.events, event)
		return event, in
	})
	return nil
}

func (*focusNotingPlugin) Start(*kernel.Kernel) error { return nil }

func (*focusNotingPlugin) Stop(*kernel.Kernel) error { return nil }

func (*focusNotingPlugin) Destroy() error { return nil }

// Opening a window pumps.
func TestTheFocusSetIsReportedByTheNextPump(t *testing.T) {
	focus := &focusNotingPlugin{}
	h := rendertest.NewHarness(t)
	h.Spawn(nil, focus)
	first := h.OpenWindow(platform.Size{Width: 8, Height: 8})
	second := h.OpenWindow(platform.Size{Width: 8, Height: 8})

	h.SetFocused(second, false)
	h.SetFocused(first, true)
	h.OpenWindow(platform.Size{Width: 8, Height: 8})

	focus.mutex.Lock()
	defer focus.mutex.Unlock()
	want := []platform.FocusEvent{
		{Window: first, Focused: true}, {Window: first}, {Window: second, Focused: true},
		{Window: second}, {Window: first, Focused: true}, {Window: first},
	}
	if len(focus.events) < len(want) || !slices.Equal(focus.events[:len(want)], want) {
		t.Errorf("the focus changed as %+v, want %+v first", focus.events, want)
	}
}

// pluginReport is a report of a plugin on render, which is no render.Report.
type pluginReport struct {
	text string
}

func (r pluginReport) Error() string { return r.text }

// logErrors answers a first frame's call logging each of errorsToLog.
func logErrors(errorsToLog ...error) func(k *kernel.Kernel, device kernel.Read[gfx.Device]) {
	return func(k *kernel.Kernel, _ kernel.Read[gfx.Device]) {
		for _, err := range errorsToLog {
			k.Logger().LogErr(err)
		}
	}
}
