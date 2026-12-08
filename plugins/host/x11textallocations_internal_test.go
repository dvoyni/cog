//go:build linux && !android && (amd64 || arm64) && !race

package host

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
)

// TestAPumpThroughKeysTypingTextOnX11AllocatesNothing has keys typed where
// a field is edited, a Compose sequence among them, and IBus let a key
// through, forward one and commit, then pumps them and IBus, once warm:
// none of it allocates. The race detector's runtime allocates on its own,
// so it does not run under it.
func TestAPumpThroughKeysTypingTextOnX11AllocatesNothing(t *testing.T) {
	connection, window := newX11TextConnection(t)
	handler := linuxInputMethod{text: &connection.text, system: connection}
	burst := []sentKey{
		{keycodeShiftL, 0, true, 10}, {keycodeS, x11ShiftMask, true, 20}, {keycodeShiftL, x11ShiftMask, false, 30},
		{keycodeA, 0, true, 40}, {keycodeA, 0, false, 50}, {keycodeS, 0, true, 60}, {keycodeS, 0, false, 70},
	}
	commit := []byte("日本")
	var reported int
	pump := func() {
		connection.text.held[1] = linuxHeldKey{tag: 1, change: x11KeyChange(input.KeyD, true, 0), keysym: 'd'}
		handler.Key(1)
		handler.ForwardKey('d', 32, 0)
		handler.CommitText(commit)
		sendKeys(t, connection, window, burst...)
		connection.read()
		connection.pollInputMethod()
		reported = len(connection.inputChanges)
		connection.inputChanges = connection.inputChanges[:0]
	}
	for range 8 {
		pump()
	}

	allocations := testing.AllocsPerRun(50, pump)

	if reported != 15 {
		t.Errorf("a burst reported %d input changes, want 15: D let through and forwarded, each typing d, 日本, and the seven keys, S typing S and A then S typing ß", reported)
	}
	if allocations != 0 {
		t.Errorf("a pump through keys typing text allocated %v times once warm, want none", allocations)
	}
}
