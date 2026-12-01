package input_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// expectLabels checks the input state's label of each key against labels.
func (h *harness) expectLabels(labels map[input.Key]rune) {
	h.t.Helper()
	for key, label := range labels {
		if got := h.state.Label(key); got != label {
			h.t.Errorf("the label of %v is %q, want %q", key, got, label)
		}
	}
}

func TestKeyLabelsFollowTheLayout(t *testing.T) {
	f := newFake()
	f.layout = map[input.Key]rune{input.KeyQ: 'q', input.KeyA: 'a', input.Key2: '2'}
	h := spawn(t, f)
	window := h.openFocused()

	h.expectLabels(map[input.Key]rune{
		input.KeyQ:         'q',
		input.KeyA:         'a',
		input.Key2:         '2',
		input.KeyF1:        0,
		input.KeyMouseLeft: 0,
		input.KeyUnknown:   0,
	})
	if got := countKey(f.labelled, input.KeyQ); got != 1 {
		t.Errorf("two runs asked the label of KeyQ %d times, want once, at start", got)
	}
	for _, key := range f.labelled {
		if key.IsMouseButton() || key == input.KeyUnknown {
			t.Errorf("the keyboard was asked the label of %v", key)
		}
	}

	f.layout = map[input.Key]rune{input.KeyQ: 'a', input.KeyA: 'q', input.Key2: 'é'}
	f.labelled = nil
	h.fake.report(
		keyChange(window, input.KeyQ, true, 0),
		input.Change{Kind: input.ChangeLayout},
		keyChange(window, input.KeyQ, false, 0),
		keyChange(window, input.KeyA, true, 0),
		keyChange(window, input.KeyMouseLeft, true, 0),
	)
	h.pump()
	want := []any{
		input.KeyEvent{Window: window, Key: input.KeyQ, Pressed: true, Label: 'q'},
		input.LayoutChangedEvent{},
		input.KeyEvent{Window: window, Key: input.KeyQ, Label: 'a'},
		input.KeyEvent{Window: window, Key: input.KeyA, Pressed: true, Label: 'q'},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Pressed: true},
	}
	h.expectPublished("the layout change", want...)
	h.expectLabels(map[input.Key]rune{input.KeyQ: 'a', input.KeyA: 'q', input.Key2: 'é'})
	if got := countKey(f.labelled, input.KeyQ); got != 1 {
		t.Errorf("the layout change asked the label of KeyQ %d times, want once", got)
	}

	f.labelled = nil
	h.fake.reportFocus(window, false)
	h.pump()
	want = []any{
		platform.FocusEvent{Window: window},
		input.KeyEvent{Window: window, Key: input.KeyA, MadeUp: true, Label: 'q'},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, MadeUp: true},
	}
	h.expectPublished("losing focus", want...)
	if len(f.labelled) != 0 {
		t.Errorf("a run without a layout change asked the labels of %v", f.labelled)
	}
}

// countKey answers how many times key is in keys.
func countKey(keys []input.Key, key input.Key) int {
	count := 0
	for _, each := range keys {
		if each == key {
			count++
		}
	}
	return count
}
