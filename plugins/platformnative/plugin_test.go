//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative_test

import (
	"os"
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
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
)

// TestMain keeps the main thread for platformtest's suite and this
// package's own tests: the system is started, called and stopped there. It
// skips the suite's tests of what this system has yet to build.
func TestMain(m *testing.M) {
	skipUnbuiltSuiteTests()
	platformtest.RunMain(m)
}

// logRecorder records the errors a kernel logs.
type logRecorder struct {
	mutex  sync.Mutex
	logged []error
}

func (r *logRecorder) LogErr(_ kernel.KernelID, err error) {
	r.mutex.Lock()
	defer r.mutex.Unlock()
	r.logged = append(r.logged, err)
}

func (*logRecorder) LogWarn(kernel.KernelID, string, ...any) {}

func (*logRecorder) LogDebug(kernel.KernelID, string, ...any) {}

// spawn spawns a kernel of platform, input and plugin, configured with
// config, from the main thread, and answers it with Spawn's error. Unless
// the spawn failed, it quits the kernel as the test ends, ticking the main
// thread, where the plugin starts and stops its system, and fails the test
// on every error logged.
func spawn(t *testing.T, plugin *platformnative.Plugin, config *platformnative.Config) (*kernel.Kernel, error) {
	t.Helper()
	recorder := &logRecorder{}
	supervisor := kernel.NewSupervisor(recorder)
	var spawned *kernel.Kernel
	var err error
	platformtest.RunOnMainThread(func() {
		var id kernel.KernelID
		id, err = supervisor.Spawn(map[kernel.PluginName]any{platformnative.PluginName: config}, 2, platform.NewPlugin(), input.NewPlugin(), plugin)
		spawned = supervisor.GetKernel(id)
	})
	if err != nil {
		return nil, err
	}
	t.Cleanup(func() {
		quitted := false
		platformtest.RunOnMainThread(func() {
			supervisor.Quit()
			for deadline := time.Now().Add(5 * time.Second); !quitted && time.Now().Before(deadline); {
				supervisor.TickMainThread()
				select {
				case <-supervisor.Done():
					quitted = true
				case <-time.After(time.Millisecond):
				}
			}
		})
		if !quitted {
			t.Error("the kernel did not quit in 5s")
		}
		recorder.mutex.Lock()
		defer recorder.mutex.Unlock()
		for _, err := range recorder.logged {
			t.Errorf("logged %v", err)
		}
	})
	return spawned, nil
}

// skipWithoutDisplay skips the test on Linux with no display, where the
// plugin finds no window system to run over.
func skipWithoutDisplay(t *testing.T) {
	t.Helper()
	if runtime.GOOS == "linux" && os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "" {
		t.Skip("no display")
	}
}

// TestAKernelSpawnsWithThePluginBindingTheWindowURLAndKeyboardMouseSockets
// checks the URL socket's binding as the suite's own test does, which runs
// only once this system's windows are built.
func TestAKernelSpawnsWithThePluginBindingTheWindowURLAndKeyboardMouseSockets(t *testing.T) {
	skipWithoutDisplay(t)
	spawned, err := spawn(t, platformnative.NewPlugin(), nil)
	if err != nil {
		t.Fatal(err)
	}

	sockets := spawned.Describe().Sockets
	for _, socket := range []reflect.Type{
		reflect.TypeFor[platform.WindowsSocket](),
		reflect.TypeFor[platform.URLSocket](),
		reflect.TypeFor[input.KeyboardMouseSocket](),
	} {
		index := slices.IndexFunc(sockets, func(described kernel.SocketDescription) bool { return described.Type == socket })
		if index < 0 {
			t.Errorf("no plugin declares %v", socket)
			continue
		}
		if binders := sockets[index].Binders; !slices.Equal(binders, []kernel.PluginName{platformnative.PluginName}) {
			t.Errorf("%v is bound by %v, want platformnative", socket, binders)
		}
	}
}

func TestAWindowSystemForcedButMissingFailsTheSpawnNamingIt(t *testing.T) {
	if runtime.GOOS != "linux" {
		t.Skip("LinuxWindowSystem forces a window system on Linux alone")
	}
	for _, test := range []struct {
		forced   platformnative.LinuxWindowSystem
		variable string
		name     string
	}{
		{platformnative.LinuxWindowSystemX11, "DISPLAY", "X11"},
		{platformnative.LinuxWindowSystemWayland, "WAYLAND_DISPLAY", "Wayland"},
	} {
		t.Run(test.name, func(t *testing.T) {
			t.Setenv(test.variable, "")
			_, err := spawn(t, platformnative.NewPlugin(), &platformnative.Config{LinuxWindowSystem: test.forced})
			if err == nil || !strings.Contains(err.Error(), test.name) {
				t.Errorf("Spawn answered %v, want an error naming %s", err, test.name)
			}
		})
	}
}

func TestLinuxWindowSystemIsIgnoredOnWindowsAndMacOS(t *testing.T) {
	want := map[string]platform.WindowSystem{"windows": platform.WindowSystemWindows, "darwin": platform.WindowSystemMacOS}[runtime.GOOS]
	if want == 0 {
		t.Skip("LinuxWindowSystem forces a window system on Linux")
	}
	for _, forced := range []platformnative.LinuxWindowSystem{platformnative.LinuxWindowSystemX11, platformnative.LinuxWindowSystemWayland} {
		plugin := platformnative.NewPlugin()
		if _, err := spawn(t, plugin, &platformnative.Config{LinuxWindowSystem: forced}); err != nil {
			t.Fatalf("Spawn forcing %d answered %v", forced, err)
		}
		if got := platformnative.WindowSystem(plugin); got != want {
			t.Errorf("forcing %d, the plugin runs over %v, want %v", forced, got, want)
		}
	}
}
