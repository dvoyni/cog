//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/sdl3"
	"github.com/dvoyni/cog/plugins/sdl3/internal/sdl"
)

// readInputState runs read over input's State under its read lock, ticking
// the main thread until it has run.
func (h *harness) readInputState(read func(state *input.State)) {
	h.t.Helper()
	h.readState = read
	publishAndWait(h, readStateEvent{})
}

// label answers input's State's label of key.
func (h *harness) label(key input.Key) rune {
	h.t.Helper()
	var label rune
	h.readInputState(func(state *input.State) { label = state.Label(key) })
	return label
}

// takeInput answers input's events recorded since its last call.
func (h *harness) takeInput() []any {
	return h.take(&h.inputPublished)
}

// pushed runs push on the main thread, failing the test unless each event it
// pushed was taken, then pumps.
func (h *harness) pushed(push func() bool) {
	h.t.Helper()
	var taken bool
	platformtest.RunOnMainThread(func() { taken = push() })
	if !taken {
		h.t.Fatal("SDL took no event pushed, or its window is not open")
	}
	h.pump(nil)
}

// TestAnSDLButtonNoKeyNamesReportsNothing pushes SDL's buttons beside the
// five the mouse's keys name, the zero one and one past the last.
func TestAnSDLButtonNoKeyNamesReportsNothing(t *testing.T) {
	h := newHarness(t)
	h.spawn()
	window := h.openWindow(testWindow)

	h.pushed(func() bool {
		return sdl3.PushMouseButton(h.plugin, window, 0, 0, true, platform.Point{}) &&
			sdl3.PushMouseButton(h.plugin, window, 0, sdl.ButtonX2+1, true, platform.Point{})
	})

	if published := h.takeInput(); len(published) != 0 {
		t.Errorf("SDL's buttons 0 and %d published %v, want nothing", sdl.ButtonX2+1, published)
	}
}

// TestTouchAndAPenDriveTheMouse checks that the mouse SDL makes up from touch
// and from a pen is reported as the mouse, which the design leaves with no
// pointer kind of its own.
func TestTouchAndAPenDriveTheMouse(t *testing.T) {
	for name, which := range map[string]sdl.MouseID{"touch": sdl.TouchMouseID, "pen": sdl.PenMouseID} {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.spawn()
			window := h.openWindow(testWindow)
			h.pushed(func() bool {
				return sdl3.PushMouseMotion(h.plugin, window, 0, platform.Point{X: 1, Y: 2}, platform.Point{})
			})
			h.takeInput()

			h.pushed(func() bool {
				return sdl3.PushMouseMotion(h.plugin, window, which, platform.Point{X: 10, Y: 20}, platform.Point{X: 9, Y: 18}) &&
					sdl3.PushMouseButton(h.plugin, window, which, sdl.ButtonLeft, true, platform.Point{X: 10, Y: 20}) &&
					sdl3.PushMouseButton(h.plugin, window, which, sdl.ButtonLeft, false, platform.Point{X: 10, Y: 20})
			})

			want := []any{
				input.PointerMoveEvent{Window: window, Position: platform.Point{X: 10, Y: 20}, Delta: platform.Point{X: 9, Y: 18}},
				input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Pressed: true, Position: platform.Point{X: 10, Y: 20}},
				input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Position: platform.Point{X: 10, Y: 20}},
			}
			if published := h.takeInput(); !slices.Equal(published, want) {
				t.Errorf("the %s's touch published %v, want %v", name, published, want)
			}
			h.readInputState(func(state *input.State) {
				if state.PointerKind(window) != input.PointerKindMouse {
					t.Errorf("the %s drove the pointer as %v, want the mouse", name, state.PointerKind(window))
				}
			})
		})
	}
}

// keyPlaces are scancodes by USB's numbering, as the system reports them, and
// the key at each one's place on a US keyboard.
var keyPlaces = map[sdl.Scancode]input.Key{
	4: input.KeyA, 26: input.KeyW, 39: input.Key0, 40: input.KeyEnter, 49: input.KeyBackslash, 50: input.KeyBackslash,
	58: input.KeyF1, 83: input.KeyNumLock, 98: input.KeyNumpad0, 100: input.KeyIntlBackslash, 101: input.KeyContextMenu,
	115: input.KeyF24, 137: input.KeyIntlYen, 224: input.KeyLeftControl, 230: input.KeyRightAlt, 231: input.KeyRightSuper,
	282: input.KeyBrowserBack, 0: input.KeyUnknown, 135: input.KeyUnknown, 511: input.KeyUnknown,
}

// TestEachScancodeIsReportedAsTheKeyOfItsPlace pushes every scancode SDL
// numbers: each is reported as the key of its place, a scancode of no key's
// as KeyUnknown, and every key of the keyboard by one.
func TestEachScancodeIsReportedAsTheKeyOfItsPlace(t *testing.T) {
	h := newHarness(t)
	h.spawn()
	window := h.openWindow(testWindow)

	h.pushed(func() bool {
		for scancode := range sdl.ScancodeCount {
			if !sdl3.PushKey(h.plugin, window, scancode, sdl.KmodNone, true, false) || !sdl3.PushKey(h.plugin, window, scancode, sdl.KmodNone, false, false) {
				return false
			}
		}
		return true
	})

	published := h.takeInput()
	if len(published) != 2*int(sdl.ScancodeCount) {
		t.Fatalf("%d keys pressed and released published %d events, want %d", sdl.ScancodeCount, len(published), 2*sdl.ScancodeCount)
	}
	reported := map[input.Key]bool{}
	h.readInputState(func(state *input.State) {
		for index, event := range published {
			key, _ := event.(input.KeyEvent)
			want := input.KeyEvent{Window: window, Key: key.Key, Pressed: index%2 == 0, Label: state.Label(key.Key)}
			if wantKey, placed := keyPlaces[sdl.Scancode(index/2)]; placed {
				want.Key, want.Label = wantKey, state.Label(wantKey)
			}
			if event != want {
				t.Errorf("scancode %d published %v, want %v", index/2, event, want)
			}
			reported[key.Key] = true
		}
	})
	for key := input.KeyA; key < input.KeyMouseLeft; key++ {
		if !reported[key] {
			t.Errorf("no scancode reported %v", key)
		}
	}
}

// TestSDLsKeymapChangeIsPublishedInOrderWithTheKeys pushes SDL's keymap
// change between a key's press and its release, which SDL sends at every
// change of the system's keymap, the labels changed or not: the layout change
// is published between them. platformtest's
// LabelsFollowTheLayoutBeforeAndAfterASwitch checks a real switch.
func TestSDLsKeymapChangeIsPublishedInOrderWithTheKeys(t *testing.T) {
	h := newHarness(t)
	h.spawn()
	window := h.openWindow(testWindow)
	label := h.label(input.KeyQ)

	h.pushed(func() bool {
		return sdl3.PushKey(h.plugin, window, sdl.ScancodeQ, sdl.KmodNone, true, false) &&
			sdl3.PushKeymapChanged() &&
			sdl3.PushKey(h.plugin, window, sdl.ScancodeQ, sdl.KmodNone, false, false)
	})

	want := []any{
		input.KeyEvent{Window: window, Key: input.KeyQ, Pressed: true, Label: label},
		input.LayoutChangedEvent{},
		input.KeyEvent{Window: window, Key: input.KeyQ, Label: label},
	}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("a press, a layout change and a release published %v, want %v", published, want)
	}
}
