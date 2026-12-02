package capability

import (
	"context"
	"fmt"
	"sync"
)

// Slot is one call's crossing of the kernel: it holds the call's request and
// room for its answer. Req and Resp hold strings and lists, so neither enters
// the kernel: only the slot's index does, and a Slot is pointer-free, carried
// by an event or a task's arg.
//
// A Func that waits for a later beat arms with one: its body makes it with
// MakeSlot, publishes an event of its own plugin's carrying it, and waits on
// it with Wait. The event's task reads the request with Request and keeps the
// slot in a private resource of its plugin's, and the task serving the beat
// answers it with Answer. The task copies its answer out under its locks, as
// a Task's body does, so the answer shares no memory with any resource.
//
// A slot lasts until its Wait returns: then it is gone, Request answers false
// and Answer drops its answer. Its index is never given to another slot, so a
// job that runs on after its call gave up writes no other call's answer.
type Slot[Req, Resp any] struct {
	index uint64
}

// MakeSlot answers a slot holding request, for a Func's body to arm with and
// wait on once.
func MakeSlot[Req, Resp any](request Req) Slot[Req, Resp] {
	slotMutex.Lock()
	defer slotMutex.Unlock()
	lastSlotIndex++
	slotEntries[lastSlotIndex] = &slotEntry[Req, Resp]{request: request, answered: make(chan struct{})}
	return Slot[Req, Resp]{index: lastSlotIndex}
}

// Request answers the slot's request, and whether its call still waits for
// the answer. Once the call has given up it answers the zero Req and false,
// and the plugin that kept the slot drops it at its next beat, serving it no
// more.
func (s Slot[Req, Resp]) Request() (Req, bool) {
	slotMutex.Lock()
	defer slotMutex.Unlock()
	entry := s.find()
	if entry == nil {
		var zero Req
		return zero, false
	}
	return entry.request, true
}

// Answer answers the slot's call with response and err, never blocking, so a
// task calls it. A second answer, and an answer once the call has given up,
// are dropped.
func (s Slot[Req, Resp]) Answer(response Resp, err error) {
	slotMutex.Lock()
	defer slotMutex.Unlock()
	entry := s.find()
	if entry == nil {
		return
	}
	select {
	case <-entry.answered:
		return
	default:
	}
	entry.response = response
	entry.err = err
	close(entry.answered)
}

// Wait waits for the slot's answer and answers it, or, once ctx ends first,
// context.Cause(ctx), which the broker makes an Unavailable naming why the call
// gave up. The slot is gone once it returns. It is called once, by the body
// that made the slot, from outside the kernel, never from a task or handler;
// a second Wait panics.
func (s Slot[Req, Resp]) Wait(ctx context.Context) (Resp, error) {
	return s.wait(ctx, nil)
}

// find answers the slot's entry, or nil once its call has given up. It is
// called under slotMutex.
func (s Slot[Req, Resp]) find() *slotEntry[Req, Resp] {
	entry, _ := slotEntries[s.index].(*slotEntry[Req, Resp])
	return entry
}

// wait waits for the slot's answer, or for ctx to end, or for ended to
// deliver, a nil ended never delivering, and takes the slot out of the table.
// It answers the answer once given, else context.Cause(ctx) once ctx has ended,
// else ErrUnanswered. A slot no call waits on panics.
func (s Slot[Req, Resp]) wait(ctx context.Context, ended <-chan struct{}) (Resp, error) {
	slotMutex.Lock()
	entry := s.find()
	slotMutex.Unlock()
	if entry == nil {
		panic(fmt.Sprintf("capability: waiting on slot %d, which no call waits on", s.index))
	}
	select {
	case <-entry.answered:
	case <-ended:
	case <-ctx.Done():
	}
	slotMutex.Lock()
	delete(slotEntries, s.index)
	slotMutex.Unlock()
	select {
	case <-entry.answered:
		return entry.response, entry.err
	default:
	}
	var zero Resp
	if ctx.Err() != nil {
		return zero, context.Cause(ctx)
	}
	return zero, ErrUnanswered
}

// slotMutex guards lastSlotIndex and slotEntries.
var slotMutex sync.Mutex

// lastSlotIndex is the index the last slot made was given: each is given the
// next, so an index is never given twice.
var lastSlotIndex uint64

// slotEntries holds a *slotEntry of every slot whose call still waits, of
// every capability in every kernel, by its index.
var slotEntries = map[uint64]any{}

// slotEntry is what a slot holds: its request, and the answer once answered
// is closed.
type slotEntry[Req, Resp any] struct {
	request  Req
	response Resp
	err      error
	answered chan struct{}
}
