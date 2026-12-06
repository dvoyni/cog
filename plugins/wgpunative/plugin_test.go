//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative_test

import (
	"errors"
	"fmt"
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
	"github.com/dvoyni/cog/plugins/wgpunative"
	redist "github.com/dvoyni/cog/redist/wgpunative"
)

// readEvent runs the harness's read under the Device's read lock.
type readEvent struct{}

// writeEvent runs the harness's write under the Device's write lock.
type writeEvent struct{}

// harness spawns a kernel of metronome, platform, gfx, wgpunative and itself,
// runs a function over the Device under its read or write lock, draws frames,
// counting each DrawEvent, and quits the kernel, ticking the main thread,
// failing the test on every error logged.
type harness struct {
	t          *testing.T
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	read       func(device gfx.Device)
	write      func(device gfx.ExclusiveDevice)
	quitted    bool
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

// spawn spawns the kernel with gfx's and wgpunative's configs, and answers
// Spawn's error.
func (h *harness) spawn(gfxConfig *gfx.Config, config *wgpunative.Config) error {
	configs := map[kernel.PluginName]any{gfx.PluginName: gfxConfig, wgpunative.PluginName: config}
	id, err := h.supervisor.Spawn(configs, 2, metronome.NewPlugin(), platform.NewPlugin(), gfx.NewPlugin(), wgpunative.NewPlugin(), h)
	h.kernel = h.supervisor.GetKernel(id)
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
	_, out := h.kernel.Publish(event)
	signal := kernel.NewSignal()
	h.kernel.Notify(signal, out)
	if !h.tickUntil(signal.C()) {
		h.t.Fatalf("the jobs of %T did not finish in 5s", event)
	}
}

// quit quits the supervisor, ticking the main thread until it is done, and
// answers whether that took 5s or less.
func (h *harness) quit() bool {
	h.quitted = true
	h.supervisor.Quit()
	return h.tickUntil(h.supervisor.Done())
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

func (*harness) Dependencies() []kernel.PluginName { return []kernel.PluginName{gfx.PluginName} }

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
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.DrawEvent) (gfx.DrawEvent, kernel.JobHandle) {
		h.mutex.Lock()
		h.drawn++
		h.mutex.Unlock()
		return event, in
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
