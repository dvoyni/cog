package storefront_test

import (
	"fmt"
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/storefront"
)

// readEvent asks the harness to run its read under the Storefront's read
// lock.
type readEvent struct{}

// writeEvent asks the harness to run its write under the Storefront's write
// lock, elevated.
type writeEvent struct{}

// pumpEvent asks the harness to schedule storefront's Tasks.Pump with delta,
// as a game does on its update beat with the beat's Delta plus its Lost.
type pumpEvent struct{ delta time.Duration }

// roundEvent asks the harness to schedule readCount reads, writeCount writes
// and pumpCount pumps with delta at once, none ordered against another, so
// that only the Storefront's locks order them.
type roundEvent struct {
	readCount  int
	writeCount int
	pumpCount  int
	delta      time.Duration
}

// harness is a kernel of storefront and a test plugin, listed after it, which
// binds the fake backend, as a game's plugin does, runs reads, writes and
// pumps on demand, and keeps the errors and warnings the kernel logged. Its
// waits reuse one signal and one timer, so that running a job and waiting for
// it allocates nothing of the harness's own.
type harness struct {
	t          *testing.T
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	backend    *fakeBackend
	signal     *kernel.Signal
	timer      *time.Timer
	read       func(resource storefront.Storefront)
	write      func(writable storefront.WriteStorefront)
	// readingAtStart has the harness's Start publish a readEvent, whose
	// jobs startRead is.
	readingAtStart bool
	startRead      kernel.JobHandle
	// writingAtStop has the harness's Stop publish a writeEvent, as a game's
	// Stop may unlock something.
	writingAtStop bool
	// initError is what the harness's Init answers, once it has bound the
	// backend.
	initError error
	// mutex guards errorList and warningList, what the kernel logged as
	// errors and as warnings.
	mutex       sync.Mutex
	errorList   []error
	warningList []string
}

func (*harness) Name() kernel.PluginName { return "test" }

func (*harness) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{storefront.PluginName}
}

func (h *harness) Init(c *kernel.Configurator, _ any) error {
	if h.backend != nil {
		c.BindSocket(kernel.Fill[storefront.BackendSocket](h.backend))
	}
	read := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, handle kernel.Read[storefront.Storefront]) kernel.NoResult {
		h.read(handle.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readEvent) (readEvent, kernel.JobHandle) {
		return event, ex.Schedule(read, kernel.NoArg{}, in).Handle()
	})
	write := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, handle kernel.Write[storefront.Storefront]) kernel.NoResult {
		h.write(storefront.ElevateStorefront(handle))
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event writeEvent) (writeEvent, kernel.JobHandle) {
		return event, ex.Schedule(write, kernel.NoArg{}, in).Handle()
	})
	tasks, _ := c.Resource[storefront.Tasks]()
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event pumpEvent) (pumpEvent, kernel.JobHandle) {
		return event, ex.Schedule(tasks.Pump, event.delta, in).Handle()
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event roundEvent) (roundEvent, kernel.JobHandle) {
		var jobs []kernel.JobHandle
		for range event.readCount {
			jobs = append(jobs, ex.Schedule(read, kernel.NoArg{}, in).Handle())
		}
		for range event.writeCount {
			jobs = append(jobs, ex.Schedule(write, kernel.NoArg{}, in).Handle())
		}
		for range event.pumpCount {
			jobs = append(jobs, ex.Schedule(tasks.Pump, event.delta, in).Handle())
		}
		return event, ex.Join(jobs...)
	})
	return h.initError
}

func (h *harness) Start(k *kernel.Kernel) error {
	if h.readingAtStart {
		_, h.startRead = k.Publish(readEvent{})
	}
	return nil
}

func (h *harness) Stop(k *kernel.Kernel) error {
	if h.writingAtStop {
		k.Publish(writeEvent{})
	}
	return nil
}

func (*harness) Destroy() error { return nil }

func (h *harness) LogErr(_ kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.errorList = append(h.errorList, err)
}

