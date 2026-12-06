package xkb

import "testing"

// A state with no table, as the plugin keeps where no Compose file was found,
// composes nothing: every key keeps its own text, and a modifier is passed
// over as with a table.
func TestAComposeStateWithNoTableComposesNothing(t *testing.T) {
	var state ComposeState
	if !state.Feed(testKeysymDeadAcute) || state.Status() != ComposeNothing {
		t.Errorf("dead_acute: status %v, want nothing", state.Status())
	}
	if state.Feed(0xffe1) {
		t.Error("Shift_L was not passed over")
	}
	if state.Text() != "" || state.HasText() || state.Keysym() != 0 {
		t.Errorf("composed %q, %#x", state.Text(), state.Keysym())
	}
}

// Reset ends a sequence in progress, so the next key starts a new one.
func TestResetEndsTheComposeSequenceInProgress(t *testing.T) {
	table, err := ParseComposeTable([]byte(composeLine("composed")), "en_US.UTF-8")
	if err != nil {
		t.Fatal(err)
	}
	state := NewComposeState(table)
	state.Feed(testKeysymMultiKey)
	if state.Status() != ComposeComposing {
		t.Fatalf("Multi_key: status %v, want composing", state.Status())
	}
	state.Reset()
	if state.Status() != ComposeNothing {
		t.Fatalf("after Reset: status %v, want nothing", state.Status())
	}
	if state.Feed(testKeysymA); state.Status() != ComposeNothing {
		t.Errorf("a after Reset: status %v, want nothing", state.Status())
	}
	state.Feed(testKeysymMultiKey)
	if state.Feed(testKeysymA); state.Status() != ComposeComposed || state.Text() != "composed" {
		t.Errorf("Multi_key, a: status %v and %q, want composed", state.Status(), state.Text())
	}
}
