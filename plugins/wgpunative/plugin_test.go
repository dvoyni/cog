//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative_test

import (
	"errors"
	"fmt"
	"image"
	"image/color"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"strings"
	"sync"
	"testing"
	"testing/fstest"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sdl3"
	"github.com/dvoyni/cog/plugins/wgpunative"
	redist "github.com/dvoyni/cog/redist/wgpunative"
)

// init keeps the main goroutine on the main thread, where TestMain runs what
// the tests send to mainThread: the kernel is spawned there, and ticked, so
// SDL and the surfaces' pinned tasks run there.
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

// readEvent runs the harness's read under the Device's read lock.
type readEvent struct{}

// writeEvent runs the harness's write under the Device's write lock.
type writeEvent struct{}

// pumpEvent runs the harness's edit under the WindowManager's write lock,
// then ProcessEvents.
type pumpEvent struct{}

// harness spawns a kernel of metronome, platform, gfx, wgpunative and itself,
// with sdl3 for the tests that open windows, from the main thread. It runs a
// function over the Device under its read or write lock, edits the
// WindowManager and pumps, draws frames, counting each DrawEvent, and quits
// the kernel, ticking the main thread, failing the test on every error
// logged.
type harness struct {
	t          *testing.T
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	read       func(device gfx.Device)
	write      func(device gfx.ExclusiveDevice)
	edit       func(manager *platform.WindowManager)
	// readFrame runs over the Device after each frame's acquire, unless nil,
	// and frameEdit then over the WindowManager, before a ProcessEvents run
	// the frame's present waits for, unless nil.
	readFrame func(event gfx.DrawEvent, device gfx.Device)
	frameEdit func(manager *platform.WindowManager)
	quitted   bool
	// mutex guards logged, the errors the kernel logged, and drawn, how many
	// DrawEvents gfx published.
	mutex  sync.Mutex
	logged []error
	drawn  int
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

// spawn spawns the kernel with gfx's and wgpunative's configs, on the main
// thread, and answers Spawn's error.
func (h *harness) spawn(gfxConfig *gfx.Config, config *wgpunative.Config, plugins ...kernel.Plugin) error {
	configs := map[kernel.PluginName]any{gfx.PluginName: gfxConfig, wgpunative.PluginName: config}
	var err error
	onMainThread(func() {
		var id kernel.KernelID
		id, err = h.supervisor.Spawn(configs, 2, slices.Concat([]kernel.Plugin{metronome.NewPlugin(), platform.NewPlugin()}, plugins, []kernel.Plugin{gfx.NewPlugin(), wgpunative.NewPlugin(), h})...)
		h.kernel = h.supervisor.GetKernel(id)
	})
	return err
}

// mustSpawn spawns as spawn does, skips the test where wgpu-native finds no
// adapter, and fails it on another error.
func (h *harness) mustSpawn(gfxConfig *gfx.Config, config *wgpunative.Config) {
	h.t.Helper()
	err := h.spawn(gfxConfig, config)
	if errors.Is(err, wgpunative.ErrNoAdapter) {
		h.t.Skip(err)
	}
	if err != nil {
		h.t.Fatal(err)
	}
}

// mustSpawnWithWindows spawns as mustSpawn does, with sdl3 opening the
// windows, and skips the test on Linux with no display.
func (h *harness) mustSpawnWithWindows(gfxConfig *gfx.Config, config *wgpunative.Config) {
	h.t.Helper()
	if runtime.GOOS == "linux" && os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "" {
		h.t.Skip("no display")
	}
	err := h.spawn(gfxConfig, config, sdl3.NewPlugin())
	if errors.Is(err, wgpunative.ErrNoAdapter) {
		h.t.Skip(err)
	}
	if err != nil {
		h.t.Fatal(err)
	}
}

// pump runs edit, unless nil, over the WindowManager under its write lock,
// then ProcessEvents.
func (h *harness) pump(edit func(manager *platform.WindowManager)) {
	h.t.Helper()
	h.edit = edit
	publishAndWait(h, pumpEvent{})
}

// openShownWindows opens count shown windows, and answers them.
func (h *harness) openShownWindows(count int) []platform.Window {
	h.t.Helper()
	windows := make([]platform.Window, count)
	h.pump(func(manager *platform.WindowManager) {
		for index := range windows {
			windows[index] = manager.Open(testWindow)
		}
	})
	return windows
}

// draw publishes a beat of the render track, ticking the main thread until
// its frame has presented, with readFrame run over the Device after the
// frame's acquire, and frameEdit over the WindowManager after it, each
// unless nil.
func (h *harness) draw(readFrame func(event gfx.DrawEvent, device gfx.Device), frameEdit func(manager *platform.WindowManager)) {
	h.t.Helper()
	h.readFrame, h.frameEdit = readFrame, frameEdit
	publishAndWait(h, gfx.RenderEvent{})
}

// drawUntilFramed pumps and draws beats, as an application's beats do,
// until one has a framebuffer for every one of windows, and runs readFrame
// over that beat alone, unless nil. It answers false when none has in 3s.
// A window shown gets its first framebuffer from a later beat, since its
// surface is created by a job the pump does not wait for.
func (h *harness) drawUntilFramed(windows []platform.Window, readFrame func(event gfx.DrawEvent, device gfx.Device)) bool {
	h.t.Helper()
	framed := false
	draw := func(event gfx.DrawEvent, device gfx.Device) {
		framed = !slices.ContainsFunc(windows, func(window platform.Window) bool {
			return device.Framebuffer(event.Frame, window) == gfx.TextureView{}
		})
		if framed && readFrame != nil {
			readFrame(event, device)
		}
	}
	for deadline := time.Now().Add(3 * time.Second); !framed && time.Now().Before(deadline); {
		h.pump(nil)
		h.draw(draw, nil)
	}
	return framed
}

// mustDrawUntilFramed draws as drawUntilFramed does, and when no beat has a
// framebuffer for every one of windows in 3s fails the test, or on macOS
// skips it: a bare test binary's windows may open behind the terminal,
// wholly covered, and macOS answers every acquire of a covered window
// Occluded.
func (h *harness) mustDrawUntilFramed(windows []platform.Window, readFrame func(event gfx.DrawEvent, device gfx.Device)) {
	h.t.Helper()
	if h.drawUntilFramed(windows, readFrame) {
		return
	}
	if runtime.GOOS == "darwin" {
		h.t.Skipf("%v had no framebuffer in 3s: macOS answers a covered window Occluded, as a bare binary's behind the terminal", windows)
	}
	h.t.Fatalf("%v had no framebuffer in 3s", windows)
}

// readDevice runs read over the Device under its read lock.
func (h *harness) readDevice(read func(device gfx.Device)) {
	h.t.Helper()
	h.read = read
	publishAndWait(h, readEvent{})
}

// writeDevice runs write over the Device under its write lock.
func (h *harness) writeDevice(write func(device gfx.ExclusiveDevice)) {
	h.t.Helper()
	h.write = write
	publishAndWait(h, writeEvent{})
}

// publishAndWait publishes event, and ticks the main thread until the jobs
// it scheduled have run, failing the test when that takes over 5s.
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

func (*harness) Name() kernel.PluginName { return "harness" }

func (*harness) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{gfx.PluginName, platform.PluginName}
}

