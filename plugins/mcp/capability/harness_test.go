package capability_test

import (
	"context"
	"errors"
	"slices"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// providerName is the fake provider's plugin name.
const providerName kernel.PluginName = "provider"

// meetTimeout is how long a call of the "meet" capability waits for another
// to join it before it gives up.
const meetTimeout = 5 * time.Second

// errFake is the error the "fail" capability answers when not asked for
// Unavailable.
var errFake = errors.New("fake failure")

// inventory is the fake provider's resource, which its capabilities read and
// write.
type inventory struct {
	names []string
}

// itemsRequest asks the "items" capability for the names at Indices.
type itemsRequest struct {
	Indices []int
}

// itemsResponse is the "items" capability's answer: the names asked for.
type itemsResponse struct {
	Names []string
}

// renameRequest asks the "rename" capability to name the item at Index Name,
// in place.
type renameRequest struct {
	Index int
	Name  string
}

// renameResponse is the "rename" capability's answer: the item's name before.
type renameResponse struct {
	Previous string
}

// failRequest asks the "fail" capability for Unavailable, or else errFake.
type failRequest struct {
	Unavailable bool
}

// emptyMessage is the request and response of a capability that takes and
// answers nothing.
type emptyMessage struct{}

// beatEvent schedules the fake provider's beat, a task reading the inventory,
// as a provider's own work runs while no agent calls, and the task serving
// the calls of "later" armed before it.
type beatEvent struct{}

// laterEvent arms a call of the "later" capability: its task keeps the slot
// until the next beat.
type laterEvent struct {
	slot capability.Slot[itemsRequest, itemsResponse]
}

// laterSlots is the fake provider's private resource of the calls of "later"
// armed and not yet served.
type laterSlots struct {
	slots []capability.Slot[itemsRequest, itemsResponse]
}

// provider is a fake providing plugin: it installs the inventory and binds its
// capabilities with BindSocketIfDeclared, as every provider does:
//
//   - "items", read-only, answers the names at the indices asked for;
//   - "rename", writing, names one item, in place;
//   - "fail" answers Unavailable or errFake;
//   - "panic" panics;
//   - "meet", read-only, waits until another call of it has started;
//   - "count", writing, records whether two of its calls ran at once;
//   - "hold", writing, sends on holdStarted as its job starts, and answers
//     the request once the test closes holdRelease;
//   - "later", a Func, arms a slot that the next beat answers with the names
//     at the indices asked for, as "items" does.
type provider struct {
	// itemsRunCount counts the jobs "items" has run.
	itemsRunCount atomic.Int32
	holdStarted   chan struct{}
	holdRelease   chan struct{}
	// laterArmed is sent on as a call of "later" is armed, and
	// laterDropCount counts those a beat dropped, their calls having given
	// up.
	laterArmed     chan struct{}
	laterDropCount atomic.Int32
	// meetArrivalCount counts the calls of "meet" that have started, and
	// met is closed once two have.
	meetArrivalCount atomic.Int32
	met              chan struct{}
	// countInFlight is how many calls of "count" are running, and
	// countOverlapped is set once two ever ran at once.
	countInFlight   atomic.Int32
	countOverlapped atomic.Bool
}

func (*provider) Name() kernel.PluginName { return providerName }

func (*provider) Dependencies() []kernel.PluginName { return nil }

func (p *provider) Init(c *kernel.Configurator, _ any) error {
	c.InitResource(inventory{names: []string{"sword", "shield", "lamp"}})
	c.BindSocketIfDeclared(capability.Task(c, "items", "Lists the names of the items at the indices asked for.",
		func(access *kernel.Access) func(k *kernel.Kernel, request itemsRequest) (itemsResponse, error) {
			items := access.Read[inventory]()
			return func(k *kernel.Kernel, request itemsRequest) (itemsResponse, error) {
				p.itemsRunCount.Add(1)
				names := items.Get().names
				response := itemsResponse{Names: make([]string, len(request.Indices))}
				for i, index := range request.Indices {
					response.Names[i] = names[index]
				}
				return response, nil
			}
		}, capability.ReadOnly()))
	c.BindSocketIfDeclared(capability.Task(c, "rename", "Names an item.",
		func(access *kernel.Access) func(k *kernel.Kernel, request renameRequest) (renameResponse, error) {
			items := access.Write[inventory]()
			return func(k *kernel.Kernel, request renameRequest) (renameResponse, error) {
				names := items.Get().names
				previous := names[request.Index]
				names[request.Index] = request.Name
				return renameResponse{Previous: previous}, nil
			}
		}))
	c.BindSocketIfDeclared(capability.Task(c, "fail", "Fails.",
		func(*kernel.Access) func(k *kernel.Kernel, request failRequest) (emptyMessage, error) {
			return func(k *kernel.Kernel, request failRequest) (emptyMessage, error) {
				if request.Unavailable {
					return emptyMessage{}, capability.Unavailable{Reason: "not now: the fake is resting"}
				}
				return emptyMessage{}, errFake
			}
		}))
	c.BindSocketIfDeclared(capability.Task(c, "panic", "Panics.",
		func(*kernel.Access) func(k *kernel.Kernel, request emptyMessage) (emptyMessage, error) {
			return func(k *kernel.Kernel, request emptyMessage) (emptyMessage, error) {
				panic("the fake panics")
			}
		}))
	c.BindSocketIfDeclared(capability.Task(c, "meet", "Waits for another call.",
		func(access *kernel.Access) func(k *kernel.Kernel, request emptyMessage) (emptyMessage, error) {
			access.Read[inventory]()
			return func(k *kernel.Kernel, request emptyMessage) (emptyMessage, error) {
				if p.meetArrivalCount.Add(1) == 2 {
					close(p.met)
				}
				select {
				case <-p.met:
					return emptyMessage{}, nil
				case <-time.After(meetTimeout):
					return emptyMessage{}, capability.Unavailable{Reason: "no other call started"}
				}
			}
		}, capability.ReadOnly()))
	c.BindSocketIfDeclared(capability.Task(c, "count", "Counts its calls running at once.",
		func(access *kernel.Access) func(k *kernel.Kernel, request emptyMessage) (emptyMessage, error) {
			access.Write[inventory]()
			return func(k *kernel.Kernel, request emptyMessage) (emptyMessage, error) {
				if p.countInFlight.Add(1) > 1 {
					p.countOverlapped.Store(true)
				}
				time.Sleep(time.Millisecond)
				p.countInFlight.Add(-1)
				return emptyMessage{}, nil
			}
		}))
	c.BindSocketIfDeclared(capability.Task(c, "hold", "Answers once the test lets it.",
		func(access *kernel.Access) func(k *kernel.Kernel, request emptyMessage) (emptyMessage, error) {
			access.Write[inventory]()
			return func(k *kernel.Kernel, request emptyMessage) (emptyMessage, error) {
				p.holdStarted <- struct{}{}
				<-p.holdRelease
				return emptyMessage{}, nil
			}
		}))
	c.InitResource(laterSlots{})
	c.BindSocketIfDeclared(capability.Func("later", "Lists the names of the items at the indices asked for, at the next beat.",
		func(ctx context.Context, k *kernel.Kernel, request itemsRequest) (itemsResponse, error) {
			slot := capability.MakeSlot[itemsRequest, itemsResponse](request)
			k.Publish(laterEvent{slot: slot})
			return slot.Wait(ctx)
		}, capability.ReadOnly()))
	arm := c.RegisterTask1(func(k *kernel.Kernel, slot capability.Slot[itemsRequest, itemsResponse], pending kernel.Write[laterSlots]) kernel.NoResult {
		pending.Set(laterSlots{slots: append(pending.Get().slots, slot)})
		p.laterArmed <- struct{}{}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event laterEvent) (laterEvent, kernel.JobHandle) {
		return event, ex.Schedule(arm, event.slot, in).Handle()
	})
	beat := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, items kernel.Read[inventory]) kernel.NoResult {
		_ = items.Get().names[0]
		return kernel.NoResult{}
	})
	serve := c.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, pending kernel.Write[laterSlots], items kernel.Read[inventory]) kernel.NoResult {
		names := items.Get().names
		for _, slot := range pending.Get().slots {
			request, waiting := slot.Request()
			if !waiting {
				p.laterDropCount.Add(1)
				continue
			}
			response := itemsResponse{Names: make([]string, len(request.Indices))}
			for i, index := range request.Indices {
				response.Names[i] = names[index]
			}
			slot.Answer(response, nil)
		}
		pending.Set(laterSlots{slots: pending.Get().slots[:0]})
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event beatEvent) (beatEvent, kernel.JobHandle) {
		beaten := ex.Schedule(beat, kernel.NoArg{}, in).Handle()
		return event, ex.Schedule(serve, kernel.NoArg{}, beaten).Handle()
	})
	return nil
}

