// Added for cog: this file is not the vendored code's.

package gamepad

import (
	"errors"
	"slices"
	"testing"
)

// failingNativeGamepad is a gamepad that fails once err is set.
type failingNativeGamepad struct {
	nativeGamepadVirtual
	err    error
	closed bool
}

func (g *failingNativeGamepad) update(*gamepads) error { return g.err }

func (g *failingNativeGamepad) close() { g.closed = true }

// failingNativeGamepads is a device layer that fails once err is set.
type failingNativeGamepads struct {
	err error
}

func (*failingNativeGamepads) init(*gamepads) error { return nil }

func (g *failingNativeGamepads) update(*gamepads) error { return g.err }

func TestFailingGamepadIsDroppedAndTheRestGoOn(t *testing.T) {
	list := gamepads{native: &failingNativeGamepads{}}
	var natives [3]*failingNativeGamepad
	for index := range natives {
		natives[index] = &failingNativeGamepad{}
		list.add("", "").native = natives[index]
	}
	natives[1].err = errors.New("the gamepad fails")
	for range 2 {
		if err := list.update(0, nil); err != nil {
			t.Fatal(err)
		}
		if got := list.appendGamepadIDs(nil); !slices.Equal(got, []ID{0, 2}) {
			t.Fatalf("the gamepads are %v, want the first and the last", got)
		}
	}
	if natives[0].closed || !natives[1].closed || natives[2].closed {
		t.Error("the failing gamepad is not closed, or another is")
	}
}

func TestFailingDeviceLayerIsAnswered(t *testing.T) {
	native := &failingNativeGamepads{err: errors.New("the layer fails")}
	list := gamepads{native: native}
	if err := list.update(0, nil); !errors.Is(err, native.err) {
		t.Errorf("the update answered %v, want %v", err, native.err)
	}
}