func (h *harness) Init(c *kernel.Configurator, _ any) error {
	read := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, device kernel.Read[gfx.Device]) kernel.NoResult {
		h.read(device.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readEvent) (readEvent, kernel.JobHandle) {
		return event, ex.Schedule(read, kernel.NoArg{}, in).Handle()
	})
	write := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, device kernel.Write[gfx.Device]) kernel.NoResult {
		h.write(gfx.ElevateDeviceAccess(device))
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event writeEvent) (writeEvent, kernel.JobHandle) {
		return event, ex.Schedule(write, kernel.NoArg{}, in).Handle()
	})
	platformTasks, _ := c.Resource[platform.Tasks]()
	edit := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
		if h.edit != nil {
			h.edit(manager.Get())
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event pumpEvent) (pumpEvent, kernel.JobHandle) {
		edited := ex.Schedule(edit, kernel.NoArg{}, in)
		return event, ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, edited.Handle()).Handle()
	})
	readFrame := c.RegisterTask1(func(k *kernel.Kernel, event gfx.DrawEvent, device kernel.Read[gfx.Device]) kernel.NoResult {
		if h.readFrame != nil {
			h.readFrame(event, device.Get())
		}
		return kernel.NoResult{}
	})
	frameEdit := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
		if h.frameEdit != nil {
			h.frameEdit(manager.Get())
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.DrawEvent) (gfx.DrawEvent, kernel.JobHandle) {
		h.mutex.Lock()
		h.drawn++
		h.mutex.Unlock()
		read := ex.Schedule(readFrame, event, event.Ready).Handle()
		if h.frameEdit == nil {
			return event, ex.Join(in, read)
		}
		edited := ex.Schedule(frameEdit, kernel.NoArg{}, read).Handle()
		return event, ex.Join(in, ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, edited).Handle())
	})
	return nil
}

