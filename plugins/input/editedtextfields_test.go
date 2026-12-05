package input_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// expectTold checks what the fake was told of the text fields edited since the
// last check against want, and that no error was logged.
func (h *harness) expectTold(what string, want ...any) {
	h.t.Helper()
	if got := h.fake.told; !slices.Equal(got, want) {
		h.t.Fatalf("%s told the source\n%v\nwant\n%v", what, got, want)
	}
	h.fake.told = nil
	if logged := h.takeLogged(); len(logged) != 0 {
		h.t.Fatalf("%s logged %v", what, logged)
	}
}

func TestTheSourceIsToldWhenATextFieldStartsAndStopsBeingEdited(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.expectTold("nothing edited")
	h.setEdited(window, true)
	h.expectTold("the edit starting", editedCall{window: window, edited: true})
	h.pump()
	h.expectTold("the edit going on")
	h.editTextFields(func(editedTextFields input.WriteEditedTextFields) {
		editedTextFields.SetEdited(window, false)
		editedTextFields.SetEdited(window, true)
	})
	h.expectTold("the edit stopped and started again between two runs")
	h.setEdited(window, false)
	h.expectTold("the edit stopping", editedCall{window: window})
	h.setEdited(window, false)
	h.expectTold("nothing edited still")
}

// The kernel ends with its last window, so another is kept open.
func TestTheSourceIsToldOfAWindowThatClosesWhileEdited(t *testing.T) {
	h := spawn(t, newFake())
	h.openFocused()
	window := h.open()
	h.setEdited(window, true)
	h.expectTold("the edit starting", editedCall{window: window, edited: true})
	h.close(window)
	h.expectTold("the window closing", editedCall{window: window})
}

func TestTheSourceIsToldWhereTheTextFieldEditedLiesAsItChanges(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	area := platform.Rect{X: 40, Y: 60, Width: 200, Height: 24}
	h.editTextFields(func(editedTextFields input.WriteEditedTextFields) {
		editedTextFields.SetEdited(window, true)
		editedTextFields.SetArea(window, area, 12)
	})
	h.expectTold("the edit starting", editedCall{window: window, edited: true}, areaCall{window: window, area: area, cursor: 12})
	h.editTextFields(func(editedTextFields input.WriteEditedTextFields) {
		editedTextFields.SetEdited(window, false)
		editedTextFields.SetEdited(window, true)
		editedTextFields.SetArea(window, area, 12)
	})
	h.expectTold("the same area set again")
	h.editTextFields(func(editedTextFields input.WriteEditedTextFields) { editedTextFields.SetArea(window, area, 20) })
	h.expectTold("the cursor moving", areaCall{window: window, area: area, cursor: 20})
	moved := platform.Rect{X: 40, Y: 90, Width: 200, Height: 24}
	h.editTextFields(func(editedTextFields input.WriteEditedTextFields) { editedTextFields.SetArea(window, moved, 20) })
	h.expectTold("the field moving", areaCall{window: window, area: moved, cursor: 20})
	h.setEdited(window, false)
	h.expectTold("the edit stopping", editedCall{window: window})
	h.setEdited(window, true)
	h.expectTold("an edit starting with no area", editedCall{window: window, edited: true})
}

func TestNoSourceBoundIsToldNothing(t *testing.T) {
	f := newFake()
	f.bindsKeyboardMouse = false
	h := spawn(t, f)
	window := h.openFocused()
	h.editTextFields(func(editedTextFields input.WriteEditedTextFields) {
		editedTextFields.SetEdited(window, true)
		editedTextFields.SetArea(window, platform.Rect{Width: 100, Height: 20}, 0)
	})
	h.expectTold("an edit starting with no source")
}
