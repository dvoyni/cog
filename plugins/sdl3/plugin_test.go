//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3_test

import (
	"fmt"
	"os"
	"path/filepath"
	"reflect"
	"runtime"
	"slices"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sdl3"
	"github.com/dvoyni/cog/plugins/sdl3/internal/sdl"
	redist "github.com/dvoyni/cog/redist/sdl3"
)

// init keeps the main goroutine on the main thread, where TestMain runs what
// the tests send to mainThread: SDL is started, called and stopped there.
func init() { runtime.LockOSThread() }

// mainThread takes the functions the tests run on the main thread.
var mainThread = make(chan func())

func TestMain(m *testing.M) {
	exitCode := make(chan int)
	go func() { exitCode <- m.Run() }()
	for {
		select {
		case run := <-mainThread:
			run()
		case code := <-exitCode:
			os.Exit(code)
		}
	}
}

// onMainThread runs run on the main thread, and waits for it.
func onMainThread(run func()) {
	finished := make(chan struct{})
	mainThread <- func() {
		defer close(finished)
		run()
	}
	<-finished
}

// pumpEvent runs the harness's edit under the WindowManager's write lock and
// its editFields under EditedTextFields', then ProcessEvents and
// ProcessInput.
type pumpEvent struct{}

// readStateEvent runs the harness's readState under input's State's read
// lock.
type readStateEvent struct{}

// useKeyboardEvent runs the harness's useKeyboard under platform's
// OnScreenKeyboard's write lock.
type useKeyboardEvent struct{}

// harness spawns a kernel of platform, input, sdl3 and itself from the main
// thread, edits its WindowManager and pumps, reads input's State, uses
// platform's on-screen keyboard, records the window events platform
// publishes, and apart from them input's, and quits it, failing the test on
// every error logged.
type harness struct {
	t          *testing.T
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	plugin     *sdl3.Plugin
	edit       func(manager *platform.WindowManager)
	editFields func(fields input.WriteEditedTextFields)
	readState  func(state *input.State)
	// useKeyboard is what useKeyboardEvent runs.
	useKeyboard func(keyboard platform.WriteOnScreenKeyboard)
	// inputSkipped has pump run no ProcessInput.
	inputSkipped bool
	mutex        sync.Mutex
	logged       []error
	// published is every window opened, closed and asked to close, and
	// changed every focus, resize, monitor's metrics and safe area, in the
	// order platform published them; inputPublished is input's events, which takeInput takes.
	published      []any
	changed        []any
	inputPublished []any
	quitted        bool
}

func newHarness(t *testing.T) *harness {
	t.Helper()
	h := &harness{t: t}
	h.supervisor = kernel.NewSupervisor(h)
	t.Cleanup(func() {
		if !h.quitted && !h.quit() {
			t.Error("the kernel did not quit in 5s")
		}
		h.mutex.Lock()
		defer h.mutex.Unlock()
		for _, err := range h.logged {
			t.Errorf("logged %v", err)
		}
	})
	return h
}

// spawn spawns the kernel with sdl3's config, and answers Spawn's error. It
// skips the test on Linux with no display.
func (h *harness) spawn(config *sdl3.Config) error {
	h.t.Helper()
	if runtime.GOOS == "linux" && os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "" {
		h.t.Skip("no display")
	}
	var err error
	onMainThread(func() {
		var id kernel.KernelID
		h.plugin = sdl3.NewPlugin()
		id, err = h.supervisor.Spawn(map[kernel.PluginName]any{sdl3.PluginName: config}, 2, platform.NewPlugin(), input.NewPlugin(), h.plugin, h)
		h.kernel = h.supervisor.GetKernel(id)
	})
	return err
}

// mustSpawn spawns as spawn does, and fails the test on an error.
func (h *harness) mustSpawn(config *sdl3.Config) {
	h.t.Helper()
	if err := h.spawn(config); err != nil {
		h.t.Fatal(err)
	}
}

// pump runs edit, unless nil, over the WindowManager under its write lock,
// then ProcessEvents and ProcessInput, unless inputSkipped, ticking the main
// thread until they have run.
func (h *harness) pump(edit func(manager *platform.WindowManager)) {
	h.t.Helper()
	h.edit = edit
	publishAndWait(h, pumpEvent{})
}

