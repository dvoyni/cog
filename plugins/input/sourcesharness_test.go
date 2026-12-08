package input_test

import (
	"fmt"
	"maps"
	"reflect"
	"runtime"
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/input/headless"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/platform"
	headlesswindows "github.com/dvoyni/cog/plugins/platform/headless"
)

// callerPlugin is a test's plugin that makes the capability.Caller the test
// calls input's capabilities through, declaring mcp's socket in the broker's
// place.
type callerPlugin struct {
	caller *capability.Caller
}

func (*callerPlugin) Name() kernel.PluginName { return "caller" }

func (*callerPlugin) Dependencies() []kernel.PluginName { return nil }

func (p *callerPlugin) Init(c *kernel.Configurator, _ any) error {
	p.caller = capability.NewCaller(c)
	return nil
}

func (*callerPlugin) Start(*kernel.Kernel) error { return nil }

func (*callerPlugin) Stop(*kernel.Kernel) error { return nil }

func (*callerPlugin) Destroy() error { return nil }

// sourcesHarness is a kernel of platform, input, platform/headless, handing
// it its windows, input/headless, handing it its keyboard and mouse and
// gamepads, a test plugin, with two windows open, "first" and then "second",
// which has the focus, and the plugins the test lists, a callerPlugin among
// them unless mcp is. It records every input event
// published, and keeps what the kernel logged through LogDebug.
type sourcesHarness struct {
	t             *testing.T
	supervisor    *kernel.Supervisor
	kernel        *kernel.Kernel
	windows       *headlesswindows.Windows
	keyboardMouse *headless.KeyboardMouse
	gamepads      *headless.Gamepads
	caller        *callerPlugin
	first, second platform.Window
	// editFingerMice is what the next pump does to the FingerMice before its
	// run, nil for nothing.
	editFingerMice func(fingerMice *input.FingerMice)
	// mutex guards published, the events published since the last
	// takePublished, debugLines and errorList.
	mutex      sync.Mutex
	published  []any
	debugLines []string
	errorList  []error
}

// spawnSources spawns the sources harness with a callerPlugin and pumps its two
// windows open.
func spawnSources(t *testing.T) *sourcesHarness {
	t.Helper()
	caller := &callerPlugin{}
	h := spawnSourcesWith(t, nil, caller)
	h.caller = caller
	return h
}

// spawnSourcesWith spawns the sources harness with plugins, given config
// beside input/headless's, and pumps its two windows open, dropping
// what that published.
func spawnSourcesWith(t *testing.T, config map[kernel.PluginName]any, plugins ...kernel.Plugin) *sourcesHarness {
	t.Helper()
	h := &sourcesHarness{t: t}
	h.supervisor = kernel.NewSupervisor(h)
	t.Cleanup(h.supervisor.Terminate)
	configs := map[kernel.PluginName]any{
		headless.PluginName: &headless.Config{
			TakeKeyboardMouse: func(keyboardMouse *headless.KeyboardMouse) { h.keyboardMouse = keyboardMouse },
			TakeGamepads:      func(gamepads *headless.Gamepads) { h.gamepads = gamepads },
		},
		headlesswindows.PluginName: &headlesswindows.Config{TakeWindows: func(windows *headlesswindows.Windows) { h.windows = windows }},
	}
	maps.Copy(configs, config)
	id, err := h.supervisor.Spawn(configs, 2, append([]kernel.Plugin{platform.NewPlugin(), input.NewPlugin(), headlesswindows.NewPlugin(), headless.NewPlugin(), h}, plugins...)...)
	if err != nil {
		t.Fatal(err)
	}
	h.kernel = h.supervisor.GetKernel(id)
	h.pump()
	h.takePublished()
	return h
}

func (*sourcesHarness) Name() kernel.PluginName { return "test" }

func (*sourcesHarness) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName}
}

func (h *sourcesHarness) Init(c *kernel.Configurator, _ any) error {
	platformTasks, _ := c.Resource[platform.Tasks]()
	inputTasks, _ := c.Resource[input.Tasks]()
	manager, _ := c.Resource[*platform.WindowManager]()
	h.first = manager.Open(platform.WindowEntry{Title: "first", Size: platform.Size{Width: 640, Height: 480}})
	h.second = manager.Open(platform.WindowEntry{Title: "second", Size: platform.Size{Width: 800, Height: 600}})
	editFingerMice := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, fingerMice kernel.Write[*input.FingerMice]) kernel.NoResult {
		if h.editFingerMice != nil {
			h.editFingerMice(fingerMice.Get())
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event pumpEvent) (pumpEvent, kernel.JobHandle) {
		fingerMiceEdited := ex.Schedule(editFingerMice, kernel.NoArg{}, in)
		pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, fingerMiceEdited.Handle())
		return event, ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle()).Handle()
	})
	subscribeRecord[input.KeyEvent](c, h)
	subscribeRecord[input.TextEvent](c, h)
	subscribeRecord[input.PointerMoveEvent](c, h)
	subscribeRecord[input.ScrollEvent](c, h)
	subscribeRecord[input.PointerEnterEvent](c, h)
	subscribeRecord[input.PointerLeaveEvent](c, h)
	subscribeRecord[input.GamepadConnectedEvent](c, h)
	subscribeRecord[input.GamepadDisconnectedEvent](c, h)
	return nil
}

