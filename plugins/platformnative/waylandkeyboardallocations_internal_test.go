//go:build linux && (amd64 || arm64) && !race

package platformnative

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
	"github.com/dvoyni/cog/plugins/platformnative/internal/xkb"
)

// TestMakingAndDecodingKeysAllocatesNothing makes a burst of keys with
// modifiers, a repeat and a focus loss as the driver does, fed to the
// dispatcher, then decodes them, counts the repeats and collects the input
// source's changes, once warm: none of it allocates. What libwayland's
// callback through purego allocates is outside it, until purego#562 is
// released. The race detector's runtime allocates on its own, so it does not
// run under it. It skips where libwayland does not load.
func TestMakingAndDecodingKeysAllocatesNothing(t *testing.T) {
	if err := wayland.Load(); err != nil {
		t.Skip(err)
	}
	p := NewPlugin()
	c := &p.native.wayland
	c.windows = []waylandWindow{{window: firstWindow, id: 1, surface: firstSurface}}
	keymap, err := xkb.ReadKeymap(readTestKeymap(t, "us"))
	if err != nil {
		t.Fatal(err)
	}
	c.keyboard.keymap = keymap
	source := waylandInput{plugin: p}
	changes := make([]input.Change, 0, 16)
	var reported int
	cycle := func() {
		MakeWaylandKey(p, firstWindow, input.KeyLeftShift, input.ModifierShift, true, false)
		MakeWaylandKey(p, firstWindow, input.KeyW, input.ModifierShift|input.ModifierCapsLock, true, false)
		MakeWaylandKey(p, firstWindow, input.KeyW, input.ModifierShift|input.ModifierCapsLock, true, true)
		MakeWaylandKey(p, firstWindow, input.KeyW, input.ModifierShift, false, false)
		MakeWaylandFocus(p, firstWindow, false)
		c.decode()
		c.countRepeats(pressedAt)
		changes = source.AppendChanges(changes[:0])
		reported = len(changes)
	}
	for range 8 {
		cycle()
	}

	allocations := testing.AllocsPerRun(100, cycle)

	if reported != 6 {
		t.Errorf("a burst reported %d input changes, want 6: the focus, three keys, a repeat and the focus lost", reported)
	}
	if allocations != 0 {
		t.Errorf("making and decoding a burst of keys allocated %v times once warm, want none", allocations)
	}
}
