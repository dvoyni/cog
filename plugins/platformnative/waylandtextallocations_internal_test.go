//go:build linux && (amd64 || arm64) && !race

package platformnative

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// TestTypingAndCommittingTextAllocatesNothing types keys where a field is
// edited, a Compose sequence among them and a repeat, has the input method
// commit text over the text input, and IBus let a key through, forward one
// and commit, then collects the input source's changes, once warm: none of
// it allocates. The race detector's runtime allocates on its own, so it does
// not run under it.
func TestTypingAndCommittingTextAllocatesNothing(t *testing.T) {
	c := newTextConnection(t)
	dispatchTextInput(c, wayland.TextInputEnter, uint64(firstSurface))
	handler := linuxInputMethod{text: &c.text.linuxText, system: c}
	changes := make([]input.Change, 0, 32)
	var reported int
	cycle := func() {
		c.pressKey(evdevA, wayland.KeyPressed, pressedAt)
		c.pressKey(evdevA, wayland.KeyReleased, pressedAt)
		c.pressKey(evdevS, wayland.KeyPressed, pressedAt)
		c.countRepeats(at(400))
		c.pressKey(evdevS, wayland.KeyReleased, at(400))
		commitTextInput(c, "日本\x00")
		c.text.held[1] = linuxHeldKey{tag: 1, change: keyChange(input.KeyD, true, 0), keysym: 'd'}
		handler.Key(1)
		handler.ForwardKey('d', evdevD, 0)
		handler.CommitText([]byte("é"))
		changes = c.keyboard.appendChanges(changes[:0])
		reported = len(changes)
	}
	for range 8 {
		cycle()
	}

	allocations := testing.AllocsPerRun(100, cycle)

	if reported != 14 {
		t.Errorf("a burst reported %d input changes, want 14: A, ß, S and its repeat typing s, its release, 日本, D let through and forwarded, each typing d, and é", reported)
	}
	if allocations != 0 {
		t.Errorf("typing and committing text allocated %v times once warm, want none", allocations)
	}
}
