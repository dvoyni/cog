package input_test

import (
	"runtime"
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
)

// fake is the implementing plugin: it binds itself as the WindowsSocket,
// over the windows of platform/headless, listed before it, which it takes a
// cursor and changes the test gives them, and as the KeyboardMouseSocket,
// which reports the changes the test gives it, and its gamepads as the
// GamepadSocket.
type fake struct {
	// Windows are the headless plugin's, which it hands the fake as the
	// kernel spawns.
	*headless.Windows
	// windowChanges are what the next Pump reports beside the headless
	// windows' own, changes what the next AppendChanges does.
	windowChanges []platform.WindowChange
	changes       []input.Change
	// bindsKeyboardMouse is whether the fake binds the KeyboardMouseSocket.
	bindsKeyboardMouse bool
	gamepads           *fakeGamepads
	// layout is what Label answers, and labelled every key it was asked for.
	layout   map[input.Key]rune
	labelled []input.Key
	// cursorModes is every window's effective cursor mode, which SetCursor
	// sets to the requested one.
	cursorModes map[platform.Window]platform.CursorMode
	// told are the calls of SetEdited and SetEditedArea, as editedCall and
	// areaCall, since the test last took them.
	told []any
}

// editedCall is a call of the fake's SetEdited.
type editedCall struct {
	window platform.Window
	edited bool
}

// areaCall is a call of the fake's SetEditedArea.
type areaCall struct {
	window platform.Window
	area   platform.Rect
	cursor int
}

func newFake() *fake {
	return &fake{
		bindsKeyboardMouse: true,
		gamepads:           &fakeGamepads{names: map[int]string{}},
		cursorModes:        map[platform.Window]platform.CursorMode{},
	}
}

func (*fake) Name() kernel.PluginName { return "fake" }

func (*fake) Dependencies() []kernel.PluginName { return nil }

func (f *fake) Init(c *kernel.Configurator, _ any) error {
	c.BindSocket(func(platform.WindowsSocket, bool, bool) platform.WindowsSocket { return f }) // over the headless windows it replaces
	if f.bindsKeyboardMouse {
		c.BindSocket(kernel.Fill[input.KeyboardMouseSocket](f))
	}
	c.BindSocket(kernel.Fill[input.GamepadSocket](f.gamepads))
	return nil
}

func (*fake) Start(*kernel.Kernel) error { return nil }

func (*fake) Stop(*kernel.Kernel) error { return nil }

func (*fake) Destroy() error { return nil }

func (f *fake) SetCursor(window platform.Window, cursor platform.CursorRequest) error {
	f.cursorModes[window] = cursor.Mode
	return nil
}

func (f *fake) EffectiveCursorMode(window platform.Window) platform.CursorMode {
	return f.cursorModes[window]
}

func (f *fake) Pump(changes []platform.WindowChange) []platform.WindowChange {
	changes = append(f.Windows.Pump(changes), f.windowChanges...)
	f.windowChanges = f.windowChanges[:0]
	return changes
}

func (f *fake) AppendChanges(changes []input.Change) []input.Change {
	changes = append(changes, f.changes...)
	f.changes = f.changes[:0]
	return changes
}

func (f *fake) Label(key input.Key) rune {
	f.labelled = append(f.labelled, key)
	return f.layout[key]
}

func (f *fake) SetEdited(window platform.Window, edited bool) {
	f.told = append(f.told, editedCall{window: window, edited: edited})
}

func (f *fake) SetEditedArea(window platform.Window, area platform.Rect, cursor int) {
	f.told = append(f.told, areaCall{window: window, area: area, cursor: cursor})
}

// report queues changes for the next AppendChanges.
func (f *fake) report(changes ...input.Change) {
	f.changes = append(f.changes, changes...)
}

// reportFocus queues window's gain or loss of the focus for both the next Pump
// and the next AppendChanges, as an implementation reports it.
func (f *fake) reportFocus(window platform.Window, focused bool) {
	f.Windows.SetFocused(window, focused)
	f.report(input.Change{Kind: input.ChangeFocus, Window: window, Focused: focused})
}

