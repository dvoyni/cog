package storefront_test

import (
	"errors"
	"fmt"
	"runtime"
	"slices"
	"sync"

	"github.com/dvoyni/cog/plugins/storefront"
)

// fakeBackend is the backend storefront's tests bind, recording every call
// it gets, in order, and every call that began beside another the socket's
// contract says it may not run with. Its fields are set before Spawn; what
// changes after is guarded, since Language and PlayerName may be called at
// once and the test reads what the jobs wrote.
type fakeBackend struct {
	// language and playerName are what Language and PlayerName answer.
	language   string
	playerName string
	// refusedNames are the achievements and stats the backend refuses, with
	// an error naming each.
	refusedNames []string
	// opensTextInput is what ShowTextInput answers.
	opensTextInput bool
	// opensStorePage is what ShowStorePage answers.
	opensStorePage bool
	// updateError is what every Update answers.
	updateError error
	// mutex guards callList, every call so far, which a test may give room
	// before Spawn so that recording allocates nothing; failedStoreCount, how
	// many of the next Store calls fail with errStoreFailed; readsInFlight
	// and soleCallsInFlight, how many calls to Language and PlayerName, and
	// to any other method, are in flight; and overlapList, the methods of the
	// calls that began beside another they may not run with.
	mutex             sync.Mutex
	callList          []fakeCall
	failedStoreCount  int
	readsInFlight     int
	soleCallsInFlight int
	overlapList       []string
}

// errStoreFailed is what a failing Store of the fake answers.
var errStoreFailed = errors.New("fake: the upload failed")

func (b *fakeBackend) UnlockAchievement(name string) error {
	b.record(fakeCall{method: "UnlockAchievement", name: name})
	return b.refusal(name)
}

func (b *fakeBackend) SetStat(name string, value int32) error {
	b.record(fakeCall{method: "SetStat", name: name, value: value})
	return b.refusal(name)
}

func (b *fakeBackend) Store() error {
	b.record(fakeCall{method: "Store"})
	b.mutex.Lock()
	defer b.mutex.Unlock()
	if b.failedStoreCount == 0 {
		return nil
	}
	b.failedStoreCount--
	return errStoreFailed
}

func (b *fakeBackend) Language() string {
	b.record(fakeCall{method: "Language"})
	return b.language
}

func (b *fakeBackend) PlayerName() string {
	b.record(fakeCall{method: "PlayerName"})
	return b.playerName
}

func (b *fakeBackend) ShowTextInput(field storefront.TextFieldBounds) bool {
	b.record(fakeCall{method: "ShowTextInput", field: field})
	return b.opensTextInput
}

func (b *fakeBackend) HideTextInput() { b.record(fakeCall{method: "HideTextInput"}) }

func (b *fakeBackend) ShowStorePage(appID uint32) bool {
	b.record(fakeCall{method: "ShowStorePage", appID: appID})
	return b.opensStorePage
}

func (b *fakeBackend) Update() error {
	b.record(fakeCall{method: "Update"})
	return b.updateError
}

func (b *fakeBackend) Close() { b.record(fakeCall{method: "Close"}) }

// calls answers every call so far, in order, each its method followed by
// what it was given.
func (b *fakeBackend) calls() []string {
	b.mutex.Lock()
	defer b.mutex.Unlock()
	calls := make([]string, len(b.callList))
	for i, call := range b.callList {
		switch call.method {
		case "UnlockAchievement":
			calls[i] = call.method + " " + call.name
		case "SetStat":
			calls[i] = fmt.Sprintf("%s %s %d", call.method, call.name, call.value)
		case "ShowTextInput":
			calls[i] = fmt.Sprintf("%s %v", call.method, call.field)
		case "ShowStorePage":
			calls[i] = fmt.Sprintf("%s %d", call.method, call.appID)
		default:
			calls[i] = call.method
		}
	}
	return calls
}

// overlaps answers the method of every call that began while another was in
// flight, but for Language and PlayerName beside each other.
func (b *fakeBackend) overlaps() []string {
	b.mutex.Lock()
	defer b.mutex.Unlock()
	return slices.Clone(b.overlapList)
}

// record keeps call, and holds it in flight over a yield of its goroutine,
// so that a call made beside it in breach of the socket's contract is seen.
func (b *fakeBackend) record(call fakeCall) {
	read := call.method == "Language" || call.method == "PlayerName"
	b.mutex.Lock()
	if b.soleCallsInFlight > 0 || (!read && b.readsInFlight > 0) {
		b.overlapList = append(b.overlapList, call.method)
	}
	if read {
		b.readsInFlight++
	} else {
		b.soleCallsInFlight++
	}
	b.callList = append(b.callList, call)
	b.mutex.Unlock()
	runtime.Gosched()
	b.mutex.Lock()
	defer b.mutex.Unlock()
	if read {
		b.readsInFlight--
	} else {
		b.soleCallsInFlight--
	}
}

// refusal answers an error naming a name the backend refuses, and nil for
// any other.
func (b *fakeBackend) refusal(name string) error {
	if slices.Contains(b.refusedNames, name) {
		return fmt.Errorf("fake: %q is refused", name)
	}
	return nil
}

// fakeCall is one call the fake backend got: the method and what it was
// given, kept unformatted so that recording one allocates nothing.
type fakeCall struct {
	method string
	name   string
	value  int32
	field  storefront.TextFieldBounds
	appID  uint32
}
