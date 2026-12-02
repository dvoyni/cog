package capability_test

import (
	"context"
	"errors"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// callBeating runs call on a goroutine of its own and publishes the fake
// provider's beat in h, waiting for each, until call returns, and answers what
// it returned.
func callBeating(t *testing.T, h *harness, call func() (any, error)) (any, error) {
	t.Helper()
	type answer struct {
		response any
		err      error
	}
	answered := make(chan answer, 1)
	go func() {
		response, err := call()
		answered <- answer{response, err}
	}()
	signal := kernel.NewSignal()
	for deadline := time.Now().Add(5 * time.Second); time.Now().Before(deadline); {
		select {
		case got := <-answered:
			return got.response, got.err
		default:
		}
		_, beaten := h.kernel.Publish(beatEvent{})
		h.kernel.Notify(signal, beaten)
		<-signal.C()
	}
	t.Fatal("no answer within 5s of beats")
	return nil, nil
}

// A Func that arms a request with a slot is answered by the task serving a
// later beat, and the Caller calls it as it calls a Task.
func TestAFuncArmsAndIsAnsweredByALaterTask(t *testing.T) {
	h, caller := spawnCaller(t)
	response, err := callBeating(t, h, func() (any, error) {
		return caller.Call[itemsResponse](h.kernel, providerName, "later", itemsRequest{Indices: []int{2, 1}})
	})
	if err != nil {
		t.Fatal(err)
	}
	if want := []string{"lamp", "shield"}; !slices.Equal(response.(itemsResponse).Names, want) {
		t.Errorf("later answered %q, want %q", response.(itemsResponse).Names, want)
	}
	if armed := len(h.provider.laterArmed); armed != 1 {
		t.Errorf("later armed %d times, want once", armed)
	}
}

// A Func's call whose ctx ends answers the ctx's cause, Slot.Wait's; the slot
// is gone, so the beat that would have served it drops it, and the next call
// is answered with its own answer.
func TestAFuncCallThatGivesUpHasItsSlotDropped(t *testing.T) {
	reader := &socketReader{}
	h := spawn(t, reader)
	later := reader.find(t, "later")
	gaveUp := errors.New("the test gave up")
	ctx, cancel := context.WithCancelCause(context.Background())
	answered := make(chan error, 1)
	go func() {
		_, err := later.Call(ctx, h.kernel, itemsRequest{Indices: []int{0}})
		answered <- err
	}()
	<-h.provider.laterArmed
	cancel(gaveUp)
	if err := <-answered; err != gaveUp {
		t.Errorf("later answered %v once its ctx ended, want its cause %v", err, gaveUp)
	}

	response, err := callBeating(t, h, func() (any, error) {
		return later.Call(context.Background(), h.kernel, itemsRequest{Indices: []int{1}})
	})
	if err != nil {
		t.Fatal(err)
	}
	if names := response.(itemsResponse).Names; !slices.Equal(names, []string{"shield"}) {
		t.Errorf("the next call of later answered %q, want [shield]", names)
	}
	if dropped := h.provider.laterDropCount.Load(); dropped != 1 {
		t.Errorf("the beats dropped %d slots, want the one whose call gave up", dropped)
	}
	if logged := h.loggedErrors(); len(logged) != 0 {
		t.Errorf("the kernel logged %v, want nothing", logged)
	}
}

// A slot answered twice keeps its first answer, and a slot whose call has
// given up answers no request and drops its answer.
func TestASlotKeepsItsFirstAnswerAndForgetsAGivenUpCall(t *testing.T) {
	answered := capability.MakeSlot[itemsRequest, itemsResponse](itemsRequest{Indices: []int{4}})
	if request, waiting := answered.Request(); !waiting || !slices.Equal(request.Indices, []int{4}) {
		t.Errorf("a fresh slot holds %v, waiting %v, want [4] and waiting", request.Indices, waiting)
	}
	answered.Answer(itemsResponse{Names: []string{"first"}}, nil)
	answered.Answer(itemsResponse{Names: []string{"second"}}, nil)
	response, err := answered.Wait(context.Background())
	if err != nil || !slices.Equal(response.Names, []string{"first"}) {
		t.Errorf("the slot answered %q, %v, want [first] and no error", response.Names, err)
	}

	abandoned := capability.MakeSlot[itemsRequest, itemsResponse](itemsRequest{Indices: []int{4}})
	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	if _, err := abandoned.Wait(ctx); err != context.Canceled {
		t.Errorf("the slot answered %v once its ctx ended, want %v", err, context.Canceled)
	}
	if _, waiting := abandoned.Request(); waiting {
		t.Error("the slot whose call gave up still answers its request")
	}
	abandoned.Answer(itemsResponse{Names: []string{"late"}}, nil)
}
