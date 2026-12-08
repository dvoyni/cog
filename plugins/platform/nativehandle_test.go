package platform_test

import (
	"runtime"
	"slices"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/platform"
)

// emptyHandle is an X11 window's native handle while the system has taken it
// back, and givenHandle the one it gives back.
var (
	emptyHandle = platform.NativeHandle{System: platform.WindowSystemX11, Display: 1}
	givenHandle = platform.NativeHandle{System: platform.WindowSystemX11, Display: 1, Window: 7}
)

func TestANativeHandleChangeIsPublishedAndAnsweredAndAnEmptyOneReleasedAtTheNextPump(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main"})
	h.pump()
	h.takePublished()
	h.fake.calls = nil

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeNativeHandle, Window: window, Native: emptyHandle})
	h.pump()
	if got, want := h.takePublished(), []any{platform.NativeHandleEvent{Window: window, Native: emptyHandle}}; !slices.Equal(got, want) {
		t.Fatalf("the empty handle published %v, want %v", got, want)
	}
	if got := h.manager.Native(window); got != emptyHandle {
		t.Fatalf("Native = %v, want the empty handle %v", got, emptyHandle)
	}
	if len(h.fake.calls) != 0 {
		t.Fatalf("the pump that published the empty handle called %v, want nothing before the next pump", h.fake.calls)
	}

	h.pump()
	h.pump()
	if want := []string{"release native handle"}; !slices.Equal(h.fake.calls, want) {
		t.Fatalf("with no job scheduled, the next pumps called %v, want %v once", h.fake.calls, want)
	}

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeNativeHandle, Window: window, Native: givenHandle})
	h.pump()
	h.pump()
	if got, want := h.takePublished(), []any{platform.NativeHandleEvent{Window: window, Native: givenHandle}}; !slices.Equal(got, want) {
		t.Fatalf("the new handle published %v, want %v", got, want)
	}
	if got := h.manager.Native(window); got != givenHandle {
		t.Errorf("Native = %v, want the new handle %v", got, givenHandle)
	}
	if want := []string{"release native handle"}; !slices.Equal(h.fake.calls, want) {
		t.Errorf("after the new handle the fake was called %v, want %v alone", h.fake.calls, want)
	}
}

func TestAnEmptyNativeHandleIsReleasedOnlyOnceItsEventsJobsFinish(t *testing.T) {
	holder := &stopStep[platform.NativeHandleEvent]{name: "holder", let: make(chan struct{})}
	h := spawnWith(t, newFake(), nil, holder)
	window := h.open(platform.WindowEntry{Title: "main"})
	h.pump()
	h.fake.calls = nil

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeNativeHandle, Window: window, Native: emptyHandle})
	h.pump()
	h.pump()
	h.pump()
	if len(h.fake.calls) != 0 {
		t.Fatalf("with the event's job still running the pumps called %v, want nothing", h.fake.calls)
	}

	close(holder.let)
	deadline := time.Now().Add(5 * time.Second)
	for len(h.fake.calls) == 0 {
		if time.Now().After(deadline) {
			t.Fatal("ReleaseNativeHandle was not called in 5s after the event's job finished")
		}
		runtime.Gosched()
		h.pump()
	}
	h.pump()
	if want := []string{"release native handle"}; !slices.Equal(h.fake.calls, want) {
		t.Errorf("the pumps called %v, want %v once", h.fake.calls, want)
	}
}

func TestAWindowOpensWithAnEmptyHandleAndAZeroSizeAndTakesItsFirstHandleThroughTheChange(t *testing.T) {
	f := newFake()
	f.dropOpenings = true
	h := spawn(t, f)
	window := h.open(platform.WindowEntry{Title: "main", Size: platform.Size{Width: 800, Height: 600}})
	h.pump()
	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeOpened, Window: window, Native: emptyHandle})
	h.pump()
	if got, want := h.takePublished(), []any{platform.WindowOpenedEvent{Window: window}}; !slices.Equal(got, want) {
		t.Fatalf("the opening published %v, want %v", got, want)
	}
	if got := h.manager.Native(window); !h.manager.IsOpen(window) || got != emptyHandle || h.manager.Size(window) != (platform.Size{}) {
		t.Fatalf("open %v, Native %v and Size %v, want open with the empty handle and a zero size", h.manager.IsOpen(window), got, h.manager.Size(window))
	}

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeNativeHandle, Window: window, Native: givenHandle})
	h.pump()
	if got, want := h.takePublished(), []any{platform.NativeHandleEvent{Window: window, Native: givenHandle}}; !slices.Equal(got, want) {
		t.Fatalf("the first handle published %v, want %v", got, want)
	}
	if got := h.manager.Native(window); got != givenHandle {
		t.Errorf("Native = %v, want the first handle %v", got, givenHandle)
	}
}

func TestANativeHandleThatDoesNotAlternateEmptyAndReleasedPanics(t *testing.T) {
	for _, test := range []struct {
		name    string
		handles []platform.NativeHandle
	}{
		{"a handle replacing one not empty", []platform.NativeHandle{givenHandle}},
		{"an empty handle emptied again", []platform.NativeHandle{emptyHandle, emptyHandle}},
		{"a handle before the empty one is released", []platform.NativeHandle{emptyHandle, givenHandle}},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := spawn(t, newFake())
			window := h.open(platform.WindowEntry{Title: "main"})
			h.pump()
			for _, native := range test.handles {
				h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeNativeHandle, Window: window, Native: native})
			}
			h.pump()
			h.mutex.Lock()
			errors := slices.Clone(h.errors)
			h.mutex.Unlock()
			if len(errors) != 1 || !strings.Contains(errors[0].Error(), "not alternating empty and released") {
				t.Fatalf("the pump logged %v, want its panic over the handles", errors)
			}
		})
	}
}