func (*harness) Start(*kernel.Kernel) error { return nil }

func (*harness) Stop(*kernel.Kernel) error { return nil }

func (*harness) Destroy() error { return nil }

func (h *harness) LogErr(_ kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.logged = append(h.logged, err)
}

func (*harness) LogWarn(kernel.KernelID, string, ...any) {}

func (*harness) LogDebug(kernel.KernelID, string, ...any) {}

// hardwareBackends are the backends wgpu-native offers on this system.
var hardwareBackends = map[string][]gfx.Backend{
	"darwin":  {gfx.BackendMetal},
	"linux":   {gfx.BackendVulkan},
	"windows": {gfx.BackendVulkan, gfx.BackendDX12},
}[runtime.GOOS]

// TestAKernelWithGfxAndWgpunativeStartsOnAHardwareAdapter skips where there
// is none, as where the only adapter is a CPU one, lavapipe under WSL.
func TestAKernelWithGfxAndWgpunativeStartsOnAHardwareAdapter(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, &wgpunative.Config{HardwareAdapterOnly: true})

	h.readDevice(func(device gfx.Device) {
		info := device.AdapterInfo()
		if info.Name == "" || info.DeviceType == gfx.DeviceTypeCPU || !slices.Contains(hardwareBackends, info.Backend) {
			t.Errorf("AdapterInfo answered %+v, want a named hardware adapter on one of %v", info, hardwareBackends)
		}
		if features := device.Features(); features != 0 {
			t.Errorf("Features answered %#x, want none", features)
		}
		if limits := device.Limits(); limits != gfx.DefaultLimits() {
			t.Errorf("Limits answered %+v, want the defaults", limits)
		}
	})
}

func TestConfigBackendPicksTheBackend(t *testing.T) {
	for _, backend := range hardwareBackends {
		t.Run(fmt.Sprint(backend), func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil, &wgpunative.Config{Backend: backend})

			h.readDevice(func(device gfx.Device) {
				if info := device.AdapterInfo(); info.Backend != backend {
					t.Errorf("AdapterInfo answered %+v, want %v", info, backend)
				}
			})
		})
	}
}

func TestGLAndSoftwareAreNeverChosen(t *testing.T) {
	for _, backend := range []gfx.Backend{gfx.BackendGL, gfx.BackendBrowserWebGPU, gfx.BackendSoftware} {
		h := newHarness(t)
		if err := h.spawn(nil, &wgpunative.Config{Backend: backend}); err == nil {
			t.Errorf("Spawn answered no error for backend %v", backend)
		}
	}
}

// TestForceFallbackAdapterStartsOnTheSoftwareAdapter runs where wgpu-native
// has a software adapter, WARP on DX12 and lavapipe on Vulkan, and skips
// where it has none, as on Metal.
func TestForceFallbackAdapterStartsOnTheSoftwareAdapter(t *testing.T) {
	h := newHarness(t)
	err := h.spawn(&gfx.Config{ForceFallbackAdapter: true}, nil)
	if errors.Is(err, wgpunative.ErrNoAdapter) {
		t.Skipf("wgpu-native has no software adapter here: %v", err)
	}
	if err != nil {
		t.Fatal(err)
	}

	h.readDevice(func(device gfx.Device) {
		if info := device.AdapterInfo(); info.DeviceType != gfx.DeviceTypeCPU {
			t.Errorf("AdapterInfo answered %+v, want the software adapter", info)
		}
	})
}

