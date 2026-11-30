// Added for cog: this file is not the vendored code's.

package gamepad

import (
	"slices"
	"testing"

	"golang.org/x/sys/unix"
)

// A gamepad whose node fails to be read is dropped at once, rather than kept,
// with what it held, until its node's removal is heard.
func TestGamepadFailingToReadIsDropped(t *testing.T) {
	// A pipe with nothing written has no event pending, and a directory cannot be
	// read.
	var pipe [2]int
	if err := unix.Pipe2(pipe[:], unix.O_NONBLOCK|unix.O_CLOEXEC); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() {
		_ = unix.Close(pipe[0])
		_ = unix.Close(pipe[1])
	})
	directory, err := unix.Open(t.TempDir(), unix.O_RDONLY|unix.O_CLOEXEC, 0)
	if err != nil {
		t.Fatal(err)
	}
	list := gamepads{native: &nativeGamepadsImpl{}}
	healthy := &nativeGamepadImpl{fdPlus1: pipe[0] + 1}
	failing := &nativeGamepadImpl{fdPlus1: directory + 1}
	list.add("", "").native = failing
	list.add("", "").native = healthy
	if err := list.update(0, nil); err != nil {
		t.Fatal(err)
	}
	if got := list.appendGamepadIDs(nil); !slices.Equal(got, []ID{1}) {
		t.Errorf("the gamepads are %v, want the second alone", got)
	}
	if failing.fdPlus1 != 0 {
		t.Error("the failing gamepad's node is not closed")
	}
}
