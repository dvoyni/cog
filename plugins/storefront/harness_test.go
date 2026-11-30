package storefront_test

import (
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

// harness is a kernel of storefront and a test plugin, listed after it, which
// binds the fake backend, as a game's plugin does, runs reads and writes on
// demand, and keeps the errors the kernel logged.
type harness struct {
	t          *testing.T
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	backend    *fakeBackend
	read       func(resource storefront.Storefront)
	write      func(writable storefront.WriteStorefront)
	// readingAtStart has the harness's Start publish a readEvent, whose
	// jobs startRead is.
	readingAtStart bool
	startRead      kernel.JobHandle
	// mutex guards errorList, what the kernel logged as errors.
	mutex     sync.Mutex
	errorList []error
}

func (*harness) Name() kernel.PluginName { return "test" }

func (*harness) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{storefront.PluginName}
}

func (h *harness) Init(c *kernel.Configurator, _ any) error {
	if h.backend != nil {
		c.BindSocket[storefront.BackendSocket](h.backend)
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
	return nil
}

func (h *harness) Start(k *kernel.Kernel) error {
	if h.readingAtStart {
		_, h.startRead = k.Publish(readEvent{})
	}
	return nil
}

func (*harness) Stop(*kernel.Kernel) error { return nil }

func (*harness) Destroy() error { return nil }

func (h *harness) LogErr(_ kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.errorList = append(h.errorList, err)
}

func (*harness) LogWarn(kernel.KernelID, string, ...any) {}

func (*harness) LogDebug(kernel.KernelID, string, ...any) {}

// spawn spawns storefront, configured with config, and h over backend. The
// supervisor quits when the test ends.
func spawn(t *testing.T, h *harness, backend *fakeBackend, config *storefront.Config) {
	t.Helper()
	h.t = t
	h.backend = backend
	h.supervisor = kernel.NewSupervisor(h)
	t.Cleanup(h.supervisor.Quit)
	id, err := h.supervisor.Spawn(map[kernel.PluginName]any{storefront.PluginName: config}, 2, storefront.NewPlugin(), h)
	if err != nil {
		t.Fatal(err)
	}
	h.kernel = h.supervisor.GetKernel(id)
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

// wait waits until out has finished.
func (h *harness) wait(out kernel.JobHandle) {
	h.t.Helper()
	signal := kernel.NewSignal()
	h.kernel.Notify(signal, out)
	select {
	case <-signal.C():
	case <-time.After(5 * time.Second):
		h.t.Fatal("a job did not finish in 5s")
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