// publishAndWait publishes event, ticking the main thread until its jobs have
// run.
func publishAndWait[E any](h *harness, event E) {
	h.t.Helper()
	finished := false
	onMainThread(func() {
		_, out := h.kernel.Publish(event)
		signal := kernel.NewSignal()
		h.kernel.Notify(signal, out)
		finished = h.tickUntil(signal.C())
	})
	if !finished {
		h.t.Fatalf("the jobs of %T did not finish in 5s", event)
	}
}

// openWindow opens entry and pumps, then pushes SDL's keymap change and
// pumps, as SDL sends one once a window opens on Wayland, whose keyboard
// delivers its keymap then. It fails the test unless the window opened, and
// answers it, with what the pumps published taken, input's events with the
// window's, so that a test starts from no input published.
func (h *harness) openWindow(entry platform.WindowEntry) platform.Window {
	h.t.Helper()
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(entry) })
	h.pushed(sdl3.PushKeymapChanged)
	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowOpenedEvent{Window: window}}) {
		h.t.Fatalf("opening published %v, want the window opened", published)
	}
	h.takeInput()
	return window
}

// takePublished answers the windows opened, closed and asked to close since
// its last call.
func (h *harness) takePublished() []any { return h.take(&h.published) }

// takeChanged answers the focus, resize, monitor and safe area events
// published since its last call.
func (h *harness) takeChanged() []any { return h.take(&h.changed) }

// take answers what recorded holds, emptying it.
func (h *harness) take(recorded *[]any) []any {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	taken := *recorded
	*recorded = nil
	return taken
}

// pumpUntil pumps until done, which reads the WindowManager before each
// pump, answers true, and answers false when that takes over 5s.
func (h *harness) pumpUntil(done func(manager *platform.WindowManager) bool) bool {
	h.t.Helper()
	finished := false
	for deadline := time.Now().Add(5 * time.Second); !finished && time.Now().Before(deadline); {
		h.pump(func(manager *platform.WindowManager) { finished = done(manager) })
	}
	return finished
}

// takeLogged answers the errors logged since its last call, which then fail
// the test no more.
func (h *harness) takeLogged() []error {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	logged := h.logged
	h.logged = nil
	return logged
}

// quit quits the supervisor, ticking the main thread until it is done, and
// answers whether that took 5s or less.
func (h *harness) quit() bool {
	h.quitted = true
	finished := false
	onMainThread(func() {
		h.supervisor.Quit()
		finished = h.tickUntil(h.supervisor.Done())
	})
	return finished
}

// tickUntil ticks the main thread until done is closed, and answers false
// when that takes over 5s.
func (h *harness) tickUntil(done <-chan struct{}) bool {
	deadline := time.Now().Add(5 * time.Second)
	for time.Now().Before(deadline) {
		h.supervisor.TickMainThread()
		select {
		case <-done:
			return true
		case <-time.After(time.Millisecond):
		}
	}
	return false
}

// subscribeRecord records every E published in recorded, under h's mutex.
func subscribeRecord[E any](c *kernel.Configurator, h *harness, recorded *[]any) {
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event E) (E, kernel.JobHandle) {
		h.mutex.Lock()
		*recorded = append(*recorded, event)
		h.mutex.Unlock()
		return event, in
	})
}

func (*harness) Name() kernel.PluginName { return "harness" }

func (*harness) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName}
}

func (h *harness) Init(c *kernel.Configurator, _ any) error {
	platformTasks, _ := c.Resource[platform.Tasks]()
	inputTasks, _ := c.Resource[input.Tasks]()
	edit := c.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager], fields kernel.Write[input.EditedTextFields]) kernel.NoResult {
		if h.edit != nil {
			h.edit(manager.Get())
		}
		if h.editFields != nil {
			h.editFields(input.ElevateEditedTextFields(fields))
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event pumpEvent) (pumpEvent, kernel.JobHandle) {
		edited := ex.Schedule(edit, kernel.NoArg{}, in)
		pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, edited.Handle())
		if h.inputSkipped {
			return event, pump.Handle()
		}
		return event, ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle()).Handle()
	})
	readState := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, state kernel.Read[*input.State]) kernel.NoResult {
		h.readState(state.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readStateEvent) (readStateEvent, kernel.JobHandle) {
		return event, ex.Schedule(readState, kernel.NoArg{}, in).Handle()
	})
	useKeyboard := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, keyboard kernel.Write[platform.OnScreenKeyboard]) kernel.NoResult {
		h.useKeyboard(platform.ElevateOnScreenKeyboard(keyboard))
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event useKeyboardEvent) (useKeyboardEvent, kernel.JobHandle) {
		return event, ex.Schedule(useKeyboard, kernel.NoArg{}, in).Handle()
	})
	subscribeRecord[platform.WindowOpenedEvent](c, h, &h.published)
	subscribeRecord[platform.WindowClosedEvent](c, h, &h.published)
	subscribeRecord[platform.CloseRequestedEvent](c, h, &h.published)
	subscribeRecord[platform.FocusEvent](c, h, &h.changed)
	subscribeRecord[platform.ResizeEvent](c, h, &h.changed)
	subscribeRecord[platform.MonitorMetricsEvent](c, h, &h.changed)
	subscribeRecord[platform.SafeAreaEvent](c, h, &h.changed)
	subscribeRecord[input.KeyEvent](c, h, &h.inputPublished)
	subscribeRecord[input.TextEvent](c, h, &h.inputPublished)
	subscribeRecord[input.LayoutChangedEvent](c, h, &h.inputPublished)
	subscribeRecord[input.PointerEnterEvent](c, h, &h.inputPublished)
	subscribeRecord[input.PointerMoveEvent](c, h, &h.inputPublished)
	subscribeRecord[input.PointerLeaveEvent](c, h, &h.inputPublished)
	subscribeRecord[input.ScrollEvent](c, h, &h.inputPublished)
	return nil
}

