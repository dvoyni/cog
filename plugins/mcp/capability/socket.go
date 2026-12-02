package capability

import (
	"fmt"
	"reflect"
	"sync"
	"sync/atomic"

	"github.com/dvoyni/cog/kernel"
)

// Socket is one capability: a named, described, typed unit of what a plugin
// offers an agent, bound to mcp's socket on its own. It is a struct only its
// constructors fill, so no plugin offers a capability but in the forms they
// make. The broker reads it through its methods, and names the tool after the
// plugin that bound it.
type Socket struct {
	name         string
	description  string
	requestType  reflect.Type
	responseType reflect.Type
	readOnly     bool
	// call runs one call of the capability with a request holding its
	// request type, answering an any holding its response type, or nil.
	call func(k *kernel.Kernel, request any) (any, error)
}

// makeSocket answers the capability named name, described by description, of
// requests Req and responses Resp, with options set, answering calls with
// call, for each constructor to check and make what they share. A name that is
// not a lowercase identifier, or a Req or Resp that is not a struct crossing as
// an object, panics naming the capability, as Task says.
func makeSocket[Req, Resp any](name, description string, options []Option, call func(k *kernel.Kernel, request any) (any, error)) Socket {
	if !isLowercaseIdentifier(name) {
		panic(fmt.Sprintf("capability: %q is not named by a lowercase identifier", name))
	}
	capability := Socket{
		name:         name,
		description:  description,
		requestType:  reflect.TypeFor[Req](),
		responseType: reflect.TypeFor[Resp](),
		call:         call,
	}
	textValuedType := reflect.TypeFor[TextValued]()
	if capability.requestType.Kind() != reflect.Struct || reflect.PointerTo(capability.requestType).Implements(textValuedType) {
		panic(fmt.Sprintf("capability: %q's request, %s, is not a struct that crosses as an object", name, kernel.TypeName(capability.requestType)))
	}
	if capability.responseType.Kind() != reflect.Struct || reflect.PointerTo(capability.responseType).Implements(textValuedType) {
		panic(fmt.Sprintf("capability: %q's response, %s, is not a struct that crosses as an object", name, kernel.TypeName(capability.responseType)))
	}
	for _, option := range options {
		option(&capability)
	}
	return capability
}

// Task makes a capability that runs as a kernel task: each call runs one job of
// a task it registers in configurator's kernel, under the locks constructor
// declares, as kernel.Configurator.RegisterTask's constructor does, and answers
// what the body constructor returns answers. constructor runs once, here, and
// requests from access the handles the body uses. Neither may be nil.
//
// Req and Resp hold what an agent sends and reads, strings and lists among
// them, so neither is a task's arg or result: each call crosses the kernel
// through a slot of its own, holding the request and room for the response,
// and only the slot's index enters the kernel. The body is handed the request
// and returns the response under its locks, and the caller reads the response
// once they are released, so the body copies into it what it reads of a
// resource, and never answers a resource's own slice, map or pointer: the
// answer shares no memory with any resource.
//
// It also subscribes a handler of a private event, which a call publishes and
// which schedules the job. In a game that does not list mcp nothing publishes
// it, so the task costs nothing once the kernel is spawned. Calls run as their
// jobs' locks allow: those of a task that only reads run together, those of
// one that writes one at a time.
//
// A body returning Unavailable says it cannot serve the call now; any other
// error is a fault. A body that panics is recovered and logged by the kernel,
// and its call answers ErrUnanswered.
//
// name is a lowercase identifier, a lowercase ASCII letter followed by
// lowercase ASCII letters, digits and underscores, such as "voices", and Req
// and Resp are structs, since a tool's arguments and answer are objects: a
// one-value answer is a one-field struct, and a TextValued struct, which
// crosses as a string, will not do. Anything else is a composition error, and
// panics naming the capability, whether or not the kernel lists the broker.
func Task[Req, Resp any](
	configurator *kernel.Configurator,
	name, description string,
	constructor func(access *kernel.Access) func(k *kernel.Kernel, request Req) (Resp, error),
	options ...Option,
) Socket {
	if constructor == nil {
		panic(fmt.Sprintf("capability: task %q has a nil constructor", name))
	}
	id := lastTaskID.Add(1)
	kernelID := configurator.ID()
	slots := &slotTable[Req, Resp]{slots: map[uint64]*slot[Req, Resp]{}}
	task := configurator.RegisterTask(func(access *kernel.Access) kernel.TaskBody[uint64, kernel.NoResult] {
		body := constructor(access)
		if body == nil {
			panic(fmt.Sprintf("capability: task %q's constructor returned a nil body", name))
		}
		return func(k *kernel.Kernel, index uint64) kernel.NoResult {
			callSlot := slots.get(index)
			response, err := body(k, callSlot.request)
			callSlot.response = response
			callSlot.err = err
			callSlot.answered = true
			return kernel.NoResult{}
		}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event callEvent) (callEvent, kernel.JobHandle) {
		if event.task != id {
			return event, in
		}
		return event, ex.Schedule(task, event.slot, in).Handle()
	})
	return makeSocket[Req, Resp](name, description, options,
		func(k *kernel.Kernel, request any) (any, error) {
			if k.ID() != kernelID {
				panic(fmt.Sprintf("capability: task %q of kernel %v called in kernel %v", name, kernelID, k.ID()))
			}
			typed, ok := request.(Req)
			if !ok {
				panic(fmt.Sprintf("capability: task %q called with a request of type %T, want %v", name, request, reflect.TypeFor[Req]()))
			}
			index, callSlot := slots.add(typed)
			defer slots.remove(index)
			signal := kernel.NewSignal()
			_, done := k.Publish(callEvent{task: id, slot: index})
			k.Notify(signal, done)
			<-signal.C()
			if !callSlot.answered {
				return nil, ErrUnanswered
			}
			return callSlot.response, callSlot.err
		})
}

