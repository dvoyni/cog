// Added for cog: this file is not the vendored code's.

package gamepad_test

import (
	"syscall/js"
	"testing"

	"github.com/dvoyni/cog/plugins/gamepad/internal/gamepad"
)

// TestUpdateFindsGamepadReplaced tests that a gamepad found at the index another
// disconnected from between two updates is another Gamepad, of the same kind or
// not, and that one that stayed is the same.
func TestUpdateFindsGamepadReplaced(t *testing.T) {
	id := "first"
	setNavigator(t, func() any {
		gp := object.New()
		gp.Set("index", 0)
		gp.Set("id", id)
		gp.Set("mapping", "standard")
		gp.Set("axes", []any{})
		gp.Set("buttons", []any{})
		return []any{gp}
	})
	// Node has no events, so the listeners are the test's.
	original := js.Global().Get("addEventListener")
	t.Cleanup(func() { js.Global().Set("addEventListener", original) })
	listeners := map[string]js.Value{}
	addEventListener := js.FuncOf(func(this js.Value, args []js.Value) any {
		listeners[args[0].String()] = args[1]
		return nil
	})
	t.Cleanup(addEventListener.Release)
	js.Global().Set("addEventListener", addEventListener)
	disconnect := func() {
		gp := object.New()
		gp.Set("index", 0)
		event := object.New()
		event.Set("gamepad", gp)
		listeners["gamepaddisconnected"].Invoke(event)
	}

	var gps gamepad.Gamepads
	n := &gamepad.JSGamepads{}
	if err := n.Init(&gps); err != nil {
		t.Fatal(err)
	}
	find := func() *gamepad.Gamepad {
		t.Helper()
		if err := n.Update(&gps); err != nil {
			t.Fatal(err)
		}
		ids := gps.AppendGamepadIDs(nil)
		if len(ids) != 1 {
			t.Fatalf("gamepads: got %d, want 1", len(ids))
		}
		return gps.Get(ids[0])
	}
	first := find()
	if find() != first {
		t.Error("a gamepad that stayed is another Gamepad")
	}
	disconnect()
	second := find()
	if second == first {
		t.Error("another gamepad of the same kind is the same Gamepad")
	}
	id = "third"
	disconnect()
	third := find()
	if third == second || third.Name() != "third" {
		t.Errorf("another gamepad is %q, the same Gamepad: %t", third.Name(), third == second)
	}
	if find() != third {
		t.Error("a gamepad that stayed is another Gamepad")
	}
}