func (*provider) Start(*kernel.Kernel) error { return nil }

func (*provider) Stop(*kernel.Kernel) error { return nil }

func (*provider) Destroy() error { return nil }

// callerPlugin is the test's plugin, listed after the provider: it makes the
// Caller the tests call through.
type callerPlugin struct {
	caller *capability.Caller
}

func (*callerPlugin) Name() kernel.PluginName { return "test" }

func (*callerPlugin) Dependencies() []kernel.PluginName { return nil }

func (p *callerPlugin) Init(c *kernel.Configurator, _ any) error {
	p.caller = capability.NewCaller(c)
	return nil
}

func (*callerPlugin) Start(*kernel.Kernel) error { return nil }

func (*callerPlugin) Stop(*kernel.Kernel) error { return nil }

func (*callerPlugin) Destroy() error { return nil }

// socketReader declares mcp's socket, as the broker does, and keeps the
// entries it reads in Start.
type socketReader struct {
	socket  kernel.Socket[capability.Socket]
	entries []kernel.SocketEntry[capability.Socket]
}

func (*socketReader) Name() kernel.PluginName { return "reader" }

func (*socketReader) Dependencies() []kernel.PluginName { return nil }

func (r *socketReader) Init(c *kernel.Configurator, _ any) error {
	r.socket = c.DeclareSocket[capability.Socket](true)
	return nil
}