func (*harness) Start(*kernel.Kernel) error { return nil }

func (*harness) Stop(*kernel.Kernel) error { return nil }

func (*harness) Destroy() error { return nil }

func (h *harness) LogErr(source kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.logged = append(h.logged, err)
}

func (*harness) LogWarn(source kernel.KernelID, message string, args ...any) {}

func (*harness) LogDebug(source kernel.KernelID, message string, args ...any) {}

// testWindow is the window the tests open: hidden, so that none takes the
// screen.
var testWindow = platform.WindowEntry{Title: fmt.Sprintf("sdl3 test %d", os.Getpid()), Size: platform.Size{Width: 320, Height: 240}, Hidden: true}

// shownWindow is testWindow shown, for the tests that need the focus or the
// pointer.
var shownWindow = func() platform.WindowEntry {
	shown := testWindow
	shown.Hidden = false
	return shown
}()

func TestWindowsOpenAndCloseThroughTheWindowManager(t *testing.T) {
	for _, hidden := range []bool{true, false} {
		t.Run(fmt.Sprintf("hidden %v", hidden), func(t *testing.T) {
			entry := testWindow
			entry.Hidden = hidden
			h := newHarness(t)
			h.mustSpawn(nil)

			window := h.openWindow(entry)
			h.pump(func(manager *platform.WindowManager) {
				if !manager.IsOpen(window) || manager.Size(window) != entry.Size {
					t.Errorf("the opened window is open %v at %v, want open at %v", manager.IsOpen(window), manager.Size(window), entry.Size)
				}
				framebuffer, scale := manager.FramebufferSize(window), manager.Scale(window)
				if scale <= 0 || framebuffer.Width != int(float32(entry.Size.Width)*scale+0.5) || framebuffer.Height != int(float32(entry.Size.Height)*scale+0.5) {
					t.Errorf("the opened window's framebuffer is %v at scale %v, want its size times its scale", framebuffer, scale)
				}
				manager.Close(window)
			})

			if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: window}}) {
				t.Errorf("closing published %v, want the window closed", published)
			}
		})
	}
}

// wantWindowSystem answers the window system SDL started its video on: on
// Linux the one of the driver SDL picked, X11 or Wayland, which the
// environment does not tell, since SDL takes X11 though there is a Wayland
// display whose compositor lacks protocols it wants, as WSLg's.
func wantWindowSystem(t *testing.T) platform.WindowSystem {
	t.Helper()
	switch runtime.GOOS {
	case "windows":
		return platform.WindowSystemWindows
	case "darwin":
		return platform.WindowSystemMacOS
	}
	var driver string
	onMainThread(func() { driver = sdl3.VideoDriver() })
	switch driver {
	case "x11":
		return platform.WindowSystemX11
	case "wayland":
		return platform.WindowSystemWayland
	}
	t.Fatalf("SDL started its video on the %q driver, want x11 or wayland", driver)
	return 0
}

