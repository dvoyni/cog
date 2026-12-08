package headless_test

import (
	"runtime"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/input/headless"
	"github.com/dvoyni/cog/plugins/platform"
	headlesswindows "github.com/dvoyni/cog/plugins/platform/headless"
)

// pumpEvent asks the harness to run ProcessEvents and then ProcessInput.
type pumpEvent struct{}

// harness is a kernel of platform, input, platform/headless, handing the
// harness its windows, the plugin, handing it its keyboard and mouse and
// gamepads, and a test plugin, with two windows open, the second focused,
// which records the input events published, and the focus changes and closes
// of windows.
type harness struct {
	t             *testing.T
	supervisor    *kernel.Supervisor
	kernel        *kernel.Kernel
	windows       *headlesswindows.Windows
	keyboardMouse *headless.KeyboardMouse
	gamepads      *headless.Gamepads
	state         *input.State
	first, second platform.Window
	// closing is the window each pump closes first, zero for none.
	closing   platform.Window
	published []any
}

// newHarness spawns the harness and pumps its two windows open.
func newHarness(t *testing.T) *harness {
	t.Helper()
	h := &harness{t: t}
	h.supervisor = kernel.NewSupervisor(nil)
	t.Cleanup(h.supervisor.Terminate)
	configs := map[kernel.PluginName]any{
		headless.PluginName: &headless.Config{
			TakeKeyboardMouse: func(keyboardMouse *headless.KeyboardMouse) { h.keyboardMouse = keyboardMouse },
			TakeGamepads:      func(gamepads *headless.Gamepads) { h.gamepads = gamepads },
		},
		headlesswindows.PluginName: &headlesswindows.Config{TakeWindows: func(windows *headlesswindows.Windows) { h.windows = windows }},
	}
	id, err := h.supervisor.Spawn(configs, 1, platform.NewPlugin(), input.NewPlugin(), headlesswindows.NewPlugin(), headless.NewPlugin(), h)
	if err != nil {
		t.Fatal(err)
	}
	h.kernel = h.supervisor.GetKernel(id)
	h.pump()
	h.published = nil
	return h
}

func (*harness) Name() kernel.PluginName { return "test" }

func (*harness) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName}
}

func (h *harness) Init(c *kernel.Configurator, _ any) error {
	platformTasks, _ := c.Resource[platform.Tasks]()
	inputTasks, _ := c.Resource[input.Tasks]()
	h.state, _ = c.Resource[*input.State]()
	manager, _ := c.Resource[*platform.WindowManager]()
	h.first = manager.Open(platform.WindowEntry{})
	h.second = manager.Open(platform.WindowEntry{})
	closeWindow := c.RegisterTask1(func(k *kernel.Kernel, window platform.Window, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
		manager.Get().Close(window)
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event pumpEvent) (pumpEvent, kernel.JobHandle) {
		closed := ex.Schedule(closeWindow, h.closing, in)
		pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, closed.Handle())
		return event, ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle()).Handle()
	})
	subscribeRecord[platform.WindowClosedEvent](c, h)
	subscribeRecord[platform.FocusEvent](c, h)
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

func (*harness) Start(*kernel.Kernel) error { return nil }

func (*harness) Stop(*kernel.Kernel) error { return nil }

func (*harness) Destroy() error { return nil }

// subscribeRecord records every E into h.published, from ProcessInput's job,
// which pump waits for.
func subscribeRecord[E any](c *kernel.Configurator, h *harness) {
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event E) (E, kernel.JobHandle) {
		h.published = append(h.published, event)
		return event, in
	})
}