// TestAMachineWithNoHardwareAdapterStartsOnTheSoftwareAdapter asks again for
// the software adapter, and skips where wgpu-native has none, as on Metal,
// once the spawn's error says it asked.
func TestAMachineWithNoHardwareAdapterStartsOnTheSoftwareAdapter(t *testing.T) {
	h := newHarness(t)
	fallbackRequests := wgpunative.HideHardwareAdapters(t)
	err := h.spawn(nil, nil)
	if fallbackRequests() != 1 {
		t.Errorf("the software adapter was asked for %d times, want once", fallbackRequests())
	}
	if errors.Is(err, wgpunative.ErrNoAdapter) {
		if !strings.Contains(err.Error(), "nor the software adapter") {
			t.Errorf("Spawn answered %v, want an error saying neither adapter was found", err)
		}
		t.Skipf("wgpu-native has no software adapter here: %v", err)
	}
	if err != nil {
		t.Fatal(err)
	}

	h.readDevice(func(device gfx.Device) {
		if info := device.AdapterInfo(); info.DeviceType != gfx.DeviceTypeCPU {
			t.Errorf("AdapterInfo answered %+v, want the software adapter", info)
		}
	})
}

func TestConfigHardwareAdapterOnlyFailsSpawnOnAMachineWithNoHardwareAdapter(t *testing.T) {
	h := newHarness(t)
	fallbackRequests := wgpunative.HideHardwareAdapters(t)

	if err := h.spawn(nil, &wgpunative.Config{HardwareAdapterOnly: true}); !errors.Is(err, wgpunative.ErrNoAdapter) {
		t.Errorf("Spawn answered %v, want %v", err, wgpunative.ErrNoAdapter)
	}
	if fallbackRequests() != 0 {
		t.Errorf("the software adapter was asked for %d times, want never", fallbackRequests())
	}
}

func TestConfigHardwareAdapterOnlyFailsSpawnWhereTheOnlyAdapterIsACPUOne(t *testing.T) {
	h := newHarness(t)
	fallbackRequests := wgpunative.AnswerCPUAdapters(t)

	if err := h.spawn(nil, &wgpunative.Config{HardwareAdapterOnly: true}); !errors.Is(err, wgpunative.ErrNoAdapter) {
		t.Errorf("Spawn answered %v, want %v", err, wgpunative.ErrNoAdapter)
	}
	if fallbackRequests() != 0 {
		t.Errorf("the software adapter was asked for %d times, want never", fallbackRequests())
	}
}

// TestACPUAdapterAnsweredFirstIsTheSoftwareAdapter skips where wgpu-native
// finds no adapter.
func TestACPUAdapterAnsweredFirstIsTheSoftwareAdapter(t *testing.T) {
	h := newHarness(t)
	fallbackRequests := wgpunative.AnswerCPUAdapters(t)
	h.mustSpawn(nil, nil)

	if fallbackRequests() != 0 {
		t.Errorf("the software adapter was asked for %d times, want never", fallbackRequests())
	}
	h.readDevice(func(device gfx.Device) {
		if info := device.AdapterInfo(); info.DeviceType != gfx.DeviceTypeCPU {
			t.Errorf("AdapterInfo answered %+v, want the CPU adapter", info)
		}
	})
}

func TestALimitBeyondTheAdaptersFailsSpawnNamingIt(t *testing.T) {
	h := newHarness(t)
	limits := gfx.DefaultLimits()
	limits.MaxTextureDimension2D = 1 << 30

	err := h.spawn(&gfx.Config{RequiredLimits: limits}, nil)
	if errors.Is(err, wgpunative.ErrNoAdapter) {
		t.Skip(err)
	}
	if err == nil || !strings.Contains(err.Error(), "MaxTextureDimension2D") {
		t.Errorf("Spawn answered %v, want an error naming MaxTextureDimension2D", err)
	}
}