func (r *socketReader) Start(*kernel.Kernel) error {
	r.entries = r.socket.Entries()
	return nil
}

func (*socketReader) Stop(*kernel.Kernel) error { return nil }

func (*socketReader) Destroy() error { return nil }

// find answers the capability named name that the fake provider bound,
// failing the test when there is none.
func (r *socketReader) find(t *testing.T, name string) capability.Socket {
	t.Helper()
	for _, entry := range r.entries {
		if entry.Plugin == providerName && entry.Value.Name() == name {
			return entry.Value
		}
	}
	t.Fatalf("the fake provider bound no capability %q", name)
	return capability.Socket{}
}

// harness is a kernel of the fake provider and plugins after it, and the
// errors the kernel logged.
type harness struct {
	provider *provider
	kernel   *kernel.Kernel
	// mutex guards errorList, what the kernel logged as errors.
	mutex     sync.Mutex
	errorList []error
}

// spawn answers a harness whose kernel lists the fake provider, then plugins,
// on two workers. The supervisor quits when the test ends.
func spawn(t *testing.T, plugins ...kernel.Plugin) *harness {
	t.Helper()
	h := &harness{provider: &provider{
		met:         make(chan struct{}),
		holdStarted: make(chan struct{}, 1),
		holdRelease: make(chan struct{}),
		laterArmed:  make(chan struct{}, 2),
	}}
	supervisor := kernel.NewSupervisor(h)
	t.Cleanup(supervisor.Quit)
	id, err := supervisor.Spawn(nil, 2, append([]kernel.Plugin{h.provider}, plugins...)...)
	if err != nil {
		t.Fatal(err)
	}
	h.kernel = supervisor.GetKernel(id)
	return h
}

// spawnCaller answers a harness listing a Caller after the fake provider, and
// the Caller.
func spawnCaller(t *testing.T) (*harness, *capability.Caller) {
	t.Helper()
	test := &callerPlugin{}
	return spawn(t, test), test.caller
}

func (h *harness) LogErr(_ kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.errorList = append(h.errorList, err)
}

func (*harness) LogWarn(kernel.KernelID, string, ...any) {}

func (*harness) LogDebug(kernel.KernelID, string, ...any) {}

// loggedErrors answers what the kernel logged as errors so far.
func (h *harness) loggedErrors() []error {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return slices.Clone(h.errorList)
}
