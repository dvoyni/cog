package storefront_test

import (
	"errors"
	"fmt"
	"slices"
	"sync"

	"github.com/dvoyni/cog/plugins/storefront"
)

// fakeBackend is the backend storefront's tests bind, recording every call
// it gets, in order. Its fields are set before Spawn; what changes after is
// guarded, since Language and PlayerName may be called at once and the test
// reads what the jobs wrote.
type fakeBackend struct {
	// language and playerName are what Language and PlayerName answer.
	language   string
	playerName string
	// refusedNames are the achievements and stats the backend refuses, with
	// an error naming each.
	refusedNames []string
	// opensTextInput is what ShowTextInput answers.
	opensTextInput bool
	// updateError is what every Update answers.
	updateError error
	// mutex guards callList, every call so far, and failedStoreCount, how
	// many of the next Store calls fail with errStoreFailed.
	mutex            sync.Mutex
	callList         []string
	failedStoreCount int
}

// errStoreFailed is what a failing Store of the fake answers.
var errStoreFailed = errors.New("fake: the upload failed")

func (b *fakeBackend) UnlockAchievement(name string) error {
	b.record("UnlockAchievement " + name)
	return b.refusal(name)
}

func (b *fakeBackend) SetStat(name string, value int32) error {
	b.record(fmt.Sprintf("SetStat %s %d", name, value))
	return b.refusal(name)
}

func (b *fakeBackend) Store() error {
	b.record("Store")
	b.mutex.Lock()
	defer b.mutex.Unlock()
	if b.failedStoreCount == 0 {
		return nil
	}
	b.failedStoreCount--
	return errStoreFailed
}

func (b *fakeBackend) Language() string {
	b.record("Language")
	return b.language
}

func (b *fakeBackend) PlayerName() string {
	b.record("PlayerName")
	return b.playerName
}

func (b *fakeBackend) ShowTextInput(field storefront.TextFieldBounds) bool {
	b.record(fmt.Sprintf("ShowTextInput %v", field))
	return b.opensTextInput
}

func (b *fakeBackend) HideTextInput() { b.record("HideTextInput") }

func (b *fakeBackend) Update() error {
	b.record("Update")
	return b.updateError
}

func (b *fakeBackend) Close() { b.record("Close") }

// calls answers every call so far, in order.
func (b *fakeBackend) calls() []string {
	b.mutex.Lock()
	defer b.mutex.Unlock()
	return slices.Clone(b.callList)
}

func (b *fakeBackend) record(call string) {
	b.mutex.Lock()
	defer b.mutex.Unlock()
	b.callList = append(b.callList, call)
}

// refusal answers an error naming a name the backend refuses, and nil for
// any other.
func (b *fakeBackend) refusal(name string) error {
	if slices.Contains(b.refusedNames, name) {
		return fmt.Errorf("fake: %q is refused", name)
	}
	return nil
}