// fakeGamepads is the GamepadSocket the fake binds, which reports the changes
// the test gives it.
type fakeGamepads struct {
	changes []input.Change
	names   map[int]string
}

func (g *fakeGamepads) AppendChanges(changes []input.Change) []input.Change {
	changes = append(changes, g.changes...)
	g.changes = g.changes[:0]
	return changes
}

func (g *fakeGamepads) Name(slot int) string { return g.names[slot] }

// report queues changes for the next AppendChanges.
func (g *fakeGamepads) report(changes ...input.Change) {
	g.changes = append(g.changes, changes...)
}

// pumpEvent asks the harness to run its edits under the write locks of the
// WindowManager and HiddenPointers, and of the KeyboardGamepad and
// EditedTextFields, then ProcessEvents, then ProcessInput.
type pumpEvent struct{}

// harness is a kernel of the fake, platform, input and a test plugin, which
// runs ProcessEvents and ProcessInput on demand and records every event they
// publish.
type harness struct {
	t                   testing.TB
	supervisor          *kernel.Supervisor
	kernel              *kernel.Kernel
	fake                *fake
	manager             *platform.WindowManager
	state               *input.State
	edit                func(manager *platform.WindowManager, hiddenPointers *input.HiddenPointers)
	editKeyboardGamepad func(keyboardGamepad input.WriteKeyboardGamepad, editedTextFields input.WriteEditedTextFields)
	editFingerMice      func(fingerMice *input.FingerMice)
	finished            *kernel.Signal
	mutex               sync.Mutex
	published           []any
	errors              []error
}

// spawn spawns platform/headless, the fake, platform, input, the harness and
// then plugins. The supervisor quits when the test ends.
func spawn(t testing.TB, f *fake, plugins ...kernel.Plugin) *harness {
	t.Helper()
	h := &harness{t: t, fake: f, finished: kernel.NewSignal()}
	h.supervisor = kernel.NewSupervisor(h)
	t.Cleanup(h.supervisor.Terminate)
	configs := map[kernel.PluginName]any{
		headless.PluginName: &headless.Config{TakeWindows: func(windows *headless.Windows) { f.Windows = windows }},
	}
	id, err := h.supervisor.Spawn(configs, 2, append([]kernel.Plugin{headless.NewPlugin(), f, platform.NewPlugin(), input.NewPlugin(), h}, plugins...)...)
	if err != nil {
		t.Fatal(err)
	}
	h.kernel = h.supervisor.GetKernel(id)
	return h
}

func (*harness) Name() kernel.PluginName { return "test" }

func (*harness) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName}
}

func (h *harness) Init(c *kernel.Configurator, _ any) error {
	platformTasks, _ := c.Resource[platform.Tasks]()
	inputTasks, _ := c.Resource[input.Tasks]()
	h.manager, _ = c.Resource[*platform.WindowManager]()
	h.state, _ = c.Resource[*input.State]()
	edit := c.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager], hiddenPointers kernel.Write[*input.HiddenPointers]) kernel.NoResult {
		if h.edit != nil {
			h.edit(manager.Get(), hiddenPointers.Get())
		}
		return kernel.NoResult{}
	})
	editKeyboardGamepad := c.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, keyboardGamepad kernel.Write[input.KeyboardGamepad], editedTextFields kernel.Write[input.EditedTextFields]) kernel.NoResult {
		if h.editKeyboardGamepad != nil {
			h.editKeyboardGamepad(input.ElevateKeyboardGamepad(keyboardGamepad), input.ElevateEditedTextFields(editedTextFields))
		}
		return kernel.NoResult{}
	})
	editFingerMice := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, fingerMice kernel.Write[*input.FingerMice]) kernel.NoResult {
		if h.editFingerMice != nil {
			h.editFingerMice(fingerMice.Get())
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event pumpEvent) (pumpEvent, kernel.JobHandle) {
		edited := ex.Schedule(edit, kernel.NoArg{}, in)
		keyboardGamepadEdited := ex.Schedule(editKeyboardGamepad, kernel.NoArg{}, edited.Handle())
		fingerMiceEdited := ex.Schedule(editFingerMice, kernel.NoArg{}, keyboardGamepadEdited.Handle())
		pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, fingerMiceEdited.Handle())
		return event, ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle()).Handle()
	})
	subscribeRecord[platform.WindowOpenedEvent](c, h)
	subscribeRecord[platform.WindowClosedEvent](c, h)
	subscribeRecord[platform.FocusEvent](c, h)
	subscribeRecord[input.KeyEvent](c, h)
	subscribeRecord[input.TextEvent](c, h)
	subscribeRecord[input.LayoutChangedEvent](c, h)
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