// Name answers the capability's name, without the prefix of the plugin that
// bound it.
func (s Socket) Name() string { return s.name }

// Description answers the prose an agent reads to decide whether to call the
// capability.
func (s Socket) Description() string { return s.description }

// RequestType answers the struct type of the capability's request.
func (s Socket) RequestType() reflect.Type { return s.requestType }

// ResponseType answers the struct type of the capability's response.
func (s Socket) ResponseType() reflect.Type { return s.responseType }

// ReadOnly answers whether the capability leaves the game as it is, as
// ReadOnly states.
func (s Socket) ReadOnly() bool { return s.readOnly }

// Call calls the capability with request, which holds its request type, in k,
// the kernel it was bound in, and answers its response, an any holding its
// response type, and its error, as the capability returned them. A call whose
// answer never came answers ErrUnanswered. It waits for the answer, so it is
// called from outside the kernel, never from a task or handler. A request of
// another type, or another kernel, is the caller's mistake, and panics.
func (s Socket) Call(k *kernel.Kernel, request any) (any, error) {
	return s.call(k, request)
}

// lastTaskID is the ID the last capability Task made was given: each is given
// the next, so the handlers of callEvent tell their own calls apart.
var lastTaskID atomic.Uint64

// callEvent is the private event a Task's call publishes: the handler of the
// Task given ID task schedules its job on the call's slot.
type callEvent struct {
	task uint64
	slot uint64
}

// slot is one call's crossing of the kernel: its request, and room for the
// answer its job writes, which the caller reads once the job has finished.
type slot[Req, Resp any] struct {
	request  Req
	response Resp
	err      error
	answered bool
}

// slotTable holds the slots of one Task's calls in flight, by index. An index
// is never given twice, so a job never writes a slot another call took.
type slotTable[Req, Resp any] struct {
	mutex     sync.Mutex
	lastIndex uint64
	slots     map[uint64]*slot[Req, Resp]
}

// add puts a slot holding request in the table, and answers its index and the
// slot.
func (t *slotTable[Req, Resp]) add(request Req) (uint64, *slot[Req, Resp]) {
	t.mutex.Lock()
	defer t.mutex.Unlock()
	t.lastIndex++
	callSlot := &slot[Req, Resp]{request: request}
	t.slots[t.lastIndex] = callSlot
	return t.lastIndex, callSlot
}

// get answers the slot at index.
func (t *slotTable[Req, Resp]) get(index uint64) *slot[Req, Resp] {
	t.mutex.Lock()
	defer t.mutex.Unlock()
	return t.slots[index]
}

// remove takes the slot at index out of the table.
func (t *slotTable[Req, Resp]) remove(index uint64) {
	t.mutex.Lock()
	defer t.mutex.Unlock()
	delete(t.slots, index)
}

// isLowercaseIdentifier answers whether name is a lowercase identifier, as
// Task says.
func isLowercaseIdentifier(name string) bool {
	for i, c := range name {
		if !('a' <= c && c <= 'z' || i > 0 && ('0' <= c && c <= '9' || c == '_')) {
			return false
		}
	}
	return name != ""
}
