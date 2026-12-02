package ui_test

import (
	"fmt"
	"strings"
	"testing"
	"unicode"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/ui"
)

// expectSelectionOf fails the test unless the field's selection is drawn as wide as text is from its
// cluster numbered from to the one numbered to.
func (h *fieldHarness) expectSelectionOf(text string, from, to int) {
	h.t.Helper()
	width := layOutTexts(h.t, canvas.Text{String: text})[0].SelectionRects(from, to, nil)[0].Width
	if drawn := h.findSelections(); len(drawn) != 1 || drawn[0].Rect.Width < width-1 || drawn[0].Rect.Width > width+1 {
		h.t.Errorf("the selection is drawn at %+v, want %v wide", drawn, width)
	}
}

func TestAMaskedFieldDrawsARuneForEachCharacter(t *testing.T) {
	// The mark it starts with, a character that draws nothing, has it read right to left.
	const text = "\u200fé" + "e\u0301" + "a\nb c"
	h := newFieldHarness(t, nil, ui.TextParams{Text: text, Color: green}, func(field element) element {
		return field.Width(200).Mask('•').TextStateParams(ui.VisualStateFlagEditing, ui.TextParams{Color: blue})
	})
	if drawn := expectTexts(t, h.Harness, 1)[0]; drawn.String != "••••••••" || drawn.Tint != green {
		t.Errorf("drew %+v", drawn)
	}
	inspections := h.Inspections()
	if inspected := fmt.Sprint(inspections[len(inspections)-1].Trees); !strings.Contains(inspected, "Mask('•')") || strings.Contains(inspected, "b c") {
		t.Errorf("the trees are inspected as\n%s", inspected)
	}
	h.Click(fieldID)
	h.Step()
	if drawn := expectTexts(t, h.Harness, 1)[0]; drawn.String != "••••••••" || drawn.Tint != blue {
		t.Errorf("drew %+v of the field edited", drawn)
	}
	h.tapWith(input.KeyLeft, input.KeyLeftShift)
	h.tapWith(input.KeyLeft, input.KeyLeftShift)
	if got, want := h.findSelection(), fmt.Sprintf("%d-%d", len(text), len(text)-2); got != want {
		t.Errorf("selected is %s, want %s", got, want)
	}
	h.expectSelectionOf("••••••••", 6, 8)
	h.Type(fieldID, "q")
	h.stepAndExpect(text[:len(text)-2]+"q", "edit")
	if drawn := expectTexts(t, h.Harness, 1)[0]; drawn.String != "•••••••" {
		t.Errorf("drew %+v of the text edited", drawn)
	}
	// A break and a word are not told from the rest, nor is that it reads right to left.
	h.tapWith(input.KeyLeft, wordKey)
	h.tap(input.KeyRight)
	if got := h.findSelection(); got != "3-3" {
		t.Errorf("the caret is at %s, want behind the first character", got)
	}
}

func TestAMaskedFieldOfASizeBelowZeroIsEdited(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "ab", Size: -1}, func(field element) element { return field.Height(20).Mask('*') })
	h.Type(fieldID, "é")
	h.stepAndExpect("abé", "start", "click", "in", "edit")
	h.tapWith(input.KeyLeft, wordKey)
	h.Type(fieldID, "c")
	h.stepAndExpect("cabé", "edit")
}

// No font of canvas's default set draws the ideograph, which canvas logs of a text it lays out: the
// harness fails on a report no test expects.
func TestNoCharacterOfAMaskedTextIsLogged(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "a今"}, func(field element) element { return field.Mask('*').MaxLength(4) })
	h.Click(fieldID)
	h.Step()
	h.tap(input.KeyLeft)
	h.tap(input.KeyBackspace)
	h.tap(input.KeyRight)
	h.Type(fieldID, "字b́c")
	h.stepAndExpect("今字b́c", "edit", "edit", "edit", "edit", "edit")
	if drawn := expectTexts(t, h.Harness, 1)[0]; drawn.String != "****" {
		t.Errorf("drew %+v", drawn)
	}
}

// A character is one as the player sees it, however many runes it is of.
func TestWhatIsTypedIsLimited(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "1"}, func(field element) element {
		return field.MaxLength(3).AllowRunes(func(character rune) bool { return unicode.IsDigit(character) || unicode.Is(unicode.Mn, character) })
	})
	h.Type(fieldID, "a2b")
	h.stepAndExpect("12", "start", "click", "in", "edit")
	h.Type(fieldID, "\u0301\u03023\u03014")
	h.stepAndExpect("12\u0301\u03023\u0301", "edit", "edit", "edit", "edit")
}