func (h *harness) LogErr(source kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.errors = append(h.errors, err)
}

func (*harness) LogWarn(source kernel.KernelID, message string, args ...any) {}

func (*harness) LogDebug(source kernel.KernelID, message string, args ...any) {}

func (h *harness) record(event any) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.published = append(h.published, event)
}

// recorder is a harness that records the events published to it.
type recorder interface {
	record(event any)
}

// subscribeRecord has h record every E.
func subscribeRecord[E any](c *kernel.Configurator, h recorder) {
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event E) (E, kernel.JobHandle) {
		h.record(event)
		return event, in
	})
}

// pump runs ProcessEvents and then ProcessInput, as an application's handler
// does, ticking the main thread until both have run.
func (h *harness) pump() {
	h.t.Helper()
	_, out := h.kernel.Publish(pumpEvent{})
	h.kernel.Notify(h.finished, out)
	deadline := time.Now().Add(5 * time.Second)
	for {
		h.supervisor.TickMainThread()
		select {
		case <-h.finished.C():
			return
		default:
		}
		if time.Now().After(deadline) {
			h.t.Fatal("a pump did not finish in 5s")
		}
		runtime.Gosched()
	}
}

// pumpUntil pumps until done delivers, failing the test after 5s.
func (h *harness) pumpUntil(done <-chan struct{}) {
	h.t.Helper()
	deadline := time.Now().Add(5 * time.Second)
	for {
		h.pump()
		select {
		case <-done:
			return
		default:
		}
		if time.Now().After(deadline) {
			h.t.Fatal("a call was not answered in 5s")
		}
	}
}

// pumpAfter runs edit under the write locks, and then pumps.
func (h *harness) pumpAfter(edit func(manager *platform.WindowManager, hiddenPointers *input.HiddenPointers)) {
	h.t.Helper()
	h.edit = edit
	h.pump()
	h.edit = nil
}

// pumpAfterKeyboardGamepad runs edit under the write locks, and then pumps.
func (h *harness) pumpAfterKeyboardGamepad(edit func(keyboardGamepad input.WriteKeyboardGamepad, editedTextFields input.WriteEditedTextFields)) {
	h.t.Helper()
	h.editKeyboardGamepad = edit
	h.pump()
	h.editKeyboardGamepad = nil
}

// open opens a window and pumps.
func (h *harness) open() platform.Window {
	h.t.Helper()
	var window platform.Window
	h.pumpAfter(func(manager *platform.WindowManager, _ *input.HiddenPointers) {
		window = manager.Open(platform.WindowEntry{Size: platform.Size{Width: 640, Height: 480}})
	})
	return window
}

// openFocused opens a window, which takes the focus, and drops what that
// published.
func (h *harness) openFocused() platform.Window {
	h.t.Helper()
	window := h.open()
	if !h.manager.IsFocused(window) {
		h.t.Fatal("the window opened without the focus")
	}
	h.takePublished()
	return window
}

// close closes window and pumps.
func (h *harness) close(window platform.Window) {
	h.t.Helper()
	h.pumpAfter(func(manager *platform.WindowManager, _ *input.HiddenPointers) { manager.Close(window) })
}

// setHidden hides or shows window's pointer and pumps.
func (h *harness) setHidden(window platform.Window, hidden bool) {
	h.t.Helper()
	h.pumpAfter(func(_ *platform.WindowManager, hiddenPointers *input.HiddenPointers) {
		hiddenPointers.SetHidden(window, hidden)
	})
}

// pumpAfterFingerMice runs edit under the write lock, and then pumps.
func (h *harness) pumpAfterFingerMice(edit func(fingerMice *input.FingerMice)) {
	h.t.Helper()
	h.editFingerMice = edit
	h.pump()
	h.editFingerMice = nil
}