// TestAnOpenedWindowsNativeHandleIsItsWindowSystems checks the native handle
// as the design's table has it: a display and a window on Windows, X11 and
// Wayland, and on macOS no display and a CAMetalLayer.
func TestAnOpenedWindowsNativeHandleIsItsWindowSystems(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	want := wantWindowSystem(t)

	var native platform.NativeHandle
	h.pump(func(manager *platform.WindowManager) { native = manager.Native(window) })

	if native.System != want || native.Window == 0 {
		t.Fatalf("the opened window's native handle is %+v, want one of window system %v naming a window", native, want)
	}
	if want != platform.WindowSystemMacOS {
		if native.Display == 0 {
			t.Errorf("the opened window's native handle is %+v, want it to name its display", native)
		}
		return
	}
	if native.Display != 0 {
		t.Errorf("the opened window's native handle is %+v, want no display on macOS", native)
	}
	var metalLayer bool
	onMainThread(func() { metalLayer = isMetalLayer(native.Window) })
	if !metalLayer {
		t.Error("the opened window's native window is no CAMetalLayer")
	}
}

func TestTheUsersCloseIsReportedAndKeepsTheWindow(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)

	var requested bool
	onMainThread(func() { requested = sdl3.RequestClose(h.plugin, window) })
	h.pump(nil)

	if !requested {
		t.Fatal("SDL took no close request for the window")
	}
	if published := h.takePublished(); !slices.Equal(published, []any{platform.CloseRequestedEvent{Window: window}}) {
		t.Errorf("the user's close published %v, want the close requested", published)
	}
	h.pump(func(manager *platform.WindowManager) {
		if !manager.IsOpen(window) {
			t.Error("the window closed at the user's close")
		}
	})
}

// TestWhatAWindowHadYetToReportGoesWithItsClose closes a window whose key,
// focus and close request SDL still queues: the close is all that is
// published, platform's and input's.
func TestWhatAWindowHadYetToReportGoesWithItsClose(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	h.takeChanged()

	onMainThread(func() {
		sdl3.PushKey(h.plugin, window, sdl.ScancodeW, sdl.KmodNone, true, false)
		sdl3.ReportFocus(h.plugin, window, true)
		sdl3.RequestClose(h.plugin, window)
	})
	h.pump(func(manager *platform.WindowManager) { manager.Close(window) })

	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: window}}) {
		t.Errorf("closing published %v, want the window closed alone", published)
	}
	if changed, input := h.takeChanged(), h.takeInput(); len(changed) != 0 || len(input) != 0 {
		t.Errorf("closing published %v and %v, want nothing of what the window had yet to report", changed, input)
	}
}

func TestConfigMainWindowOpensAtStart(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(&sdl3.Config{MainWindow: testWindow})

	h.pump(nil)

	published := h.takePublished()
	if len(published) != 1 {
		t.Fatalf("the first pump published %v, want the main window opened", published)
	}
	if _, ok := published[0].(platform.WindowOpenedEvent); !ok {
		t.Errorf("the first pump published %v, want the main window opened", published)
	}
}

func TestAKernelQuitsWithAWindowOpenAndTheNextOpensOneAgain(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	h.openWindow(testWindow)

	if !h.quit() {
		t.Fatal("the kernel did not quit in 5s")
	}
	again := newHarness(t)
	again.mustSpawn(nil)
	again.openWindow(testWindow)
}

func TestALibraryDirHoldingNoSDLFailsTheSpawnNamingTheFile(t *testing.T) {
	directory := t.TempDir()
	path := filepath.Join(directory, filepath.FromSlash(redist.File))
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, []byte("no library"), 0o644); err != nil {
		t.Fatal(err)
	}
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(supervisor.Quit)
	config := &sdl3.Config{LibraryDir: directory}
	_, err := supervisor.Spawn(map[kernel.PluginName]any{sdl3.PluginName: config}, 1, platform.NewPlugin(), sdl3.NewPlugin())
	if err == nil || !strings.Contains(err.Error(), path) {
		t.Errorf("Spawn answered %v, want an error naming %s", err, path)
	}
}

// shownCursor answers the cursor SDL shows, whether it is SDL's default
// cursor, and whether it is visible.
func shownCursor() (cursor uintptr, isDefault, visible bool) {
	onMainThread(func() { cursor, isDefault, visible = sdl3.ShownCursor() })
	return cursor, isDefault, visible
}

