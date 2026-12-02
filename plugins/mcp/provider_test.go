package mcp_test

import (
	"cmp"
	"context"
	"errors"
	"fmt"
	"slices"
	"sync/atomic"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// errFake is the error the "fail" capability answers when not asked for
// Unavailable.
var errFake = errors.New("fake failure")

// unavailableReason is the reason the "fail" capability's Unavailable gives.
const unavailableReason = "not now: the fake is resting"

// inventory is a fake provider's resource, which its capabilities read and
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

// renameRequest asks the "rename" capability to name the item at Index Name.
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

// echoMessage is the request and response of the "echo" capability, which
// answers the text it was asked.
type echoMessage struct {
	Text string
}

// echoEvent arms a call of the "echo" capability: its task answers the slot.
type echoEvent struct {
	slot capability.Slot[echoMessage, echoMessage]
}

// waitLinger is how long a call of the "wait" capability lingers once its
// wait has ended, so a Stop that did not wait for it would be seen.
const waitLinger = 50 * time.Millisecond

// provider is a fake providing plugin: it installs an inventory and binds its
// capabilities with BindSocketIfDeclared, as every provider does:
//
//   - "items", read-only, answers the names at the indices asked for;
//   - "rename", writing, names one item;
//   - "fail" answers Unavailable or errFake;
//   - "panic" panics;
//   - "hold", read-only, answers once the test closes holdRelease, and sends
//     on holdStarted as it starts;
//   - "echo", a Func, arms a slot whose task answers the text asked for;
//   - "wait", a Func, sends on waitStarted and waits on a slot no task
//     answers, until its ctx ends, then lingers for waitLinger;
//   - "explode", a Func, panics.
//
// Its Stop sends on stoppedMidWait whether a call of "wait" was still
// running.
type provider struct {
	name kernel.PluginName
	// itemsRunCount counts the jobs "items" has run.
	itemsRunCount atomic.Int32
	holdStarted   chan struct{}
	holdRelease   chan struct{}
	waitStarted   chan struct{}
	// waitsRunning counts the calls of "wait" running.
	waitsRunning   atomic.Int32
	stoppedMidWait chan bool
}

// newProvider answers a fake provider named name.
func newProvider(name kernel.PluginName) *provider {
	return &provider{
		name:           name,
		holdStarted:    make(chan struct{}, 1),
		holdRelease:    make(chan struct{}),
		waitStarted:    make(chan struct{}, 1),
		stoppedMidWait: make(chan bool, 1),
	}
}

func (p *provider) Name() kernel.PluginName { return p.name }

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
					return emptyMessage{}, capability.Unavailable{Reason: unavailableReason}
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
	c.BindSocketIfDeclared(capability.Task(c, "hold", "Answers once the test lets it.",
		func(*kernel.Access) func(k *kernel.Kernel, request emptyMessage) (emptyMessage, error) {
			return func(k *kernel.Kernel, request emptyMessage) (emptyMessage, error) {
				p.holdStarted <- struct{}{}
				<-p.holdRelease
				return emptyMessage{}, nil
			}
		}, capability.ReadOnly()))
	c.BindSocketIfDeclared(capability.Func("echo", "Answers the text asked for, from a task.",
		func(ctx context.Context, k *kernel.Kernel, request echoMessage) (echoMessage, error) {
			slot := capability.MakeSlot[echoMessage, echoMessage](request)
			k.Publish(echoEvent{slot: slot})
			return slot.Wait(ctx)
		}, capability.ReadOnly()))
	echo := c.RegisterTask0(func(k *kernel.Kernel, slot capability.Slot[echoMessage, echoMessage]) kernel.NoResult {
		if request, waiting := slot.Request(); waiting {
			slot.Answer(request, nil)
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event echoEvent) (echoEvent, kernel.JobHandle) {
		return event, ex.Schedule(echo, event.slot, in).Handle()
	})
	c.BindSocketIfDeclared(capability.Func("wait", "Waits until the call gives up.",
		func(ctx context.Context, k *kernel.Kernel, request emptyMessage) (emptyMessage, error) {
			p.waitsRunning.Add(1)
			defer p.waitsRunning.Add(-1)
			p.waitStarted <- struct{}{}
			response, err := capability.MakeSlot[emptyMessage, emptyMessage](request).Wait(ctx)
			time.Sleep(waitLinger)
			return response, err
		}, capability.ReadOnly()))
	c.BindSocketIfDeclared(capability.Func("explode", "Panics.",
		func(context.Context, *kernel.Kernel, emptyMessage) (emptyMessage, error) {
			panic("the fake explodes")
		}))
	return nil
}

func (*provider) Start(*kernel.Kernel) error { return nil }

func (p *provider) Stop(*kernel.Kernel) error {
	p.stoppedMidWait <- p.waitsRunning.Load() != 0
	return nil
}

func (*provider) Destroy() error { return nil }

// heading is a capability.TextValued fake: a direction, crossing as its name.
type heading int

// headingNames are the names headings cross as, by value.
var headingNames = []string{"north", "east", "south", "west"}

func (h heading) MarshalText() ([]byte, error) { return []byte(headingNames[h]), nil }

func (h *heading) UnmarshalText(text []byte) error {
	index := slices.Index(headingNames, string(text))
	if index < 0 {
		return fmt.Errorf("no heading is named %q", text)
	}
	*h = heading(index)
	return nil
}

func (heading) TextValues() ([]string, string) { return headingNames, "" }

// marker is a capability.TextValued fake that is a struct and admits more
// than its values: "none", or a word of lowercase letters.
type marker struct {
	word string
}

// markerPattern is the regular expression admitting the words a marker holds.
const markerPattern = "^[a-z]+$"

func (m marker) MarshalText() ([]byte, error) { return []byte(cmp.Or(m.word, "none")), nil }

func (m *marker) UnmarshalText(text []byte) error {
	m.word = ""
	if string(text) != "none" {
		m.word = string(text)
	}
	return nil
}

func (marker) TextValues() ([]string, string) { return []string{"none"}, markerPattern }

// waypoint is an element of steerRequest's list, holding a heading.
type waypoint struct {
	Heading heading
}

// steerRequest asks the "steer" capability to steer to Heading, through
// Waypoints, leaving Marker.
type steerRequest struct {
	Heading   heading
	Waypoints []waypoint
	Marker    marker
}

// steerResponse is the "steer" capability's answer: the heading and marker it
// was asked for.
type steerResponse struct {
	Heading heading
	Marker  marker
}

// bindSteer binds "steer", which answers the heading and marker of its
// request.
func bindSteer(c *kernel.Configurator) {
	c.BindSocketIfDeclared(capability.Task(c, "steer", "Steers.",
		func(*kernel.Access) func(k *kernel.Kernel, request steerRequest) (steerResponse, error) {
			return func(k *kernel.Kernel, request steerRequest) (steerResponse, error) {
				return steerResponse{Heading: request.Heading, Marker: request.Marker}, nil
			}
		}, capability.ReadOnly()))
}
