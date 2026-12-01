package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/ui"
)

func TestTheGameStartsAndStopsEditing(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "ab"}, nil)
	h.request = func(tree tree) {
		tree.Focus(fieldID)
		tree.StartEditing(fieldID)
	}
	h.stepAndExpect("ab")
	h.KeyboardMouse().Type(h.window, "c")
	h.stepAndExpect("abc", "in", "start", "edit")
	if !h.isEditing {
		t.Error("as it reacted the game read that nothing is edited")
	}
	h.request = func(tree tree) { tree.StopEditing() }
	h.stepAndExpect("abc")
	h.stepAndExpect("abc", "end")
	if h.isEditing {
		t.Error("as it reacted to the end the game read that the field is edited")
	}
}

// A game's own on-screen keyboard, which takes the pointer off the field, and so ends its editing.
func TestTheGameDrivesAField(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "ab"}, nil)
	h.request = func(tree tree) {
		tree.InsertText(fieldID, "cd")
		tree.DeleteBackward(fieldID)
	}
	h.stepAndExpect("ab")
	h.stepAndExpect("abc", "edit", "edit")
	if texts := expectTexts(t, h.Harness, 1); texts[0].String != "abc" {
		t.Errorf("drew %+v", texts)
	}
	h.Click(fieldID)
	h.tap(input.KeyHome)
	h.stepAndExpect("abc", "start", "click", "in")
	h.request = func(tree tree) { tree.InsertText(fieldID, "é") }
	h.stepAndExpect("abc")
	h.tap(input.KeyEscape)
	h.stepAndExpect("éabc", "edit", "end", "out")
	h.request = func(tree tree) {
		tree.InsertText(fieldID, "x")
		tree.DeleteBackward(fieldID)
		tree.DeleteBackward(fieldID)
	}
	h.stepAndExpect("éabc")
	h.stepAndExpect("abc", "edit", "edit", "edit")
}

// The selection shows in the update it is asked in, and is answered in the next.
func TestTheGameSelects(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "abcd"}, nil)
	h.Click(fieldID)
	h.Step()
	h.request = func(tree tree) { tree.SetSelection(fieldID, 3, 1) }
	if got := h.findSelection(); got != "4-4" {
		t.Errorf("selected is %s as the game asks", got)
	}
	h.expectSelectionOf("abcd", 1, 3)
	h.tapWith(input.KeyLeft, input.KeyLeftShift)
	if got := h.findSelection(); got != "3-0" {
		t.Errorf("selected is %s, want the caret moved on from where it was asked to be", got)
	}
	h.request = func(tree tree) { tree.SetSelection(fieldID, 2, 2) }
	h.Step()
	h.KeyboardMouse().Type(h.window, "x")
	h.stepAndExpect("abxcd", "edit")
}

// A field of a texture's tree takes no focus, and so nothing asked of it.
func TestAFieldOfATextureIsNotDriven(t *testing.T) {
	var texture render.Texture
	told := 0
	isLaidOut := false
	h, window := newWindowHarness(t, makeTextureMaker(&texture), makeReadingPlugin(func(interactions interactions) {
		told += len(interactions.All())
		_, isLaidOut = interactions.Rect(fieldID)
	}))
	h.Declare(func(tree tree) {
		if texture == (render.Texture{}) {
			return
		}
		tree.SetCamera(canvas.Camera{Texture: texture, Pivot: topLeft})
		tree.Add(0, tree.TextField(fieldID, ui.TextParams{Text: "ab"}))
		tree.StartEditing(fieldID)
		tree.InsertText(fieldID, "x")
		tree.DeleteBackward(fieldID)
		tree.SetSelection(fieldID, 0, 1)
		tree.StopEditing()
	})
	for range 4 {
		h.Step()
	}
	if id, isEditing := h.Editing(window); isEditing || told != 0 || !isLaidOut {
		t.Errorf("%d is edited (one is: %v), the game was told of %d interactions, the field is laid out: %v", id, isEditing, told, isLaidOut)
	}
}