func (h *harness) LogWarn(_ kernel.KernelID, message string, args ...any) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.warningList = append(h.warningList, fmt.Sprintf("%s %v", message, args))
}

func (*harness) LogDebug(kernel.KernelID, string, ...any) {}

// spawn spawns storefront, configured with config, and h over backend, after
// the plugins before. The supervisor quits when the test ends.
func spawn(t *testing.T, h *harness, backend *fakeBackend, config *storefront.Config, before ...kernel.Plugin) {
	t.Helper()
	if err := trySpawn(t, h, backend, config, before...); err != nil {
		t.Fatal(err)
	}
}

// trySpawn is spawn answering the spawn's failure instead of failing the
// test.
func trySpawn(t *testing.T, h *harness, backend *fakeBackend, config *storefront.Config, before ...kernel.Plugin) error {
	t.Helper()
	h.t = t
	h.backend = backend
	h.signal = kernel.NewSignal()
	h.timer = time.NewTimer(time.Hour)
	h.timer.Stop()
	h.supervisor = kernel.NewSupervisor(h)
	t.Cleanup(h.supervisor.Terminate)
	plugins := slices.Concat(before, []kernel.Plugin{storefront.NewPlugin(), h})
	id, err := h.supervisor.Spawn(map[kernel.PluginName]any{storefront.PluginName: config}, 2, plugins...)
	h.kernel = h.supervisor.GetKernel(id)
	return err
}

// wantCalls fails the test unless the backend's calls so far are want.
func wantCalls(t *testing.T, backend *fakeBackend, want ...string) {
	t.Helper()
	if got := backend.calls(); !slices.Equal(got, want) {
		t.Fatalf("the backend got %q, want %q", got, want)
	}
}

// runRead runs read under the read lock, and waits for it.
func (h *harness) runRead(read func(resource storefront.Storefront)) {
	h.t.Helper()
	h.read = read
	_, out := h.kernel.Publish(readEvent{})
	h.wait(out)
}

// runWrite runs write under the write lock, elevated, and waits for it.
func (h *harness) runWrite(write func(writable storefront.WriteStorefront)) {
	h.t.Helper()
	h.write = write
	_, out := h.kernel.Publish(writeEvent{})
	h.wait(out)
}

// pump runs storefront's Tasks.Pump with delta, and waits for it.
func (h *harness) pump(delta time.Duration) {
	h.t.Helper()
	_, out := h.kernel.Publish(pumpEvent{delta: delta})
	h.wait(out)
}

// runRound runs round's reads, writes and pumps at once, with read and write,
// and waits for them all.
func (h *harness) runRound(round roundEvent, read func(resource storefront.Storefront), write func(writable storefront.WriteStorefront)) {
	h.t.Helper()
	h.read = read
	h.write = write
	_, out := h.kernel.Publish(round)
	h.wait(out)
}

// destroy destroys the kernel, and waits until it is gone.
func (h *harness) destroy() {
	h.t.Helper()
	h.supervisor.Terminate()
	h.waitFor(h.supervisor.Done(), "the kernel was not destroyed")
}

// wait waits until out has finished.
func (h *harness) wait(out kernel.JobHandle) {
	h.t.Helper()
	h.kernel.Notify(h.signal, out)
	h.waitFor(h.signal.C(), "a job did not finish")
}

// waitFor waits until done delivers or is closed, and fails the test with
// failure after 5 s.
func (h *harness) waitFor(done <-chan struct{}, failure string) {
	h.t.Helper()
	h.timer.Reset(5 * time.Second)
	defer h.timer.Stop()
	select {
	case <-done:
	case <-h.timer.C:
		h.t.Fatal(failure + " in 5s")
	}
}

// loggedErrors answers the messages of what the kernel logged as errors so
// far.
func (h *harness) loggedErrors() []string {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	messages := make([]string, len(h.errorList))
	for i, err := range h.errorList {
		messages[i] = err.Error()
	}
	return messages
}

// loggedWarnings answers what the kernel logged as warnings so far, each its
// message followed by its args.
func (h *harness) loggedWarnings() []string {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return slices.Clone(h.warningList)
}