func (*sourcesHarness) Start(*kernel.Kernel) error { return nil }

func (*sourcesHarness) Stop(*kernel.Kernel) error { return nil }

func (*sourcesHarness) Destroy() error { return nil }

func (h *sourcesHarness) LogErr(_ kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.errorList = append(h.errorList, err)
}

func (*sourcesHarness) LogWarn(kernel.KernelID, string, ...any) {}

func (h *sourcesHarness) LogDebug(_ kernel.KernelID, message string, args ...any) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.debugLines = append(h.debugLines, fmt.Sprint(append([]any{message}, args...)...))
}

func (h *sourcesHarness) record(event any) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.published = append(h.published, event)
}

// takePublished answers the events published since the last call.
func (h *sourcesHarness) takePublished() []any {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	published := h.published
	h.published = nil
	return published
}

// pump runs ProcessEvents and then ProcessInput, ticking the main thread until
// both have run, and fails the test when the kernel logged an error.
func (h *sourcesHarness) pump() {
	h.t.Helper()
	_, out := h.kernel.Publish(pumpEvent{})
	signal := kernel.NewSignal()
	h.kernel.Notify(signal, out)
	deadline := time.Now().Add(5 * time.Second)
	for {
		h.supervisor.TickMainThread()
		select {
		case <-signal.C():
			h.mutex.Lock()
			defer h.mutex.Unlock()
			if len(h.errorList) != 0 {
				h.t.Fatalf("the kernel logged %v", h.errorList)
			}
			return
		default:
		}
		if time.Now().After(deadline) {
			h.t.Fatal("a pump did not finish in 5s")
		}
		runtime.Gosched()
	}
}

// setFingerMouse makes window's mouse a finger mouse, or a mouse again when on
// is false, and pumps, dropping what that published.
func (h *sourcesHarness) setFingerMouse(window platform.Window, on bool) {
	h.t.Helper()
	h.editFingerMice = func(fingerMice *input.FingerMice) { fingerMice.SetFingerMouse(window, on) }
	h.pump()
	h.editFingerMice = nil
	h.takePublished()
}

// pumpRun pumps once and answers what the run published.
func (h *sourcesHarness) pumpRun() []any {
	h.t.Helper()
	h.pump()
	return h.takePublished()
}

// pumpUntil pumps until done delivers, and answers the events of each run
// that published any, in order. It fails the test after 5s.
func (h *sourcesHarness) pumpUntil(done <-chan struct{}) [][]any {
	h.t.Helper()
	var runs [][]any
	deadline := time.Now().Add(5 * time.Second)
	for {
		if run := h.pumpRun(); len(run) != 0 {
			runs = append(runs, run)
		}
		select {
		case <-done:
			return runs
		default:
		}
		if time.Now().After(deadline) {
			h.t.Fatal("a call was not answered in 5s")
		}
	}
}

// sendResult is what one input_send call answered, and the events of each run
// that published any while it waited.
type sendResult struct {
	response input.StateResponse
	err      error
	runs     [][]any
}

// send calls input_send with steps from another goroutine, pumping until it
// answers.
func (h *sourcesHarness) send(steps ...input.SendStep) sendResult {
	h.t.Helper()
	var result sendResult
	done := make(chan struct{})
	go func() {
		defer close(done)
		result.response, result.err = h.caller.caller.Call[input.StateResponse](h.kernel, input.PluginName, "send", input.SendRequest{Steps: steps})
	}()
	result.runs = h.pumpUntil(done)
	return result
}

// expectState calls input_state and checks its answer against want.
func (h *sourcesHarness) expectState(what string, want input.StateResponse) {
	h.t.Helper()
	got, err := h.caller.caller.Call[input.StateResponse](h.kernel, input.PluginName, "state", input.StateRequest{})
	if err != nil {
		h.t.Fatalf("%s: input_state failed: %v", what, err)
	}
	if !reflect.DeepEqual(got, want) {
		h.t.Errorf("%s: input_state answered\n%+v\nwant\n%+v", what, got, want)
	}
}

// loggedDebugLines answers what the kernel logged through LogDebug so far.
func (h *sourcesHarness) loggedDebugLines() []string {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return slices.Clone(h.debugLines)
}