// setFingerMouse makes window's mouse a finger mouse, or a mouse again when on
// is false, and pumps.
func (h *harness) setFingerMouse(window platform.Window, on bool) {
	h.t.Helper()
	h.pumpAfterFingerMice(func(fingerMice *input.FingerMice) { fingerMice.SetFingerMouse(window, on) })
}

// setCursorMode requests mode for window's cursor and pumps.
func (h *harness) setCursorMode(window platform.Window, mode platform.CursorMode) {
	h.t.Helper()
	h.pumpAfter(func(manager *platform.WindowManager, _ *input.HiddenPointers) { manager.SetCursorMode(window, mode) })
}

// setCursorPosition moves window's cursor to position and pumps.
func (h *harness) setCursorPosition(window platform.Window, position platform.Point) {
	h.t.Helper()
	h.pumpAfter(func(manager *platform.WindowManager, _ *input.HiddenPointers) {
		manager.SetCursorPosition(window, position)
	})
}

// takePublished answers the events published since the last call.
func (h *harness) takePublished() []any {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	published := h.published
	h.published = nil
	return published
}

// takeLogged answers the errors logged since the last call.
func (h *harness) takeLogged() []error {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	logged := h.errors
	h.errors = nil
	return logged
}

// expectPublished checks the events published since the last check against
// want, and that no error was logged.
func (h *harness) expectPublished(what string, want ...any) {
	h.t.Helper()
	if got := h.takePublished(); !slices.Equal(got, want) {
		h.t.Fatalf("%s published\n%v\nwant\n%v", what, got, want)
	}
	if logged := h.takeLogged(); len(logged) != 0 {
		h.t.Fatalf("%s logged %v", what, logged)
	}
}

// expectPointer checks the state's pointer in window against position and
// inside.
func (h *harness) expectPointer(window platform.Window, position platform.Point, inside bool) {
	h.t.Helper()
	if got := h.state.PointerPosition(window); got != position {
		h.t.Errorf("the pointer of %v is at %v, want %v", window, got, position)
	}
	if got := h.state.IsPointerInside(window); got != inside {
		h.t.Errorf("the pointer inside %v is %v, want %v", window, got, inside)
	}
}

// expectHeld checks whether each key is held against want.
func (h *harness) expectHeld(want map[input.Key]bool) {
	h.t.Helper()
	for key, held := range want {
		if got := h.state.IsHeld(key); got != held {
			h.t.Errorf("%v held is %v, want %v", key, got, held)
		}
	}
}

// keyChange is a key change of window.
func keyChange(window platform.Window, key input.Key, pressed bool, modifiers input.Modifiers) input.Change {
	return input.Change{Kind: input.ChangeKey, Window: window, Key: key, Pressed: pressed, Modifiers: modifiers}
}

// pointerChange is a pointer change of kind in window, at position.
func pointerChange(kind input.ChangeKind, window platform.Window, position platform.Point) input.Change {
	return input.Change{Kind: kind, Window: window, Position: position}
}

// makeConnection makes the change of a gamepad of gamepadType connected in slot.
func makeConnection(slot int, gamepadType input.GamepadType) input.Change {
	return input.Change{Kind: input.ChangeGamepadConnected, Slot: slot, GamepadType: gamepadType}
}

// makeDisconnection makes the change of the gamepad in slot disconnected.
func makeDisconnection(slot int) input.Change {
	return input.Change{Kind: input.ChangeGamepadDisconnected, Slot: slot}
}

// makeButtonChange makes a button change of the gamepad in slot.
func makeButtonChange(slot int, button input.Key, pressed bool) input.Change {
	return input.Change{Kind: input.ChangeGamepadButton, Slot: slot, Key: button, Pressed: pressed}
}

// makeAxisChange makes an axis change of the gamepad in slot.
func makeAxisChange(slot int, axis input.GamepadAxis, value float32) input.Change {
	return input.Change{Kind: input.ChangeGamepadAxis, Slot: slot, Axis: axis, AxisValue: value}
}
