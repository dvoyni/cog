package capability_test

import (
	"context"
	"errors"
	"reflect"
	"slices"
	"strings"
	"sync"
	"testing"

	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// A Task bound with BindSocketIfDeclared answers a call through the Caller,
// computed in one job under the read lock its constructor declared.
func TestATaskAnswersItsCallFromOneJob(t *testing.T) {
	h, caller := spawnCaller(t)
	response, err := caller.Call[itemsResponse](h.kernel, providerName, "items", itemsRequest{Indices: []int{2, 0}})
	if err != nil {
		t.Fatal(err)
	}
	if want := []string{"lamp", "sword"}; !slices.Equal(response.Names, want) {
		t.Errorf("items answered %q, want %q", response.Names, want)
	}
	if got := h.provider.itemsRunCount.Load(); got != 1 {
		t.Errorf("items ran %d jobs, want 1", got)
	}
}

// A request and a response holding strings and slices cross through the
// slot, and an answer shares no memory with the resource it was read from: a
// rename in place after it leaves it as it was.
func TestAnAnswerSharesNoMemoryWithAResource(t *testing.T) {
	h, caller := spawnCaller(t)
	before, err := caller.Call[itemsResponse](h.kernel, providerName, "items", itemsRequest{Indices: []int{0, 1, 2}})
	if err != nil {
		t.Fatal(err)
	}
	renamed, err := caller.Call[renameResponse](h.kernel, providerName, "rename", renameRequest{Index: 1, Name: "buckler"})
	if err != nil {
		t.Fatal(err)
	}
	if renamed.Previous != "shield" {
		t.Errorf("rename answered the previous name %q, want %q", renamed.Previous, "shield")
	}
	after, err := caller.Call[itemsResponse](h.kernel, providerName, "items", itemsRequest{Indices: []int{0, 1, 2}})
	if err != nil {
		t.Fatal(err)
	}
	if want := []string{"sword", "shield", "lamp"}; !slices.Equal(before.Names, want) {
		t.Errorf("the answer before the rename reads %q after it, want %q", before.Names, want)
	}
	if want := []string{"sword", "buckler", "lamp"}; !slices.Equal(after.Names, want) {
		t.Errorf("the answer after the rename reads %q, want %q", after.Names, want)
	}
}

// Unavailable and any other error a body returns come back to the caller as
// they were returned.
func TestErrorsComeBackAsReturned(t *testing.T) {
	h, caller := spawnCaller(t)
	_, err := caller.Call[emptyMessage](h.kernel, providerName, "fail", failRequest{Unavailable: true})
	var unavailable capability.Unavailable
	if !errors.As(err, &unavailable) || unavailable.Reason != "not now: the fake is resting" {
		t.Errorf("fail answered %v, want Unavailable with its reason", err)
	}
	if _, err := caller.Call[emptyMessage](h.kernel, providerName, "fail", failRequest{}); err != errFake {
		t.Errorf("fail answered %v, want %v", err, errFake)
	}
}

// A task that panics leaves its call answered with ErrUnanswered, its panic
// logged, and the next call is answered as before.
func TestATaskThatPanicsLeavesItsCallAnsweredWithAnError(t *testing.T) {
	h, caller := spawnCaller(t)
	if _, err := caller.Call[emptyMessage](h.kernel, providerName, "panic", emptyMessage{}); err != capability.ErrUnanswered {
		t.Errorf("panic answered %v, want %v", err, capability.ErrUnanswered)
	}
	logged := h.loggedErrors()
	if len(logged) != 1 || !strings.Contains(logged[0].Error(), "the fake panics") {
		t.Errorf("the kernel logged %v, want the fake's panic", logged)
	}
	if _, err := caller.Call[itemsResponse](h.kernel, providerName, "items", itemsRequest{}); err != nil {
		t.Errorf("items answered %v after the panic, want no error", err)
	}
}

// Calls of a task that only reads run together: each call of "meet" waits
// for the other to start.
func TestCallsOfAReadingTaskRunTogether(t *testing.T) {
	h, caller := spawnCaller(t)
	var group sync.WaitGroup
	errs := make([]error, 2)
	for i := range errs {
		group.Go(func() {
			_, errs[i] = caller.Call[emptyMessage](h.kernel, providerName, "meet", emptyMessage{})
		})
	}
	group.Wait()
	for _, err := range errs {
		if err != nil {
			t.Errorf("meet answered %v, want no error", err)
		}
	}
}

// Calls of a task that writes run one at a time, however many are made at
// once.
func TestCallsOfAWritingTaskRunOneAtATime(t *testing.T) {
	h, caller := spawnCaller(t)
	var group sync.WaitGroup
	for range 8 {
		group.Go(func() {
			if _, err := caller.Call[emptyMessage](h.kernel, providerName, "count", emptyMessage{}); err != nil {
				t.Errorf("count answered %v, want no error", err)
			}
		})
	}
	group.Wait()
	if h.provider.countOverlapped.Load() {
		t.Error("calls of count ran at once, want one at a time")
	}
}

// A bound capability reports to the plugin declaring mcp's socket what its
// constructor was given: its name, description, request and response types,
// and whether it is read-only.
func TestACapabilityReportsWhatItsConstructorWasGiven(t *testing.T) {
	reader := &socketReader{}
	spawn(t, reader)
	byName := map[string]capability.Socket{}
	for _, entry := range reader.entries {
		if entry.Plugin != providerName {
			t.Errorf("%q was bound by %q, want %q", entry.Value.Name(), entry.Plugin, providerName)
		}
		byName[entry.Value.Name()] = entry.Value
	}
	items := byName["items"]
	if items.Description() != "Lists the names of the items at the indices asked for." {
		t.Errorf("items is described %q", items.Description())
	}
	if items.RequestType() != reflect.TypeFor[itemsRequest]() || items.ResponseType() != reflect.TypeFor[itemsResponse]() {
		t.Errorf("items takes %v and answers %v, want itemsRequest and itemsResponse", items.RequestType(), items.ResponseType())
	}
	if !items.ReadOnly() {
		t.Error("items is not read-only, want read-only")
	}
	if byName["rename"].ReadOnly() {
		t.Error("rename is read-only, want writing")
	}
}

// A Task's call whose ctx ends answers the ctx's cause while its job still
// runs; the job runs on, its answer dropped, nothing is logged, and the next
// call is answered as before.
func TestATaskCallThatGivesUpLeavesItsJobUnheard(t *testing.T) {
	reader := &socketReader{}
	h := spawn(t, reader)
	hold := reader.find(t, "hold")
	gaveUp := errors.New("the test gave up")
	ctx, cancel := context.WithCancelCause(context.Background())
	answered := make(chan error, 1)
	go func() {
		_, err := hold.Call(ctx, h.kernel, emptyMessage{})
		answered <- err
	}()
	<-h.provider.holdStarted
	cancel(gaveUp)
	if err := <-answered; err != gaveUp {
		t.Errorf("hold answered %v once its ctx ended, want its cause %v", err, gaveUp)
	}

	close(h.provider.holdRelease)
	// items reads what hold writes, so it runs once hold's job has answered.
	response, err := reader.find(t, "items").Call(context.Background(), h.kernel, itemsRequest{Indices: []int{1}})
	if err != nil {
		t.Fatal(err)
	}
	if names := response.(itemsResponse).Names; !slices.Equal(names, []string{"shield"}) {
		t.Errorf("items answered %q after hold's job ran on, want [shield]", names)
	}
	if logged := h.loggedErrors(); len(logged) != 0 {
		t.Errorf("the kernel logged %v, want nothing", logged)
	}
}