func TestShadersArePreprocessedByLibsShader(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	files := fstest.MapFS{
		"main.wgsl":   {Data: []byte("#include common.wgsl\nfn main() {}\n")},
		"common.wgsl": {Data: []byte("const one = 1;\n")},
	}

	h.readDevice(func(device gfx.Device) {
		source, err := device.PreprocessShader(files, "main.wgsl", nil)
		if err != nil || !strings.Contains(source, "const one = 1;") || !strings.Contains(source, "fn main() {}") {
			t.Errorf("PreprocessShader answered %q, %v, want common.wgsl spliced into main.wgsl", source, err)
		}
	})
}

func TestAnEmptyFrameIsDrawnAndAnEmptySubmitAndWaitIdleSucceed(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	publishAndWait(h, gfx.RenderEvent{})
	h.mutex.Lock()
	drawn := h.drawn
	h.mutex.Unlock()
	if drawn != 1 {
		t.Errorf("gfx published %d DrawEvents for a RenderEvent, want 1", drawn)
	}
	h.writeDevice(func(device gfx.ExclusiveDevice) {
		if err := device.Submit(); err != nil {
			t.Errorf("Submit answered %v", err)
		}
		if err := device.WaitIdle(); err != nil {
			t.Errorf("WaitIdle answered %v", err)
		}
	})
}

func TestTheKernelQuitsCleanlyAndSpawnsAgain(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	if !h.quit() {
		t.Fatal("the kernel did not quit in 5s")
	}
	again := newHarness(t)
	again.mustSpawn(nil, nil)
}

func TestAKernelWithWgpunativeLoadsTheLibraryTheBuildEmbeds(t *testing.T) {
	h := newHarness(t)
	if err := h.spawn(nil, nil); err != nil && !errors.Is(err, wgpunative.ErrNoAdapter) {
		t.Fatalf("Spawn answered %v, want nil, or no adapter once the library loaded", err)
	}
}

func TestALibraryDirHoldingNoWgpuNativeFailsTheSpawnNamingTheFile(t *testing.T) {
	path := filepath.Join(t.TempDir(), redist.File)
	if err := os.WriteFile(path, []byte("no library"), 0o644); err != nil {
		t.Fatal(err)
	}
	h := newHarness(t)
	err := h.spawn(nil, &wgpunative.Config{LibraryDir: filepath.Dir(path)})
	if err == nil || !strings.Contains(err.Error(), path) {
		t.Errorf("Spawn answered %v, want an error naming %s", err, path)
	}
}

// testWindow is the window the surface tests open: shown, since a hidden
// window acquires no framebuffer.
var testWindow = platform.WindowEntry{Title: fmt.Sprintf("wgpunative test %d", os.Getpid()), Size: platform.Size{Width: 320, Height: 240}}

// clearFramebuffer clears window's framebuffer in event's frame to color
// with a render pass of the frame's encoder.
func clearFramebuffer(t *testing.T, event gfx.DrawEvent, device gfx.Device, window platform.Window, color gfx.Color) {
	encoder, err := device.Encoder(event.Frame, 0, "")
	if err != nil {
		t.Errorf("Encoder answered %v", err)
		return
	}
	encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
		View: device.Framebuffer(event.Frame, window), LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore, ClearValue: color,
	}}}).End()
}

// TestAShownWindowIsClearedToThePassColourAndPresented reads each present
// back before it presents, as gfx's capture is to read it.
func TestAShownWindowIsClearedToThePassColourAndPresented(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	presents := wgpunative.ReadBackPresents(t)
	windows := h.openShownWindows(1)
	h.mustDrawUntilFramed(windows, nil)
	var framebuffer platform.Size
	h.pump(func(manager *platform.WindowManager) { framebuffer = manager.FramebufferSize(windows[0]) })

	for _, want := range []color.NRGBA{{R: 0xFF, A: 0xFF}, {B: 0xFF, A: 0xFF}} {
		presents()
		h.mustDrawUntilFramed(windows, func(event gfx.DrawEvent, device gfx.Device) {
			clearFramebuffer(t, event, device, windows[0], gfx.Color{R: float64(want.R) / 0xFF, B: float64(want.B) / 0xFF, A: 1})
		})
		pictures := presents()
		if len(pictures) == 0 {
			t.Fatal("the frame cleared presented nothing")
		}
		picture := pictures[len(pictures)-1]
		if size := picture.Bounds().Size(); size != image.Pt(framebuffer.Width, framebuffer.Height) {
			t.Errorf("the framebuffer presented is %v, want the window's, %v", size, framebuffer)
		}
		for y := range picture.Bounds().Dy() {
			for x := range picture.Bounds().Dx() {
				if got := picture.NRGBAAt(x, y); got != want {
					t.Fatalf("the presented pixel at %d,%d is %v, want %v", x, y, got, want)
				}
			}
		}
	}
}

