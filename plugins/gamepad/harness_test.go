package gamepad

import (
	"runtime"
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// fakeDeviceLayer is a device layer whose devices are the test's, each at its
// slot, nil for a slot with none.
type fakeDeviceLayer struct {
	devices []*fakeDevice
	// err is what the polls fail with, nil for none, and pollCount how many
	// there were.
	err       error
	pollCount int
}

func (*fakeDeviceLayer) init() error { return nil }

func (l *fakeDeviceLayer) poll() error {
	l.pollCount++
	return l.err
}

func (l *fakeDeviceLayer) appendDevices(devices []device) []device {
	for _, fake := range l.devices {
		if fake == nil {
			devices = append(devices, nil)
			continue
		}
		devices = append(devices, fake)
	}
	return devices
}

func (*fakeDeviceLayer) destroy() {}

// fakeDevice is a device the test plays.
type fakeDevice struct {
	deviceName string
	deviceType input.GamepadType
	now        reading
}

func (d *fakeDevice) name() string { return d.deviceName }

func (d *fakeDevice) gamepadType() input.GamepadType { return d.deviceType }

func (d *fakeDevice) read() reading { return d.now }

// hold holds key down, or releases it.
func (d *fakeDevice) hold(key input.Key, held bool) {
	d.now.buttons[key-input.KeyGamepadSouth] = held
}

// runEvent asks the harness to run ProcessInput.
type runEvent struct{}

// harness is a kernel of platform, input, the plugin and the harness itself,
// with no window, which runs ProcessInput on demand and records the events it
// publishes and the errors logged.
type harness struct {
	t          *testing.T
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	state      *input.State
	mutex      sync.Mutex
	published  []any
	logged     []error
}

// spawn spawns a kernel with plugin, which is destroyed when the test ends, or
// by quit before that.
func spawn(t *testing.T, plugin *Plugin) *harness {
	t.Helper()
	h := &harness{t: t}
	h.supervisor = kernel.NewSupervisor(h)
	id, err := h.supervisor.Spawn(nil, 2, platform.NewPlugin(), input.NewPlugin(), plugin, h)
	if err != nil {
		t.Fatal(err)
	}
	h.kernel = h.supervisor.GetKernel(id)
	t.Cleanup(h.quit)
	return h
}

// spawnOverFake spawns a kernel with the plugin over a device layer of the
// test's.
func spawnOverFake(t *testing.T) (*harness, *fakeDeviceLayer) {
	t.Helper()
	layer := &fakeDeviceLayer{}
	return spawn(t, &Plugin{deviceLayer: layer}), layer
}

func (*harness) Name() kernel.PluginName { return "test" }

func (*harness) Dependencies() []kernel.PluginName { return []kernel.PluginName{input.PluginName} }

func (h *harness) Init(c *kernel.Configurator, _ any) error {
	tasks, _ := c.Resource[input.Tasks]()
	h.state, _ = c.Resource[*input.State]()
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event runEvent) (runEvent, kernel.JobHandle) {
		return event, ex.Schedule(tasks.ProcessInput, kernel.NoArg{}, in).Handle()
	})
	subscribeRecord[input.KeyEvent](c, h)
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
	h.logged = append(h.logged, err)
}

func (*harness) LogWarn(source kernel.KernelID, message string, args ...any) {}

func (*harness) LogDebug(source kernel.KernelID, message string, args ...any) {}

// subscribeRecord records every E into h.published.
func subscribeRecord[E any](c *kernel.Configurator, h *harness) {
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event E) (E, kernel.JobHandle) {
		h.mutex.Lock()
		defer h.mutex.Unlock()
		h.published = append(h.published, event)
		return event, in
	})
}

// run runs ProcessInput once, ticking the main thread until it has.
func (h *harness) run() {
	h.t.Helper()
	finished := kernel.NewSignal()
	_, out := h.kernel.Publish(runEvent{})
	h.kernel.Notify(finished, out)
	h.tickUntil(finished.C())
}

// quit terminates the supervisor and answers once its kernel is gone.
func (h *harness) quit() {
	h.t.Helper()
	h.supervisor.Terminate()
	h.tickUntil(h.supervisor.Done())
}

// tickUntil ticks the main thread until done answers.
func (h *harness) tickUntil(done <-chan struct{}) {
	h.t.Helper()
	deadline := time.Now().Add(5 * time.Second)
	for {
		h.supervisor.TickMainThread()
		select {
		case <-done:
			return
		default:
		}
		if time.Now().After(deadline) {
			h.t.Fatal("the kernel did not finish in 5s")
		}
		runtime.Gosched()
	}
}

// gamepads answers the gamepads connected, in the order they connected.
func (h *harness) gamepads() []input.Gamepad { return slices.Collect(h.state.Gamepads()) }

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
	logged := h.logged
	h.logged = nil
	return logged
}

// expectPublished checks the events published since the last check against want,
// and that no error was logged.
func (h *harness) expectPublished(want ...any) {
	h.t.Helper()
	if got := h.takePublished(); !slices.Equal(got, want) {
		h.t.Fatalf("published\n%v\nwant\n%v", got, want)
	}
	if logged := h.takeLogged(); len(logged) != 0 {
		h.t.Fatalf("logged %v", logged)
	}
}
