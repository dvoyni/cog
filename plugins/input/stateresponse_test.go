package input_test

import (
	"encoding/json"
	"reflect"
	"runtime"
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

// sourcesHarness is a kernel of platform, input, a test plugin binding
// headless windows, keyboard and mouse, and gamepads, with two windows open,
// "first" and then "second", which has the focus, and a callerPlugin.
type sourcesHarness struct {
	t             *testing.T
	supervisor    *kernel.Supervisor
	kernel        *kernel.Kernel
	keyboardMouse *headless.KeyboardMouse
	gamepads      *headless.Gamepads
	caller        *callerPlugin
	first, second platform.Window
}

// spawnSources spawns the sources harness and pumps its two windows open.
func spawnSources(t *testing.T) *sourcesHarness {
	t.Helper()
	h := &sourcesHarness{t: t, keyboardMouse: headless.NewKeyboardMouse(), gamepads: headless.NewGamepads(), caller: &callerPlugin{}}
	h.supervisor = kernel.NewSupervisor(nil)
	t.Cleanup(h.supervisor.Quit)
	id, err := h.supervisor.Spawn(nil, 2, platform.NewPlugin(), input.NewPlugin(), h, h.caller)
	if err != nil {
		t.Fatal(err)
	}
	h.kernel = h.supervisor.GetKernel(id)
	h.pump()
	return h
}

func (*sourcesHarness) Name() kernel.PluginName { return "test" }

func (*sourcesHarness) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName}
}

func (h *sourcesHarness) Init(c *kernel.Configurator, _ any) error {
	c.BindSocket[platform.WindowsSocket](headlesswindows.NewWindows())
	c.BindSocket[input.KeyboardMouseSocket](h.keyboardMouse)
	c.BindSocket[input.GamepadSocket](h.gamepads)
	platformTasks, _ := c.Resource[platform.Tasks]()
	inputTasks, _ := c.Resource[input.Tasks]()
	manager, _ := c.Resource[*platform.WindowManager]()
	h.first = manager.Open(platform.WindowEntry{Title: "first"})
	h.second = manager.Open(platform.WindowEntry{Title: "second"})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event pumpEvent) (pumpEvent, kernel.JobHandle) {
		pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, in)
		return event, ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle()).Handle()
	})
	return nil
}

func (*sourcesHarness) Start(*kernel.Kernel) error { return nil }

func (*sourcesHarness) Stop(*kernel.Kernel) error { return nil }

func (*sourcesHarness) Destroy() error { return nil }

// pump runs ProcessEvents and then ProcessInput, ticking the main thread until
// both have run.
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
			return
		default:
		}
		if time.Now().After(deadline) {
			h.t.Fatal("a pump did not finish in 5s")
		}
		runtime.Gosched()
	}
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

// makeAxes answers the axes of a gamepad, each at rest but leftX.
func makeAxes(leftX float32) []input.GamepadAxisEntry {
	return []input.GamepadAxisEntry{
		{Axis: "GamepadAxisLeftX", Value: leftX},
		{Axis: "GamepadAxisLeftY"},
		{Axis: "GamepadAxisRightX"},
		{Axis: "GamepadAxisRightY"},
		{Axis: "GamepadAxisLeftTrigger"},
		{Axis: "GamepadAxisRightTrigger"},
	}
}

// With nothing held, input_state answers each list empty, not absent, and
// every window's pointer outside it, by the window's title.
func TestInputStateAnswersNothingHeldAsEmptyLists(t *testing.T) {
	h := spawnSources(t)

	got, err := h.caller.caller.Call[input.StateResponse](h.kernel, input.PluginName, "state", input.StateRequest{})
	if err != nil {
		t.Fatal(err)
	}
	encoded, err := json.Marshal(got)
	if err != nil {
		t.Fatal(err)
	}
	want := `{"keys":[],"modifiers":[],"pointers":[{"window":"first","x":0,"y":0,"inside":false},{"window":"second","x":0,"y":0,"inside":false}],"gamepads":[]}`
	if string(encoded) != want {
		t.Errorf("input_state answered %s, want %s", encoded, want)
	}
}

// input_state answers the keys, modifiers, pointers and gamepads as the
// sources set them, and follows their releases, leaves and disconnections.
func TestInputStateAnswersWhatTheSourcesSet(t *testing.T) {
	h := spawnSources(t)

	h.keyboardMouse.SetModifiers(input.ModifierCapsLock)
	h.keyboardMouse.MovePointer(h.second, platform.Point{X: 10, Y: 20})
	h.keyboardMouse.PressKey(h.second, input.KeyLeftShift)
	h.keyboardMouse.PressKey(h.second, input.KeyW)
	h.keyboardMouse.PressKey(h.second, input.KeyMouseLeft)
	slot := h.gamepads.Connect(input.GamepadTypeXbox, "Pad")
	h.gamepads.PressButton(slot, input.KeyGamepadSouth)
	h.gamepads.MoveAxis(slot, input.GamepadAxisLeftX, -0.5)
	h.pump()
	h.expectState("keys pressed, the pointer moved in and a gamepad played", input.StateResponse{
		Keys:      []input.HeldKeyEntry{{Key: input.KeyW}, {Key: input.KeyLeftShift}, {Key: input.KeyMouseLeft}},
		Modifiers: []string{"ModifierShift", "ModifierCapsLock"},
		Pointers: []input.PointerEntry{
			{Window: "first"},
			{Window: "second", X: 10, Y: 20, Inside: true},
		},
		Gamepads: []input.GamepadEntry{{
			Slot:    slot,
			Name:    "Pad",
			Type:    "GamepadTypeXbox",
			Buttons: []input.Key{input.KeyGamepadSouth, input.KeyGamepadOK},
			Axes:    makeAxes(-0.5),
		}},
	})

	h.keyboardMouse.ReleaseKey(h.second, input.KeyLeftShift)
	h.keyboardMouse.MovePointerOut()
	h.gamepads.Disconnect(slot)
	h.pump()
	h.expectState("Shift released, the pointer moved out and the gamepad disconnected", input.StateResponse{
		Keys:      []input.HeldKeyEntry{{Key: input.KeyW}, {Key: input.KeyMouseLeft}},
		Modifiers: []string{"ModifierCapsLock"},
		Pointers: []input.PointerEntry{
			{Window: "first"},
			{Window: "second", X: 10, Y: 20},
		},
		Gamepads: []input.GamepadEntry{},
	})
}