// TestEveryCursorShapeShowsACursorOfItsOwn checks, over a window the pointer
// is in, that each shape shows a cursor of SDL's, the default shape SDL's
// default cursor and every other one a cursor no other shape shows, macOS's
// diagonal resizes and wait among them, hidden or visible as asked.
func TestEveryCursorShapeShowsACursorOfItsOwn(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	onMainThread(func() { sdl3.PushMouseCrossing(h.plugin, window, true) })
	h.pump(nil)

	shapes := map[uintptr]platform.CursorShape{}
	for shape := platform.CursorShapeDefault; shape <= platform.CursorShapeWait; shape++ {
		hidden := shape%2 == 1
		h.pump(func(manager *platform.WindowManager) {
			manager.SetCursorShape(window, shape)
			manager.SetCursorHidden(window, hidden)
		})
		cursor, isDefault, visible := shownCursor()
		if cursor == 0 || isDefault != (shape == platform.CursorShapeDefault) || visible == hidden {
			t.Errorf("the shape %d, hidden %v, shows the cursor %#x, SDL's default %v, visible %v", shape, hidden, cursor, isDefault, visible)
		}
		if other, shown := shapes[cursor]; shown {
			t.Errorf("the shape %d shows the cursor the shape %d shows", shape, other)
		}
		shapes[cursor] = shape
	}
}

// TestEachWindowsCursorIsShownAsThePointerEntersIt checks that SDL's
// process-wide cursor is each window's own while the pointer is over it: the
// one asked for the window it enters, a change to it at once, and a change
// to another window's only once the pointer enters that one.
func TestEachWindowsCursorIsShownAsThePointerEntersIt(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	first := h.openWindow(testWindow)
	second := h.openWindow(testWindow)
	h.pump(func(manager *platform.WindowManager) {
		manager.SetCursorShape(first, platform.CursorShapeText)
		manager.SetCursorHidden(first, true)
	})
	enter := func(window platform.Window) {
		onMainThread(func() { sdl3.PushMouseCrossing(h.plugin, window, true) })
		h.pump(nil)
	}

	enter(first)
	text, isDefault, visible := shownCursor()
	if isDefault || visible {
		t.Errorf("the pointer in the first window shows SDL's default %v, visible %v, want its text cursor hidden", isDefault, visible)
	}
	enter(second)
	if _, isDefault, visible := shownCursor(); !isDefault || !visible {
		t.Errorf("the pointer in the second window shows SDL's default %v, visible %v, want SDL's default cursor visible, as asked of none", isDefault, visible)
	}
	h.pump(func(manager *platform.WindowManager) { manager.SetCursorShape(second, platform.CursorShapeCrosshair) })
	crosshair, isDefault, visible := shownCursor()
	if crosshair == text || isDefault || !visible {
		t.Errorf("the second window's crosshair, asked with the pointer in it, shows the first's text cursor %v, SDL's default %v, visible %v, want a cursor of its own visible", crosshair == text, isDefault, visible)
	}
	h.pump(func(manager *platform.WindowManager) {
		manager.SetCursorShape(first, platform.CursorShapeDefault)
		manager.SetCursorHidden(first, false)
	})
	if cursor, _, visible := shownCursor(); cursor != crosshair || !visible {
		t.Error("the first window's cursor, asked with the pointer in the second, changed the cursor shown")
	}
	onMainThread(func() { sdl3.PushMouseCrossing(h.plugin, second, false) })
	h.pump(nil)
	h.pump(func(manager *platform.WindowManager) { manager.SetCursorHidden(second, true) })
	if _, _, visible := shownCursor(); !visible {
		t.Error("the second window's cursor, hidden after the pointer left it, hid the cursor")
	}
	enter(first)
	if _, isDefault, visible := shownCursor(); !isDefault || !visible {
		t.Errorf("the pointer back in the first window shows SDL's default %v, visible %v, want SDL's default cursor visible, as last asked", isDefault, visible)
	}
}

// TestACursorModeReadsNormalInAWindowWithoutTheFocus checks that confining or
// locking the cursor to a hidden window, which has no focus, leaves Normal in
// force.
func TestACursorModeReadsNormalInAWindowWithoutTheFocus(t *testing.T) {
	for _, mode := range []platform.CursorMode{platform.CursorModeConfined, platform.CursorModeLocked} {
		t.Run(fmt.Sprintf("mode %d", mode), func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil)
			window := h.openWindow(testWindow)
			h.pump(func(manager *platform.WindowManager) { manager.SetCursorMode(window, mode) })

			h.pump(func(manager *platform.WindowManager) {
				if effective := manager.EffectiveCursorMode(window); effective != platform.CursorModeNormal {
					t.Errorf("the hidden window's cursor mode in force is %d, want Normal", effective)
				}
			})
		})
	}
}

