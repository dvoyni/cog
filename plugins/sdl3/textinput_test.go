//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/sdl3"
)

// An input method's composition and candidates, and the dead keys and
// Compose a layout types through, are the system's, which no test drives
// unattended: that typing through them commits text into a field, and that
// the candidates show beside it, wants a person at the keyboard. These tests
// check what SDL tells: whether its text input is on in each window, the area
// it holds for the input method, and that the text it polls, as an input
// method commits it, reaches input character by character.

// editTextFields runs edit over input's EditedTextFields under its write
// lock, then pumps, so that ProcessInput tells the plugin what changed.
func (h *harness) editTextFields(edit func(fields input.WriteEditedTextFields)) {
	h.t.Helper()
	h.editFields = edit
	defer func() { h.editFields = nil }()
	h.pump(nil)
}

// textInputActive answers whether SDL's text input is on in window.
func (h *harness) textInputActive(window platform.Window) bool {
	var active bool
	platformtest.RunOnMainThread(func() { active = sdl3.TextInputActive(h.plugin, window) })
	return active
}

// textInputArea answers the area SDL holds for an input method in window,
// and the cursor's offset in it, in window space.
func (h *harness) textInputArea(window platform.Window) (platform.Rect, int) {
	var area platform.Rect
	var cursor int
	platformtest.RunOnMainThread(func() { area, cursor = sdl3.TextInputArea(h.plugin, window) })
	return area, cursor
}

func TestTextInputIsOnOnlyInAWindowWhileATextFieldIsEditedThere(t *testing.T) {
	h := newHarness(t)
	h.spawn()
	edited, other := h.openWindow(testWindow), h.openWindow(testWindow)
	if h.textInputActive(edited) || h.textInputActive(other) {
		t.Fatal("SDL's text input is on in a window opened, before any text field is edited")
	}

	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(edited, true) })
	if !h.textInputActive(edited) || h.textInputActive(other) {
		t.Errorf("while a field is edited in the first window SDL's text input is on %v there and %v in the other, want on there alone", h.textInputActive(edited), h.textInputActive(other))
	}

	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(edited, false) })
	if h.textInputActive(edited) {
		t.Error("SDL's text input is on after editing stopped")
	}
}

func TestAWindowClosedWhileATextFieldIsEditedClosesAsAnyOther(t *testing.T) {
	h := newHarness(t)
	h.spawn()
	window := h.openWindow(testWindow)
	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(window, true) })

	h.pump(func(manager *platform.WindowManager) { manager.Close(window) })
	h.pump(nil)
	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: window}}) {
		t.Errorf("closing a window edited published %v, want it closed", published)
	}
}

func TestTextPolledIsPublishedCharacterByCharacter(t *testing.T) {
	h := newHarness(t)
	h.spawn()
	window := h.openWindow(testWindow)
	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(window, true) })
	h.takeInput()

	// A layout types "é" through a dead key, and an input method commits
	// "日本" at once; SDL sends each as one text event.
	h.pushed(func() bool {
		return sdl3.PushText(h.plugin, window, "a") &&
			sdl3.PushText(h.plugin, window, "é") &&
			sdl3.PushText(h.plugin, window, "日本")
	})

	want := []any{
		input.TextEvent{Window: window, Char: 'a'},
		input.TextEvent{Window: window, Char: 'é'},
		input.TextEvent{Window: window, Char: '日'},
		input.TextEvent{Window: window, Char: '本'},
	}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("the text polled published %v, want %v", published, want)
	}
}

func TestTheInputMethodsAreaIsTheEditedFieldsUntilEditingStops(t *testing.T) {
	h := newHarness(t)
	h.spawn()
	window := h.openWindow(testWindow)
	field := platform.Rect{X: 40, Y: 60, Width: 120, Height: 24}
	const cursor = 30

	h.editTextFields(func(fields input.WriteEditedTextFields) {
		fields.SetEdited(window, true)
		fields.SetArea(window, field, cursor)
	})
	area, areaCursor := h.textInputArea(window)
	if !coversWithinAPoint(area, field) || areaCursor < cursor-1 || areaCursor > cursor+1 {
		t.Errorf("SDL's input method area is %+v with its cursor at %d, want %+v at %d, to a point", area, areaCursor, field, cursor)
	}

	moved := platform.Rect{X: 10, Y: 100, Width: 200, Height: 30}
	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetArea(window, moved, 0) })
	if area, areaCursor := h.textInputArea(window); !coversWithinAPoint(area, moved) || areaCursor > 1 {
		t.Errorf("after the field moved SDL's input method area is %+v with its cursor at %d, want %+v at 0, to a point", area, areaCursor, moved)
	}

	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(window, false) })
	if area, areaCursor := h.textInputArea(window); area != (platform.Rect{}) || areaCursor != 0 {
		t.Errorf("after editing stopped SDL's input method area is %+v with its cursor at %d, want none", area, areaCursor)
	}
}

// coversWithinAPoint answers whether area covers field, each of its edges
// within a point of field's: SDL's window coordinates are whole, and one of
// them is a point of window space or less at a scale of 1 or more.
func coversWithinAPoint(area, field platform.Rect) bool {
	within := func(outer, inner float32) bool { return outer-inner >= 0 && outer-inner <= 1 }
	return within(field.X, area.X) && within(field.Y, area.Y) &&
		within(area.X+area.Width, field.X+field.Width) && within(area.Y+area.Height, field.Y+field.Height)
}