// pump runs ProcessEvents and then ProcessInput, ticking the main thread until
// both have run.
func (h *harness) pump() {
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

// pumpWhile pumps until play, run in a goroutine of its own, has returned, and
// then once more.
func (h *harness) pumpWhile(play func()) {
	h.t.Helper()
	done := make(chan struct{})
	go func() {
		play()
		close(done)
	}()
	for running := true; running; {
		select {
		case <-done:
			running = false
		default:
		}
		h.pump()
	}
}

// expectPublished pumps, and checks the events published since the last check
// against want.
func (h *harness) expectPublished(want ...any) {
	h.t.Helper()
	h.pump()
	if !slices.Equal(h.published, want) {
		h.t.Errorf("published\n%v\nwant\n%v", h.published, want)
	}
	h.published = nil
}

func TestThePointerMovesThroughTheWindowsItIsMovedIn(t *testing.T) {
	h := newHarness(t)

	h.keyboardMouse.MovePointer(h.first, platform.Point{X: 10, Y: 20})
	h.keyboardMouse.MovePointer(h.first, platform.Point{X: 13, Y: 24})
	h.expectPublished(
		input.PointerEnterEvent{Window: h.first},
		input.PointerMoveEvent{Window: h.first, Position: platform.Point{X: 13, Y: 24}, Delta: platform.Point{X: 3, Y: 4}},
	)
	if !h.state.IsPointerInside(h.first) || h.state.PointerPosition(h.first) != (platform.Point{X: 13, Y: 24}) {
		t.Errorf("the pointer is inside %v at %v", h.state.IsPointerInside(h.first), h.state.PointerPosition(h.first))
	}

	h.keyboardMouse.MovePointer(h.second, platform.Point{X: 1, Y: 1})
	h.expectPublished(
		input.PointerLeaveEvent{Window: h.first},
		input.PointerEnterEvent{Window: h.second},
		input.PointerMoveEvent{Window: h.second, Position: platform.Point{X: 1, Y: 1}},
	)

	h.keyboardMouse.MovePointerOut()
	h.keyboardMouse.MovePointerOut()
	h.expectPublished(input.PointerLeaveEvent{Window: h.second})

	h.keyboardMouse.MovePointer(h.second, platform.Point{X: 1, Y: 1})
	h.expectPublished(
		input.PointerEnterEvent{Window: h.second},
		input.PointerMoveEvent{Window: h.second, Position: platform.Point{X: 1, Y: 1}},
	)
}

func TestKeysArePressedWithTheModifiersHeldAndButtonsAtThePointer(t *testing.T) {
	h := newHarness(t)

	h.keyboardMouse.MovePointer(h.first, platform.Point{X: 5, Y: 6})
	h.pump()
	h.published = nil
	h.keyboardMouse.PressKey(h.first, input.KeyLeftShift)
	h.keyboardMouse.PressKey(h.first, input.KeyA)
	h.keyboardMouse.PressKey(h.first, input.KeyA)
	h.keyboardMouse.PressKey(h.first, input.KeyMouseLeft)
	h.keyboardMouse.ReleaseKey(h.first, input.KeyLeftShift)
	h.keyboardMouse.ReleaseKey(h.first, input.KeyMouseLeft)
	h.expectPublished(
		input.KeyEvent{Window: h.first, Key: input.KeyLeftShift, Pressed: true, Modifiers: input.ModifierShift},
		input.KeyEvent{Window: h.first, Key: input.KeyA, Pressed: true, Modifiers: input.ModifierShift},
		input.KeyEvent{Window: h.first, Key: input.KeyA, Pressed: true, Repeat: true, Modifiers: input.ModifierShift},
		input.KeyEvent{Window: h.first, Key: input.KeyMouseLeft, Pressed: true, Modifiers: input.ModifierShift, Position: platform.Point{X: 5, Y: 6}},
		input.KeyEvent{Window: h.first, Key: input.KeyLeftShift},
		input.KeyEvent{Window: h.first, Key: input.KeyMouseLeft, Position: platform.Point{X: 5, Y: 6}},
	)
	if !h.state.IsHeld(input.KeyA) || h.state.IsHeld(input.KeyMouseLeft) {
		t.Errorf("KeyA is held %v and KeyMouseLeft %v, want KeyA alone", h.state.IsHeld(input.KeyA), h.state.IsHeld(input.KeyMouseLeft))
	}
}

func TestTextIsTypedACharacterAtATimeAndScrollsAreInTheirUnit(t *testing.T) {
	h := newHarness(t)

	h.keyboardMouse.Type(h.first, "hé")
	h.keyboardMouse.Scroll(h.first, platform.Point{Y: 1}, true)
	h.keyboardMouse.Scroll(h.first, platform.Point{X: 2.5}, false)
	h.expectPublished(
		input.TextEvent{Window: h.first, Char: 'h'},
		input.TextEvent{Window: h.first, Char: 'é'},
		input.ScrollEvent{Window: h.first, Delta: platform.Point{Y: 1}, Lines: true},
		input.ScrollEvent{Window: h.first, Delta: platform.Point{X: 2.5}},
	)
	h.expectPublished()
}

func TestScrollsAreWhereThePointerIsWithTheModifiersInForce(t *testing.T) {
	h := newHarness(t)
	h.keyboardMouse.MovePointer(h.first, platform.Point{X: 5, Y: 6})
	h.pump()
	h.published = nil

	h.keyboardMouse.PressKey(h.second, input.KeyRightShift)
	h.keyboardMouse.Scroll(h.first, platform.Point{Y: 1}, true)
	h.keyboardMouse.SetModifiers(input.ModifierControl)
	h.keyboardMouse.Scroll(h.first, platform.Point{Y: 1}, true)
	h.keyboardMouse.ReleaseKey(h.second, input.KeyRightShift)
	h.keyboardMouse.Scroll(h.second, platform.Point{Y: 1}, true)
	h.keyboardMouse.SetFocused(h.second, false)
	h.keyboardMouse.Scroll(h.first, platform.Point{Y: 1}, true)
	h.keyboardMouse.SetModifiers(0)
	h.keyboardMouse.Scroll(h.first, platform.Point{Y: 1}, true)
	scroll := func(window platform.Window, position platform.Point, modifiers input.Modifiers) input.ScrollEvent {
		return input.ScrollEvent{Window: window, Delta: platform.Point{Y: 1}, Lines: true, Position: position, Modifiers: modifiers}
	}
	h.expectPublished(
		input.KeyEvent{Window: h.second, Key: input.KeyRightShift, Pressed: true, Modifiers: input.ModifierShift},
		scroll(h.first, platform.Point{X: 5, Y: 6}, input.ModifierShift),
		scroll(h.first, platform.Point{X: 5, Y: 6}, input.ModifierShift|input.ModifierControl),
		input.KeyEvent{Window: h.second, Key: input.KeyRightShift, Modifiers: input.ModifierControl},
		scroll(h.second, platform.Point{}, input.ModifierControl),
		scroll(h.first, platform.Point{X: 5, Y: 6}, input.ModifierControl),
		scroll(h.first, platform.Point{X: 5, Y: 6}, 0),
	)
}

func TestAFocusLossReleasesTheKeysThatWentDownBeforeIt(t *testing.T) {
	h := newHarness(t)

	h.keyboardMouse.PressKey(h.second, input.KeyLeftShift)
	h.keyboardMouse.PressKey(h.second, input.KeyA)
	h.keyboardMouse.SetFocused(h.second, false)
	h.keyboardMouse.SetFocused(h.first, true)
	h.windows.SetFocused(h.first, true)
	h.keyboardMouse.PressKey(h.first, input.KeyD)
	h.expectPublished(
		platform.FocusEvent{Window: h.second},
		platform.FocusEvent{Window: h.first, Focused: true},
		input.KeyEvent{Window: h.second, Key: input.KeyLeftShift, Pressed: true, Modifiers: input.ModifierShift},
		input.KeyEvent{Window: h.second, Key: input.KeyA, Pressed: true, Modifiers: input.ModifierShift},
		input.KeyEvent{Window: h.second, Key: input.KeyA, MadeUp: true},
		input.KeyEvent{Window: h.second, Key: input.KeyLeftShift, MadeUp: true},
		input.KeyEvent{Window: h.first, Key: input.KeyD, Pressed: true},
	)
}

func TestTheFocusedWindowClosedReleasesTheKeysHeldAndAPressAfterItIsNoRepeat(t *testing.T) {
	h := newHarness(t)
	h.keyboardMouse.PressKey(h.second, input.KeyW)
	h.pump()
	h.published = nil

	h.closing = h.second
	h.expectPublished(
		platform.WindowClosedEvent{Window: h.second},
		input.KeyEvent{Window: h.second, Key: input.KeyW, MadeUp: true},
	)

	h.windows.SetFocused(h.first, true)
	h.keyboardMouse.SetFocused(h.first, true)
	h.keyboardMouse.PressKey(h.first, input.KeyW)
	h.expectPublished(
		platform.FocusEvent{Window: h.first, Focused: true},
		input.KeyEvent{Window: h.first, Key: input.KeyW, Pressed: true},
	)
}

func TestCallsFromAnotherGoroutineReachTheRunsInOrder(t *testing.T) {
	h := newHarness(t)
	const typed = "the quick brown fox jumps over the lazy dog"
	h.pumpWhile(func() {
		for _, character := range typed {
			h.keyboardMouse.PressKey(h.second, input.KeyA)
			h.keyboardMouse.Type(h.second, string(character))
			h.keyboardMouse.ReleaseKey(h.second, input.KeyA)
			h.keyboardMouse.MovePointer(h.second, platform.Point{X: 1})
			h.keyboardMouse.SetModifiers(input.ModifierCapsLock)
			h.keyboardMouse.Scroll(h.second, platform.Point{Y: 1}, true)
			h.keyboardMouse.SetFocused(h.second, false)
			h.windows.SetFocused(h.second, false)
			h.windows.SetFocused(h.second, true)
		}
	})
	var got []rune
	for _, event := range h.published {
		if event, ok := event.(input.TextEvent); ok {
			got = append(got, event.Char)
		}
	}
	if string(got) != typed {
		t.Errorf("the runs published %q, want %q", string(got), typed)
	}
}