// TestACursorModeInForceFollowsTheFocus checks that a confined or locked
// window reads its mode while it has the focus, Normal while another window
// has it, and its mode again once the focus is back. It skips where the
// system gives the focus to none of them, as macOS may to a bare test
// binary, where it refuses the mode, as a Wayland compositor without pointer
// constraints does, and where it gives the window shown again no focus.
func TestACursorModeInForceFollowsTheFocus(t *testing.T) {
	for _, mode := range []platform.CursorMode{platform.CursorModeConfined, platform.CursorModeLocked} {
		t.Run(fmt.Sprintf("mode %d", mode), func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil)
			held := h.openWindow(shownWindow)
			h.pump(func(manager *platform.WindowManager) { manager.SetCursorMode(held, mode) })
			inForce := func(want platform.CursorMode) bool {
				return h.pumpUntil(func(manager *platform.WindowManager) bool { return manager.EffectiveCursorMode(held) == want })
			}
			if !inForce(mode) {
				t.Skip("the shown window never took the focus, or the system refused the mode")
			}

			other := h.openWindow(shownWindow)
			if !inForce(platform.CursorModeNormal) {
				t.Skip("the second window shown never took the focus")
			}
			// Showing a window gives it the focus where the system lets it:
			// Windows refuses while another process's window holds the
			// foreground.
			h.pump(func(manager *platform.WindowManager) {
				manager.Close(other)
				manager.SetHidden(held, true)
			})
			h.pump(func(manager *platform.WindowManager) { manager.SetHidden(held, false) })
			if !inForce(mode) {
				t.Skip("the window shown again never took the focus back")
			}
		})
	}
}

// TestTheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged checks that a move
// is applied where the system moves the cursor, and logged as SDL's error
// where it refuses, as a Wayland compositor without pointer warping does.
func TestTheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(shownWindow)
	position := platform.Point{X: 10, Y: 20}

	h.pump(func(manager *platform.WindowManager) { manager.SetCursorPosition(window, position) })

	logged := h.takeLogged()
	var applied platform.Point
	var moves uint64
	h.pump(func(manager *platform.WindowManager) { applied, moves = manager.AppliedCursorPosition(window) })
	if len(logged) == 0 && (applied != position || moves != 1) {
		t.Errorf("the cursor was moved %d times, last to %v, want once to %v", moves, applied, position)
	}
	if len(logged) > 0 && moves != 0 {
		t.Errorf("the cursor was moved to %v although moving it logged %v", applied, logged)
	}
	for _, err := range logged {
		if !strings.Contains(err.Error(), "sdl3: moving the cursor") {
			t.Errorf("moving the cursor logged %v, want SDL's refusal", err)
		}
	}
}

// useOnScreenKeyboard runs use over platform's on-screen keyboard under its
// write lock, ticking the main thread until it has run.
func (h *harness) useOnScreenKeyboard(use func(keyboard platform.WriteOnScreenKeyboard)) {
	h.t.Helper()
	h.useKeyboard = use
	publishAndWait(h, useKeyboardEvent{})
}

// TestTheURLSocketIsBoundOnDesktop checks that sdl3 binds platform's URL
// socket, as the gogpu plugin does, over the system's own command, which no
// test runs, since it would open a browser.
func TestTheURLSocketIsBoundOnDesktop(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)

	sockets := h.kernel.Describe().Sockets
	index := slices.IndexFunc(sockets, func(socket kernel.SocketDescription) bool {
		return socket.Type == reflect.TypeFor[platform.URLSocket]()
	})
	if index < 0 {
		t.Fatal("no plugin declares platform.URLSocket")
	}
	if binders := sockets[index].Binders; !slices.Equal(binders, []kernel.PluginName{sdl3.PluginName}) {
		t.Errorf("platform.URLSocket is bound by %v, want sdl3", binders)
	}
}

// TestTheOnScreenKeyboardOpensNoneOnADesktop checks platform's on-screen
// keyboard in a kernel with sdl3, which binds none: on a desktop SDL shows
// none, so Show opens none and nothing is covered.
func TestTheOnScreenKeyboardOpensNoneOnADesktop(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	opened := true
	covered := platform.Rect{X: -1}

	h.useOnScreenKeyboard(func(keyboard platform.WriteOnScreenKeyboard) {
		opened = keyboard.Show(window, platform.Rect{X: 10, Y: 200, Width: 120, Height: 24})
		covered = keyboard.CoveredArea(window)
		keyboard.Hide(window)
	})

	if opened {
		t.Error("Show answered true, want no keyboard opened on a desktop")
	}
	if covered != (platform.Rect{}) {
		t.Errorf("CoveredArea = %v, want it empty", covered)
	}
}