// TestClosingAWindowBetweenItsAcquireAndPresentStallsNeitherTheOtherNorTheQuit
// closes one of two windows after both acquired: gfx presents only the one
// still open, and releases the closed one's surface with its framebuffer
// unpresented, which hangs Wayland and stalls DX12 if presented.
func TestClosingAWindowBetweenItsAcquireAndPresentStallsNeitherTheOtherNorTheQuit(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	windows := h.openShownWindows(2)
	closed, kept := windows[0], windows[1]
	h.mustDrawUntilFramed(windows, nil)

	acquiredBoth := false
	for deadline := time.Now().Add(3 * time.Second); !acquiredBoth && time.Now().Before(deadline); {
		h.draw(func(event gfx.DrawEvent, device gfx.Device) {
			acquiredBoth = device.Framebuffer(event.Frame, closed) != gfx.TextureView{} && device.Framebuffer(event.Frame, kept) != gfx.TextureView{}
		}, func(manager *platform.WindowManager) {
			if acquiredBoth {
				manager.Close(closed)
			}
		})
	}
	if !acquiredBoth {
		t.Fatal("no beat in 3s acquired both windows")
	}
	h.pump(func(manager *platform.WindowManager) {
		if manager.IsOpen(closed) {
			t.Errorf("%v is open after its close", closed)
		}
	})
	for range 10 {
		started := time.Now()
		h.mustDrawUntilFramed([]platform.Window{kept}, func(event gfx.DrawEvent, device gfx.Device) {
			clearFramebuffer(t, event, device, kept, gfx.Color{G: 1, A: 1})
		})
		if took := time.Since(started); took > 500*time.Millisecond {
			t.Errorf("a frame of %v took %v after %v closed mid-frame, want under 500ms", kept, took, closed)
		}
	}
}

// TestACoveredMacOSWindowIsSkippedWithoutLogging covers a window with a
// larger one opened over it, both centred: macOS answers its acquires
// Occluded, which skips it, as a Timeout, while the other draws, and the
// harness fails the test on anything logged.
func TestACoveredMacOSWindowIsSkippedWithoutLogging(t *testing.T) {
	if runtime.GOOS != "darwin" {
		t.Skip("only macOS answers a covered window Occluded")
	}
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	covered := h.openShownWindows(1)[0]
	h.mustDrawUntilFramed([]platform.Window{covered}, nil)
	var cover platform.Window
	h.pump(func(manager *platform.WindowManager) {
		entry := testWindow
		entry.Size = platform.Size{Width: 3 * testWindow.Size.Width, Height: 3 * testWindow.Size.Height}
		cover = manager.Open(entry)
	})

	skipped := 0
	for deadline := time.Now().Add(3 * time.Second); skipped < 10 && time.Now().Before(deadline); {
		h.pump(nil)
		h.draw(func(event gfx.DrawEvent, device gfx.Device) {
			if device.Framebuffer(event.Frame, covered) == (gfx.TextureView{}) && device.Framebuffer(event.Frame, cover) != (gfx.TextureView{}) {
				skipped++
				clearFramebuffer(t, event, device, cover, gfx.Color{B: 1, A: 1})
			} else {
				skipped = 0
			}
		}, nil)
	}
	if skipped < 10 {
		t.Skipf("macOS did not answer %v covered by %v Occluded for 10 beats in 3s", covered, cover)
	}
}
